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


def _pointers(value, path=""):
    """Every {m_FileID, m_PathID} reference inside a type tree."""
    if isinstance(value, dict):
        if value.keys() >= {"m_FileID", "m_PathID"}:
            if value["m_PathID"]:
                yield path, value["m_FileID"], value["m_PathID"]
            return
        for k, v in value.items():
            yield from _pointers(v, f"{path}.{k}" if path else str(k))
    elif isinstance(value, (list, tuple)):
        for v in value:
            yield from _pointers(v, path + "[]")


def inspect(src) -> dict:
    """Inventory, links between files, missing scripts, broken references and unreadable assets."""
    env = _load(src)
    files = {}
    for obj in env.objects:
        files.setdefault(obj.assets_file.name.lower(), {})[obj.path_id] = obj
    kinds, formats, links = {}, {}, {}
    broken, unread, missing_files = [], [], set()
    for fname, objects in files.items():
        for obj in objects.values():
            kind = obj.type.name
            kinds[kind] = kinds.get(kind, 0) + 1
            try:
                tree = obj.read_typetree()
            except Exception as exc:  # stripped or damaged objects are a finding, not a crash
                unread.append({"file": fname, "type": kind, "path_id": obj.path_id, "error": f"{type(exc).__name__}: {exc}"[:200]})
                continue
            if kind == "Texture2D":
                fmt = tree.get("m_TextureFormat")
                try:
                    from UnityPy.enums import TextureFormat
                    fmt = TextureFormat(fmt).name
                except (ImportError, ValueError):
                    fmt = str(fmt)
                formats[fmt] = formats.get(fmt, 0) + 1
            externals = getattr(obj.assets_file, "externals", [])
            for path, file_id, path_id in _pointers(tree):
                if file_id == 0:
                    target = fname
                elif 0 < file_id <= len(externals):
                    target = externals[file_id - 1].path.replace("\\", "/").rsplit("/", 1)[-1].lower()
                else:
                    target = "?"
                if target != fname:
                    links.setdefault(fname, {}).setdefault(target, 0)
                    links[fname][target] += 1
                if target.startswith("unity default") or target.startswith("unity_builtin"):
                    continue
                if target not in files:
                    missing_files.add(target)
                elif path_id not in files[target]:
                    broken.append({"file": fname, "type": kind, "path_id": obj.path_id, "field": path, "missing": f"{target}:{path_id}"})
    scripts = [b for b in broken if b["type"] == "MonoBehaviour" and b["field"] == "m_Script"]
    return {"objects": sum(kinds.values()), "types": dict(sorted(kinds.items(), key=lambda kv: -kv[1])), "texture_formats": formats,
            "depends_on": links, "missing_files": sorted(missing_files), "missing_scripts": scripts,
            "broken_references": [b for b in broken if b not in scripts], "unreadable": unread}


def render_inspect(r, limit=15) -> str:
    out = [f"{r['objects']} objects: " + ", ".join(f"{v} {k}" for k, v in list(r["types"].items())[:12])]
    for f, to in list(r["depends_on"].items())[:limit]:
        out.append(f"  {f} uses " + ", ".join(f"{t} ({n})" for t, n in sorted(to.items(), key=lambda kv: -kv[1])[:6]))
    for key, title in (("missing_files", "Files that are referenced but not here"), ("missing_scripts", "Objects whose script is missing"),
                       ("broken_references", "Broken references"), ("unreadable", "Unreadable assets")):
        if rows := r[key]:
            out.append(f"{title}: {len(rows)}")
            out += [f"  {x}" if isinstance(x, str) else "  " + ", ".join(f"{k} {v}" for k, v in x.items()) for x in rows[:limit]]
    if len(out) == 1 + len(r["depends_on"]):
        out.append("Nothing missing or broken was found.")
    return "\n".join(out)
