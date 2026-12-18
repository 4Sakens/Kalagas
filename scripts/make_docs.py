"""Write docs/TOOLS.md and docs/ENGINES.md from the data files. --check fails if they are out of date."""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "kalagas" / "data"
GROUPS = {"dex": "Java, smali and resources", "sign": "Signing", "unity": "Unity", "native": "Native code",
          "engine": "Other engines", "assets": "Models, textures, sound",
          "web": "Web compilers and runtimes", "engine-web": "Web game engines", "replace": "Replacing Android features", "test": "Testing"}
HOW = {"pip": "`kalagas tools install`", "jar": "`kalagas tools install`", "archive": "`kalagas tools install`",
       "binary": "`kalagas tools install`", "manual": "by hand", "library": "for developers", "reference": "used by a template or another tool",
       "dotnet": "`dotnet tool install`", "npm": "`npx`"}
EFFORT = {1: "easy", 2: "moderate", 3: "a real project", 4: "hard", 5: "very hard"}


def tools():
    d = json.loads((DATA / "tools.json").read_text("utf-8"))
    out = ["# Tools", "", f"Made from `kalagas/data/tools.json`. Versions and activity checked {d['checked']}.", ""]
    for key, title in GROUPS.items():
        out += [f"## {title}", "", "| Tool | What for | Version | Licence | Get it |", "| --- | --- | --- | --- | --- |"]
        rows = [t for t in d["tools"] if t["role"] == key]
        out += [f"| [{t['name']}]({t['repo']}) | {t['use']} | {t.get('version', '')} | {t['license']} | {HOW[t['kind']]} |" for t in rows]
        notes = [f"- **{t['name']}**: {' '.join(x for x in (t.get('note'), t.get('mcp')) if x)}" for t in rows if t.get("note") or t.get("mcp")]
        out += ["", *notes, ""] if notes else [""]
    return "\n".join(out)


def engines():
    out = ["# Engines", "", "Made from `kalagas/data/engines.json`. To support another engine, add an entry there.", "",
           "| Engine | Web port | What to expect |", "| --- | --- | --- |"]
    es = json.loads((DATA / "engines.json").read_text("utf-8"))["engines"]
    out += [f"| {e['name']} | {EFFORT[e['web']['effort']]} | {e['web']['outcome']} |" for e in es]
    for e in es:
        out += ["", f"## {e['name']}", "", f"Text: {e['translate'].replace('{app}', 'APP').replace('{decoded}', 'work/apktool')}"]
        if e["web"]["blockers"]:
            out += ["", "In the way of a web port:", ""] + [f"- {b}" for b in e["web"]["blockers"]]
    return "\n".join(out) + "\n"


def android():
    d = json.loads((DATA / "android_apis.json").read_text("utf-8"))
    out = ["# Android features on the web", "", "Made from `kalagas/data/android_apis.json`. `kalagas report APP` lists the ones an app uses.", "",
           "| Feature | On the web |", "| --- | --- |"]
    out += [f"| {g['name']} | {g['web']} |" for g in d["groups"]]
    out += ["", "## Permissions", "", "| Permission | On the web |", "| --- | --- |"] + [f"| `{k}` | {v} |" for k, v in d["permissions"].items()]
    return "\n".join(out) + "\n"


stale = []
for name, text in (("TOOLS.md", tools()), ("ENGINES.md", engines()), ("ANDROID.md", android())):
    path = ROOT / "docs" / name
    if "--check" in sys.argv:
        if not path.is_file() or path.read_text("utf-8") != text:
            stale.append(name)
    else:
        path.write_text(text, "utf-8")
if stale:
    sys.exit("out of date: " + ", ".join(stale) + ". Run python scripts/make_docs.py")
