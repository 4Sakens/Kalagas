"""Unity asset helpers on top of UnityPy: export art, and round-trip text for translation."""
from __future__ import annotations

import json
import re
from pathlib import Path

from . import KalagasError
from .package import clean_dir


def _unitypy():
    try:
        import UnityPy
    except ImportError as exc:
        raise KalagasError("UnityPy is not installed. Run: kalagas tools install unitypy") from exc
    return UnityPy


def _load(src):
    if not Path(src).exists():
        raise KalagasError(f"no such file or folder: {src}")
    env = _unitypy().load(str(src))
    if not env.objects:
        raise KalagasError(f"UnityPy found no Unity objects in {src}. Point it at the game's assets/bin/Data "
                           "folder, a bundle, or the whole APK; encrypted files cannot be read")
    return env


def _name(obj, data):
    base = re.sub(r"[^\w.-]+", "_", getattr(data, "m_Name", "") or obj.type.name)[:80]
    return f"{base}_{obj.path_id & 0xFFFFFFFFFFFFFFFF:x}"


def export(src, out, kinds=("Texture2D", "Sprite", "AudioClip", "TextAsset", "Mesh"), force=False) -> dict:
    env, out = _load(src), clean_dir(Path(out), force)
    counts, failed = {}, []
    for obj in env.objects:
        kind = obj.type.name
        if kind not in kinds:
            continue
        try:
            data = obj.read()
            d = out / kind
            d.mkdir(exist_ok=True)
            stem = d / _name(obj, data)
            if kind in ("Texture2D", "Sprite"):
                data.image.save(f"{stem}.png")
            elif kind == "AudioClip":
                for fname, blob in data.samples.items():
                    Path(f"{stem}{Path(fname).suffix or '.bin'}").write_bytes(blob)
            elif kind == "TextAsset":
                Path(f"{stem}.txt").write_bytes(data.m_Script.encode("utf-8", "surrogateescape"))
            else:
                Path(f"{stem}.obj").write_text(data.export(), "utf-8")
            counts[kind] = counts.get(kind, 0) + 1
        except Exception as exc:  # one broken asset must not stop thousands of good ones
            failed.append({"type": kind, "path_id": obj.path_id, "error": f"{type(exc).__name__}: {exc}"})
    (out / "export.json").write_text(json.dumps({"exported": counts, "failed": failed}, indent=1), "utf-8")
    return {"exported": counts, "failed": len(failed)}


def text_export(src, dest) -> int:
    rows = []
    for obj in _load(src).objects:
        if obj.type.name != "TextAsset":
            continue
        data = obj.read()
        raw = data.m_Script.encode("utf-8", "surrogateescape")
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError:
            continue
        if text.strip() and "\0" not in text:
            rows.append({"file": obj.assets_file.name, "path_id": obj.path_id, "name": data.m_Name,
                         "source": text, "target": ""})
    Path(dest).write_text(json.dumps({"kalagas": "unity-text/1", "texts": rows}, indent=1, ensure_ascii=False), "utf-8")
    return len(rows)


def text_apply(src, strings, dest) -> int:
    try:
        rows = json.loads(Path(strings).read_text("utf-8-sig"))["texts"]
        todo = {(r["file"], r["path_id"]): r["target"] for r in rows if r.get("target")}
    except (OSError, ValueError, KeyError, TypeError) as exc:
        raise KalagasError(f"{strings} is not a Kalagas Unity text file") from exc
    src, dest = Path(src), Path(dest)
    if not src.is_file():
        raise KalagasError("apply works on one Unity file at a time, not on a folder or APK")
    if dest.resolve() == src.resolve():
        raise KalagasError("write to a new file, so the original stays intact")
    env = _load(src)
    done = 0
    for obj in env.objects:
        key = (obj.assets_file.name, obj.path_id)
        if obj.type.name == "TextAsset" and key in todo:
            data = obj.read()
            data.m_Script = todo[key]
            data.save()
            done += 1
    if done:
        dest.write_bytes(env.file.save())
    return done
