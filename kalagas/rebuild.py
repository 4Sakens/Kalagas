"""Build a decoded folder into an installable APK: assemble, align, sign, verify."""
from __future__ import annotations

import os
import shutil
import struct
import subprocess
import tempfile
import zipfile
from pathlib import Path

from . import KalagasError, tools


def align(src: Path, dest: Path, page=16384):
    """zipalign in pure Python: 4 bytes for stored files, one 16 KB page for stored .so files."""
    with zipfile.ZipFile(src) as zin, open(dest, "wb") as raw, zipfile.ZipFile(raw, "w") as zout:
        for info in zin.infolist():
            data = zin.read(info)
            new = zipfile.ZipInfo(info.filename, (1981, 1, 1, 1, 1, 2))
            new.compress_type = info.compress_type
            new.external_attr = info.external_attr
            if info.compress_type == zipfile.ZIP_STORED and data:
                want = page if info.filename.endswith(".so") else 4
                start = raw.tell() + 30 + len(info.filename.encode("utf-8"))
                pad = -start % want
                while 0 < pad < 6:  # an extra field is at least 6 bytes
                    pad += want
                if pad:  # the same extra field id that Android's own signer uses for alignment
                    new.extra = struct.pack("<HHH", 0xD935, pad - 4, min(want, 0xFFFF)) + b"\0" * (pad - 6)
            zout.writestr(new, data)


def alignment_problems(path: Path, page=16384) -> list[str]:
    bad = []
    with zipfile.ZipFile(path) as z, open(path, "rb") as f:
        for info in z.infolist():
            if info.compress_type != zipfile.ZIP_STORED or not info.file_size:
                continue
            f.seek(info.header_offset + 26)
            n, e = struct.unpack("<HH", f.read(4))
            if (info.header_offset + 30 + n + e) % (page if info.filename.endswith(".so") else 4):
                bad.append(info.filename)
    return bad


def debug_key() -> Path:
    ks = tools.home() / "debug.keystore"
    if not ks.is_file():
        if not shutil.which("keytool"):
            raise KalagasError("keytool (part of Java) is needed to make a signing key")
        ks.parent.mkdir(parents=True, exist_ok=True)
        r = subprocess.run(["keytool", "-genkeypair", "-keystore", str(ks), "-storepass", "android", "-keypass",
                            "android", "-alias", "androiddebugkey", "-keyalg", "RSA", "-keysize", "2048",
                            "-validity", "10000", "-dname", "CN=Kalagas Debug"], capture_output=True, text=True)
        if r.returncode:
            raise KalagasError(f"could not create a signing key: {r.stderr or r.stdout}")
    return ks


def _apksigner() -> str | None:
    if found := shutil.which("apksigner"):
        return found
    sdk = os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT")
    name = "apksigner.bat" if os.name == "nt" else "apksigner"
    return str(max(Path(sdk).glob(f"build-tools/*/{name}"), default="")) or None if sdk else None


def sign(src: Path, dest: Path, keystore=None, alias=None, log=print):
    """Sign with apksigner when present, else uber-apk-signer. Passwords come from the environment."""
    custom = keystore is not None
    if custom and not alias:
        raise KalagasError("--alias is needed with --keystore")
    ks = Path(keystore) if custom else debug_key()
    env = dict(os.environ)
    if not custom:
        env["KALAGAS_KS_PASS"] = env["KALAGAS_KEY_PASS"] = "android"
    elif "KALAGAS_KS_PASS" not in env:
        raise KalagasError("set KALAGAS_KS_PASS (and KALAGAS_KEY_PASS if it differs) instead of typing a password here")
    env.setdefault("KALAGAS_KEY_PASS", env["KALAGAS_KS_PASS"])
    if exe := _apksigner():
        cmd = [exe, "sign", "--ks", str(ks), "--ks-key-alias", alias or "androiddebugkey",
               "--ks-pass", "env:KALAGAS_KS_PASS", "--key-pass", "env:KALAGAS_KEY_PASS",
               "--out", str(dest), str(src)]
        r = subprocess.run(cmd, env=env, capture_output=True, text=True)
        if r.returncode:
            raise KalagasError(f"apksigner failed: {(r.stderr or r.stdout)[-1500:]}")
        r = subprocess.run([exe, "verify", "--min-sdk-version", "24", str(dest)], capture_output=True, text=True)
        if r.returncode:
            raise KalagasError(f"signature check failed: {(r.stderr or r.stdout)[-1500:]}")
    elif custom:
        raise KalagasError("signing with your own key needs apksigner from Android build-tools, "
                           "which can read the password without showing it in the process list")
    else:
        with tempfile.TemporaryDirectory() as tmp:
            tools.run("signer", "--apks", src, "--out", tmp, "--allowResign", "--skipZipAlign",
                      "--ks", ks, "--ksAlias", "androiddebugkey", "--ksPass", "android", "--ksKeyPass", "android")
            made = next(Path(tmp).glob("*.apk"), None)
            if not made:
                raise KalagasError("uber-apk-signer produced no APK")
            shutil.copyfile(made, dest)
    log(f"signed with {'your key' if custom else 'a local debug key'}")


def build(decoded, out, keystore=None, alias=None, log=print) -> Path:
    decoded, out = Path(decoded), Path(out).resolve()
    if not (decoded / "apktool.yml").is_file():
        raise KalagasError(f"{decoded} is not an Apktool folder (apktool.yml is missing)")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        t = Path(tmp)
        log("building with Apktool")
        tools.run("apktool", "b", "-o", t / "built.apk", decoded.resolve())
        align(t / "built.apk", t / "aligned.apk")
        sign(t / "aligned.apk", t / "signed.apk", keystore, alias, log)
        if bad := alignment_problems(t / "signed.apk"):
            raise KalagasError("signing undid the alignment of " + ", ".join(bad[:5]))
        os.replace(t / "signed.apk", out)
    return out
