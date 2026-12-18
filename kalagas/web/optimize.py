"""Make a web build smaller. Works on a copy, keeps file names, and keeps a file only if it got smaller."""
from __future__ import annotations

import shutil
import subprocess
import tempfile
from pathlib import Path

from .. import KalagasError
from ..package import clean_dir

IMAGES, TEXT = {".png", ".jpg", ".jpeg", ".webp"}, {".js", ".json", ".html", ".css", ".txt", ".xml", ".atlas"}


def _image(src: Path, dest: Path, quality: int, max_side: int | None) -> bool:
    from PIL import Image
    with Image.open(src) as im:
        if getattr(im, "is_animated", False):
            return False
        fmt = im.format
        if max_side and max(im.size) > max_side:
            im.thumbnail((max_side, max_side))
        args = {"PNG": {"optimize": True}, "JPEG": {"quality": quality, "optimize": True, "progressive": True},
                "WEBP": {"quality": quality, "method": 5}}.get(fmt)
        if not args:
            return False
        im.save(dest, fmt, **args)
    return True


def _run(*cmd) -> bool:
    return subprocess.run([str(c) for c in cmd], stdin=subprocess.DEVNULL, capture_output=True).returncode == 0


def optimize(folder, out, quality=85, max_side=None, audio_kbps=None, m4a=False, force=False) -> dict:
    folder, out = Path(folder).resolve(), Path(out)
    if not folder.is_dir():
        raise KalagasError(f"no such folder: {folder}")
    if out.resolve().is_relative_to(folder):
        raise KalagasError("write to a folder outside the source, so the original stays intact")
    ffmpeg, wasm_opt = shutil.which("ffmpeg"), shutil.which("wasm-opt")
    if (audio_kbps or m4a) and not ffmpeg:
        raise KalagasError("audio needs FFmpeg: https://ffmpeg.org")
    try:
        import PIL  # noqa: F401
        pillow = True
    except ImportError:
        pillow = False
    clean_dir(out, force)
    saved, notes, renamed = {}, [], {}
    before = after = 0
    with tempfile.TemporaryDirectory() as tmp:
        for p in sorted(folder.rglob("*")):
            if not p.is_file():
                continue
            rel, ext, size = p.relative_to(folder), p.suffix.lower(), p.stat().st_size
            dest, new = out / rel, Path(tmp) / ("x" + p.suffix)
            dest.parent.mkdir(parents=True, exist_ok=True)
            before += size
            ok = False
            try:
                if ext in IMAGES and pillow:
                    ok = _image(p, new, quality, max_side)
                elif ext == ".ogg" and m4a:
                    new = Path(tmp) / "x.m4a"
                    ok = _run(ffmpeg, "-y", "-i", p, "-vn", "-c:a", "aac", "-b:a", f"{audio_kbps or 128}k", new)
                    if ok:
                        dest = dest.with_suffix(".m4a")
                        renamed[p.name] = dest.name
                elif ext in (".mp3", ".ogg", ".m4a") and audio_kbps:
                    ok = _run(ffmpeg, "-y", "-i", p, "-vn", "-b:a", f"{audio_kbps}k", new)
                elif ext == ".wasm" and wasm_opt:
                    ok = _run(wasm_opt, "-O2", "--all-features", p, "-o", new)
            except (OSError, ValueError) as exc:
                notes.append(f"{rel.as_posix()}: left as it was ({exc})")
            use = new if ok and new.is_file() and (new.stat().st_size < size or p.name in renamed) else p
            shutil.copyfile(use, dest)
            got = dest.stat().st_size
            after += got
            if use is new:
                k = ext.lstrip(".")
                saved[k] = saved.get(k, 0) + size - got
            new.unlink(missing_ok=True)
    changed = 0
    if renamed:  # follow the new names wherever text mentions the old ones
        for p in out.rglob("*"):
            if p.suffix.lower() in TEXT and p.stat().st_size < 30_000_000:
                text = raw = p.read_text("utf-8", "surrogateescape")
                for a, b in sorted(renamed.items(), key=lambda kv: -len(kv[0])):
                    text = text.replace(a, b)
                if text != raw:
                    p.write_text(text, "utf-8", "surrogateescape")
                    changed += 1
        notes.append(f"{len(renamed)} .ogg files became .m4a, and {changed} files that mention them were updated. "
                     "Code that builds names from parts needs a check")
    if not pillow:
        notes.append("images were copied as they are; pip install pillow to shrink them")
    if not wasm_opt and any(folder.rglob("*.wasm")):
        notes.append("wasm was copied as it is; install Binaryen for wasm-opt")
    return {"before": before, "after": after, "saved": saved, "notes": notes}
