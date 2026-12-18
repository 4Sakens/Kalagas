"""One report about porting an app: what it depends on, what is missing, and how hard it will be."""
from __future__ import annotations

import html
import json
import re
import struct
from collections import Counter
from pathlib import Path

from . import __version__
from .dex import Dex
from .identify import DATA, EFFORT, _identify, plan
from .package import Package, human

# Libraries every Android device provides to apps.
SYSTEM = {f"lib{n}.so" for n in ("c m dl log android z EGL GLESv1_CM GLESv2 GLESv3 OpenSLES OpenMAXAL jnigraphics mediandk vulkan aaudio "
                                 "camera2ndk neuralnetworks nativewindow binder_ndk sync amidi icu stdc++").split()}
BASE = {1: 90, 2: 75, 3: 55, 4: 35, 5: 15}
SHADER = re.compile(r"\.(vert|frag|glsl|vsh|fsh|vs|fs|shader)$", re.I)
AUDIO = {".ogg": "Ogg Vorbis: plays on recent iPads only, so keep an .m4a copy", ".opus": "Opus: needs a recent iPad", ".wav": "WAV: works, but is large",
         ".mp3": "MP3: works everywhere", ".m4a": "AAC: works everywhere", ".bank": "FMOD bank: needs the FMOD web engine", ".wem": "Wwise: convert with vgmstream",
         ".awb": "CRI audio: convert with vgmstream", ".acb": "CRI audio: convert with vgmstream", ".mid": "MIDI: needs a software synth"}
TEXTURE = {"ASTC": "works on iPad and most phones, not on most computers", "ETC": "works on phones; computers may unpack it slowly",
           "PVRTC": "older Apple devices only; convert it", "DDS": "computers only; convert it", "KTX": "depends on the format inside",
           "KTX2": "needs the Basis transcoder, then works everywhere"}


def _shaders(pkg, names):
    found = []
    for n in names:
        if not SHADER.search(n) or pkg.entries[n][1].file_size > 500_000:
            continue
        text = pkg.read(n).decode("utf-8", "replace")
        why = []
        if m := re.search(r"#version\s+(\d+)\s*(es)?", text):
            if m[2] and int(m[1]) > 300:
                why.append(f"GLSL ES {m[1]}; WebGL 2 stops at 300")
            elif not m[2]:
                why.append(f"desktop GLSL {m[1]}; rewrite for GLSL ES")
        if "samplerExternalOES" in text:
            why.append("camera or video texture (samplerExternalOES); use an ordinary texture")
        if re.search(r"\b(local_size_x|imageStore|buffer\s+\w+\s*\{)", text):
            why.append("compute features; WebGL has none")
        if re.search(r"\b(GL_EXT_shader_framebuffer_fetch|gl_LastFragData)", text):
            why.append("framebuffer fetch; needs another pass")
        found.append({"file": n, "problems": why})
    return found


def analyse(app) -> dict:
    rules = json.loads((DATA / "android_apis.json").read_text("utf-8"))
    with Package(app) as pkg:
        info = _identify(pkg)
        names = pkg.names()
        types = set()
        for n in names:
            if re.fullmatch(r"classes\d*\.dex", n):
                try:
                    types |= set(Dex(pkg.read(n)).types())
                except (ValueError, IndexError, struct.error):
                    continue
        shaders = _shaders(pkg, names)
    apis = []
    for g in rules["groups"]:
        hits = sorted(t for t in types if any(t.startswith(m) if m.endswith("/") else t == m for m in g["match"]))
        if hits:
            apis.append({"id": g["id"], "name": g["name"], "web": g["web"], "cost": g["cost"], "evidence": [h[1:-1].replace("/", ".") for h in hits[:3]]})
    perms = [{"name": p, "web": rules["permissions"].get(p.rsplit(".", 1)[-1], "no web version known")} for p in info["app"].get("permissions") or []]
    missing = {}
    for abi, libs in info["native"].items():
        have = {x["name"] for x in libs}
        if gone := sorted({d for x in libs for d in x.get("needed", []) if d not in have and d not in SYSTEM}):
            missing[abi] = gone
    audio = Counter(Path(n).suffix.lower() for n in names if Path(n).suffix.lower() in AUDIO)
    web = plan(info, str(app))["web"]
    score, reasons = _score(info, web, apis, shaders, missing)
    return {"app": info, "score": score, "reasons": reasons, "web": web, "android_apis": apis, "permissions": perms,
            "missing_libraries": missing, "shaders": shaders, "audio": {k: {"files": v, "note": AUDIO[k]} for k, v in audio.items()},
            "textures": {k: {"files": v, "note": TEXTURE[k]} for k, v in info["textures"].items()}}


def _score(info, web, apis, shaders, missing):
    """0 to 100. A rule of thumb, with every step listed so people can disagree with it."""
    score = BASE[web["effort"]]
    out = [[score, f"{info['engine']['name']}: {EFFORT[web['effort']]}"]]

    def take(n, why):
        nonlocal score
        if n:
            score -= n
            out.append([-n, why])

    for a in sorted(apis, key=lambda a: -a["cost"]):
        take(a["cost"], a["name"])
    if info["protection"]:
        take(25, "protected: " + ", ".join(info["protection"]))
    if missing:
        take(5, "libraries are missing from the package")
    if bad := sum(bool(s["problems"]) for s in shaders):
        take(min(10, bad), f"{bad} shaders need changes")
    if info["dex"]["obfuscated_ratio"] > 0.3 and web["route"] in ("java", "libgdx"):
        take(8, "Java names are obfuscated")
    gles = info["app"].get("gles") or "0"
    if gles > "3.0":
        take(5, f"asks for OpenGL ES {gles}; WebGL 2 matches 3.0")
    return max(0, min(100, score)), out


def verdict(score):
    return "good candidate" if score >= 70 else "possible with work" if score >= 45 else "hard" if score >= 20 else "very hard"


def to_markdown(r) -> str:
    info, e = r["app"], r["app"]["engine"]
    out = [f"# {info['app'].get('package') or info['file']}", "", f"**Portability: {r['score']}/100, {verdict(r['score'])}.** {r['web']['outcome'].rstrip('.')}.", "",
           f"{e['name']}{' ' + e['unity_version'] if 'unity_version' in e else ''}, {info['format'].upper()}, {human(info['size'])}", "", "## Score", ""]
    out += [f"- {n:+d} {why}" for n, why in r["reasons"]]
    out += ["", "A rule of thumb for planning, not a measurement."]

    def table(title, head, rows):
        if rows:
            out.extend(["", f"## {title}", "", "| " + " | ".join(head) + " |", "|" + " --- |" * len(head)])
            out.extend("| " + " | ".join(str(c).replace("|", "\\|") for c in row) + " |" for row in rows)

    table("Android features to replace", ("Feature", "On the web", "Seen as"), [(a["name"], a["web"], ", ".join(a["evidence"])) for a in r["android_apis"]])
    table("Permissions", ("Permission", "On the web"), [(p["name"], p["web"]) for p in r["permissions"]])
    table("Missing libraries", ("CPU type", "Not in this package"), [(k, ", ".join(v)) for k, v in r["missing_libraries"].items()])
    table("Shaders that need changes", ("File", "Why"), [(s["file"], "; ".join(s["problems"])) for s in r["shaders"] if s["problems"]])
    table("Audio", ("Type", "Files", "Note"), [(k, v["files"], v["note"]) for k, v in r["audio"].items()])
    table("Compressed textures", ("Type", "Files", "Note"), [(k, v["files"], v["note"]) for k, v in r["textures"].items()])
    if r["web"]["blockers"]:
        out += ["", "## In the way", ""] + [f"- {b}" for b in r["web"]["blockers"]]
    if info["warnings"]:
        out += ["", "## Watch out", ""] + [f"- {w}" for w in info["warnings"]]
    out += ["", "## Steps", ""] + [f"{i}. {s}" for i, s in enumerate(r["web"]["steps"], 1)]
    return "\n".join(out) + "\n"


CSS = """:root{color-scheme:light dark;--line:#8883;--dim:light-dark(#555,#aaa)}body{font:16px/1.6 system-ui,sans-serif;max-width:860px;margin:0 auto;padding:32px 20px}
h1{font-size:26px;overflow-wrap:anywhere}h2{font-size:18px;margin-top:36px}table{border-collapse:collapse;width:100%;font-size:14px}td,th{text-align:left;vertical-align:top;
padding:8px 12px 8px 0;border-bottom:1px solid var(--line);overflow-wrap:anywhere}th{color:var(--dim);font-weight:500}code{font-size:.92em}.wide{overflow-x:auto}"""


def to_html(md: str) -> str:
    """Just the Markdown that to_markdown writes."""
    def inline(t):
        t = html.escape(t.replace("\\|", "|"))
        return re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", t)

    out, rows, kind = [], [], None

    def close():
        nonlocal kind
        if rows:
            head, *body = rows
            cells = "".join(f"<tr>{''.join(f'<td>{inline(c)}</td>' for c in r)}</tr>" for r in body[1:])
            out.append(f"<div class=wide><table><tr>{''.join(f'<th>{inline(c)}</th>' for c in head)}</tr>{cells}</table></div>")
            rows.clear()
        if kind:
            out.append(f"</{kind}>")
            kind = None

    for line in md.splitlines():
        if line.startswith("|"):
            rows.append([c.strip() for c in re.split(r"(?<!\\)\|", line)[1:-1]])
            continue
        item = re.match(r"(- |\d+\. )(.*)", line)
        want = None if not item else "ul" if item[1] == "- " else "ol"
        if rows or kind != want:
            close()
        if item:
            if not kind:
                kind = want
                out.append(f"<{kind}>")
            out.append(f"<li>{inline(item[2])}</li>")
        elif m := re.match(r"(#+) (.*)", line):
            out.append(f"<h{len(m[1])}>{inline(m[2])}</h{len(m[1])}>")
        elif line:
            out.append(f"<p>{inline(line)}</p>")
    close()
    title = html.escape(md.splitlines()[0][2:])
    return (f'<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">'
            f'<title>{title}</title><style>{CSS}</style><body>{"".join(out)}<p><small>Kalagas {__version__}</small></p></body></html>')


def write(r, dest) -> Path:
    dest = Path(dest)
    md = to_markdown(r)
    text = to_html(md) if dest.suffix.lower() in (".html", ".htm") else json.dumps(r, indent=1, ensure_ascii=False) if dest.suffix.lower() == ".json" else md
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_text(text, "utf-8")
    return dest
