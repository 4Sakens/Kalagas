"""Install and run the open-source tools Kalagas stands on.

Nothing is bundled. Every download is a pinned version from the project's own GitHub release.
The SHA-256 of the first download is recorded, and a later download that differs is refused.
"""
from __future__ import annotations

import hashlib
import json
import os
import platform
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
from pathlib import Path

from . import KalagasError
from .package import extract, safe_join

REGISTRY = Path(__file__).parent / "data" / "tools.json"
INSTALLABLE = {"jar", "archive", "binary", "pip"}


def home() -> Path:
    return Path(os.environ.get("KALAGAS_HOME") or Path.home() / ".kalagas")


def registry() -> list[dict]:
    return json.loads(REGISTRY.read_text("utf-8"))["tools"]


def get(tool_id: str) -> dict:
    for t in registry():
        if t["id"] == tool_id:
            return t
    raise KalagasError(f"unknown tool {tool_id!r}. Run: kalagas tools list")


def platform_key() -> str:
    system = {"Darwin": "macos", "Windows": "windows"}.get(platform.system(), "linux")
    arch = "arm64" if platform.machine().lower() in ("arm64", "aarch64") else "x64"
    return f"{system}-{arch}"


def _lock() -> dict:
    p = home() / "tools.lock.json"
    return json.loads(p.read_text("utf-8")) if p.is_file() else {}


def _save_lock(lock: dict):
    home().mkdir(parents=True, exist_ok=True)
    (home() / "tools.lock.json").write_text(json.dumps(lock, indent=1, sort_keys=True), "utf-8")


def _download(url: str, dest: Path) -> str:
    if not url.startswith("https://github.com/"):
        raise KalagasError(f"refusing to download from outside GitHub releases: {url}")
    digest = hashlib.sha256()
    req = urllib.request.Request(url, headers={"User-Agent": "kalagas"})
    try:
        with urllib.request.urlopen(req, timeout=60) as r, open(dest, "wb") as f:
            while chunk := r.read(1 << 20):
                digest.update(chunk)
                f.write(chunk)
    except OSError as exc:
        raise KalagasError(f"download failed: {url} ({exc})") from exc
    return digest.hexdigest()


def _unpack(src: Path, dest: Path):
    if zipfile.is_zipfile(src):
        with zipfile.ZipFile(src) as zf:
            for info in zf.infolist():
                if info.is_dir():
                    continue
                out = extract(zf, info, safe_join(dest, info.filename))
                if info.external_attr >> 16 & 0o111:
                    out.chmod(out.stat().st_mode | 0o755)
    elif tarfile.is_tarfile(src):
        with tarfile.open(src) as tf:
            if not hasattr(tarfile, "data_filter"):
                raise KalagasError("this Python cannot unpack tar files safely; update to 3.11.4 or newer")
            tf.extractall(dest, filter="data")
    else:
        raise KalagasError(f"{src.name} is not an archive")


def _url(t: dict) -> str:
    urls, key = t.get("urls", {}), platform_key()
    url = urls.get("any") or urls.get(key)
    if not url and key == "windows-arm64":
        url = urls.get("windows-x64")
    if not url:
        raise KalagasError(f"{t['name']} {t.get('version', '')} has no build for {key}. See {t['repo']}")
    return url


def folder(t: dict) -> Path:
    return home() / "tools" / t["id"] / t.get("version", "current")


def locate(t: dict) -> Path | None:
    """The file to run for an installed tool, or None."""
    d = folder(t)
    if t["kind"] in ("pip", "manual", "npm", "dotnet"):
        found = shutil.which(t.get("path") or t.get("pip") or t.get("dotnet") or t["id"])
        return Path(found) if found else None
    if not d.is_dir():
        return None
    if t["kind"] == "jar":
        return next(d.glob("*.jar"), None)
    if t["kind"] == "binary":
        return next((p for p in d.iterdir() if p.is_file()), None)
    if "dll" in t:
        return next(d.rglob(t["dll"]), None)
    if "bin" in t:
        name = t["bin"].get(platform_key().split("-")[0], t["bin"]["*"])
        return next((p for p in d.rglob(Path(name).name) if p.as_posix().endswith(name)), None)
    pat = re.compile(rf"^(?:{t['find']})", re.I)
    files = [p for p in d.rglob("*") if p.is_file() and pat.match(p.name)
             and p.suffix.lower() not in (".pck", ".dll", ".json", ".pdb", ".xml", ".txt", ".md", ".plist")]
    return min(files, key=lambda p: (len(p.parts), len(p.name)), default=None)


def installed(t: dict) -> bool:
    if t["kind"] == "pip":
        import importlib.metadata
        try:
            importlib.metadata.version(t["pip"])
            return True
        except importlib.metadata.PackageNotFoundError:
            return False
    return locate(t) is not None


def install(tool_id: str, log=print) -> str:
    t = get(tool_id)
    if t["kind"] not in INSTALLABLE:
        how = {"dotnet": f"dotnet tool install -g {t.get('dotnet')}", "npm": f"npx {t.get('npm')}"}
        raise KalagasError(f"{t['name']} is not installed by Kalagas. "
                           f"{t.get('note', '')} {how.get(t['kind'], 'Get it from ' + t['repo'])}".replace("  ", " "))
    if installed(t):
        return f"{t['name']} {t.get('version', '')} is already installed"
    if t["kind"] == "pip":
        cmd = [sys.executable, "-m", "pip", "install", f"{t['pip']}=={t['version']}"]
        if subprocess.run(cmd).returncode:
            raise KalagasError("pip could not install it. Use a virtual environment: python -m venv .venv")
        return f"installed {t['name']} {t['version']}"
    url = _url(t)
    log(f"downloading {url}")
    dest = folder(t)
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        src = Path(tmp) / url.rsplit("/", 1)[1]
        digest = _download(url, src)
        lock = _lock()
        known = lock.get(url)
        if known and known != digest:
            raise KalagasError(f"{src.name} changed since it was first downloaded.\n"
                               f"  recorded {known}\n  received {digest}\nNothing was installed.")
        stage = Path(tmp) / "stage"
        stage.mkdir()
        if t["kind"] == "archive":
            _unpack(src, stage)
        else:
            shutil.move(src, stage / src.name)
        if dest.exists():
            shutil.rmtree(dest)
        shutil.move(stage, dest)
        lock[url] = digest
        _save_lock(lock)
    exe = locate(t)
    if not exe:
        raise KalagasError(f"{t['name']} was unpacked to {dest}, but its program was not found")
    if exe.suffix not in (".jar", ".dll"):
        exe.chmod(exe.stat().st_mode | stat.S_IXUSR)
    return f"installed {t['name']} {t.get('version', '')} (sha256 {digest[:16]}...)"


def java_major() -> int | None:
    if not shutil.which("java"):
        return None
    out = subprocess.run(["java", "-version"], capture_output=True, text=True)
    m = re.search(r'version "(\d+)(?:\.(\d+))?', out.stderr + out.stdout)
    if not m:
        return None
    return int(m[2]) if m[1] == "1" and m[2] else int(m[1])


def command(tool_id: str, *args) -> list[str]:
    t = get(tool_id)
    exe = locate(t)
    if not exe:
        raise KalagasError(f"{t['name']} is not installed. Run: kalagas tools install {tool_id}")
    if t.get("java"):
        have = java_major()
        if not have or have < t["java"]:
            raise KalagasError(f"{t['name']} needs Java {t['java']} or newer (found {have or 'none'}). https://adoptium.net")
    if exe.suffix == ".jar":
        prefix = ["java", "-jar", str(exe)]
    elif exe.suffix == ".dll":
        if not shutil.which("dotnet"):
            raise KalagasError(f"{t['name']} needs the .NET runtime: https://dotnet.microsoft.com")
        prefix = ["dotnet", str(exe)]
    else:
        prefix = [str(exe)]
    return prefix + [str(a) for a in args]


def run(tool_id: str, *args, cwd=None, log=None, ok=(0,)) -> subprocess.CompletedProcess:
    cmd = command(tool_id, *args)
    if log:
        log("$ " + " ".join(cmd))
    r = subprocess.run(cmd, cwd=cwd, stdin=subprocess.DEVNULL, capture_output=True, text=True, errors="replace")
    if r.returncode not in ok:
        tail = "\n".join((r.stdout + "\n" + r.stderr).strip().splitlines()[-25:])
        raise KalagasError(f"{tool_id} failed with exit code {r.returncode}:\n{tail}")
    return r


def doctor() -> list[tuple[str, bool, str]]:
    java = java_major()
    rows = [("Python 3.10+", sys.version_info >= (3, 10), platform.python_version()),
            ("Java 11+ (Apktool, JADX)", bool(java and java >= 11), str(java or "missing: https://adoptium.net"))]
    for exe, why in (("emcc", "native web ports"), ("node", "web tools"), ("dotnet", "some Unity tools"), ("adb", "testing on a phone")):
        rows.append((f"{exe} (optional, {why})", bool(shutil.which(exe)), shutil.which(exe) or "not found"))
    for t in registry():
        if t["kind"] in INSTALLABLE:
            ok = installed(t)
            rows.append((t["name"] + (" (core)" if t.get("core") else ""), ok,
                         t.get("version", "") if ok else f"kalagas tools install {t['id']}"))
    return rows
