"""Open APK, XAPK, APKS, APKM and AAB files through one interface, safely."""
from __future__ import annotations

import io
import shutil
import zipfile
from pathlib import Path, PurePosixPath

from . import KalagasError

MAX_IN_MEMORY = 1 << 30
MAX_RATIO = 1000


def safe_join(root: Path, name: str) -> Path:
    """Resolve an archive member under root, refusing names that would escape it."""
    pure = PurePosixPath(name.replace("\\", "/"))
    bad = pure.is_absolute() or ".." in pure.parts or any(":" in p or "\0" in p for p in pure.parts)
    if bad or not pure.parts:
        raise KalagasError(f"archive contains an unsafe path: {name!r}")
    root = root.resolve()
    target = root.joinpath(*pure.parts)
    if not target.resolve().is_relative_to(root):
        raise KalagasError(f"archive path leaves the output folder through a link: {name!r}")
    return target


def check_bomb(info: zipfile.ZipInfo):
    if info.file_size > 50_000_000 and info.file_size > MAX_RATIO * max(info.compress_size, 1):
        raise KalagasError(f"{info.filename} expands suspiciously far; refusing to unpack it")


def extract(zf: zipfile.ZipFile, info: zipfile.ZipInfo, dest: Path) -> Path:
    check_bomb(info)
    dest.parent.mkdir(parents=True, exist_ok=True)
    with zf.open(info) as src, open(dest, "wb") as out:
        shutil.copyfileobj(src, out, 1 << 20)
    return dest


class Package:
    """A package as a flat list of entries. For bundles, entries of every inner APK are merged."""

    def __init__(self, path):
        self.path = Path(path)
        if not self.path.is_file():
            raise KalagasError(f"no such file: {self.path}")
        try:
            outer = zipfile.ZipFile(self.path)
        except zipfile.BadZipFile as exc:
            raise KalagasError(f"{self.path.name} is not a valid APK or bundle ({exc})") from exc
        self.archives: list[tuple[str, zipfile.ZipFile]] = []
        self.obb: list[str] = []
        names = outer.namelist()
        inner = [n for n in names if n.lower().endswith(".apk")]
        if "AndroidManifest.xml" in names:
            self.kind = "apk"
            self.archives.append((self.path.name, outer))
        elif "BundleConfig.pb" in names or "base/manifest/AndroidManifest.xml" in names:
            self.kind = "aab"
            self.archives.append((self.path.name, outer))
        elif inner:
            self.kind = self.path.suffix.lower().lstrip(".") or "bundle"
            self.obb = [n for n in names if n.lower().endswith(".obb")]
            for n in inner:
                info = outer.getinfo(n)
                check_bomb(info)
                if info.file_size > MAX_IN_MEMORY:
                    raise KalagasError(f"{n} is too large to open in place; unzip the bundle first")
                self.archives.append((n, zipfile.ZipFile(io.BytesIO(outer.read(info)))))
            outer.close()
        else:
            raise KalagasError(f"{self.path.name} holds no AndroidManifest.xml and no APKs")
        self.entries: dict[str, tuple[zipfile.ZipFile, zipfile.ZipInfo]] = {}
        for _, zf in self.archives:
            for info in zf.infolist():
                if info.is_dir():
                    continue
                name = info.filename
                if self.kind == "aab":
                    parts = name.split("/", 2)
                    if len(parts) == 3 and parts[1] in ("dex", "manifest", "root"):
                        name = parts[2]
                    elif len(parts) >= 2 and parts[0] != "META-INF":
                        name = name.split("/", 1)[1]
                self.entries.setdefault(name, (zf, info))

    def names(self):
        return list(self.entries)

    def read(self, name, limit=None) -> bytes:
        zf, info = self.entries[name]
        check_bomb(info)
        with zf.open(info) as f:
            return f.read() if limit is None else f.read(limit)

    def extract(self, name, root: Path, strip="") -> Path:
        zf, info = self.entries[name]
        return extract(zf, info, safe_join(root, name[len(strip):].lstrip("/")))

    def manifest(self) -> dict:
        from . import axml
        if self.kind == "aab":
            return {"package": None, "note": "AAB manifests are protobuf; convert with bundletool first"}
        best = {}
        for _, zf in self.archives:
            if "AndroidManifest.xml" not in zf.namelist():
                continue
            try:
                data = axml.manifest_summary(zf.read("AndroidManifest.xml"))
            except (ValueError, IndexError, OSError) as exc:
                best = best or {"package": None, "note": f"manifest could not be read: {exc}"}
                continue
            if not data.get("split"):
                return data
            best = best or data
        return best

    def close(self):
        for _, zf in self.archives:
            zf.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


def human(n: float) -> str:
    for unit in ("B", "KB", "MB"):
        if n < 1024:
            return f"{n:.0f} {unit}" if unit == "B" else f"{n:.1f} {unit}"
        n /= 1024
    return f"{n:.1f} GB"


MARKER = ".kalagas-output"


def clean_dir(path: Path, force=False) -> Path:
    """Make an empty output folder. --force only ever deletes folders Kalagas itself created."""
    if path.exists() and any(path.iterdir()):
        if not force:
            raise KalagasError(f"{path} already has files in it (use --force to replace it)")
        if not (path / MARKER).is_file():
            raise KalagasError(f"{path} was not created by Kalagas, so --force will not delete it")
        shutil.rmtree(path)
    path.mkdir(parents=True, exist_ok=True)
    (path / MARKER).write_text("Created by Kalagas. --force may replace this folder.\n")
    return path
