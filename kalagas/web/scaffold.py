"""Create a web port starter that fits the engine."""
from __future__ import annotations

import html
import json
import re
import shutil
from pathlib import Path

from .. import KalagasError
from ..identify import identify, plan
from ..package import Package, clean_dir
from . import jni

TEMPLATES = Path(__file__).parent.parent / "templates"
ROUTES = ("html5", "native", "unity", "godot", "libgdx", "java", "flash")
RUNTIME = ("kalagas-runtime.js", "kalagas-sw.js")
CONFIG = "<script>window.KALAGAS = { isolate: false, chunks: false, keys: {} };</script>"


def _copy(name, out: Path, values: dict):
    src = TEMPLATES / name
    for p in sorted(src.rglob("*")):
        if not p.is_file():
            continue
        dest = out / p.relative_to(src)
        dest.parent.mkdir(parents=True, exist_ok=True)
        text = p.read_text("utf-8")
        for k, v in values.items():
            text = text.replace("{{" + k + "}}", v)
        dest.write_text(text, "utf-8")


def web_root(names) -> str | None:
    """Folder in the package that holds the main page of an HTML5 game."""
    pages = [n for n in names if n.startswith("assets/") and n.endswith("/index.html") or n == "assets/index.html"]
    pages = [n for n in pages if "flutter_assets" not in n]
    return min(pages, key=lambda n: (n.count("/"), len(n))).rsplit("/", 1)[0] if pages else None


def _icon(pkg: Package, out: Path) -> str | None:
    """The app's launcher picture, for the loading screen and the home screen."""
    found = [n for n in pkg.names() if re.search(r"^res/.*(ic_launcher|app_icon|/icon)[^/]*\.(png|webp)$", n)
             and not re.search(r"(foreground|background|monochrome|round)", n)]
    if not found:
        return None
    best = max(found, key=lambda n: pkg.entries[n][1].file_size)
    name = "kalagas-icon" + Path(best).suffix
    (out / name).write_bytes(pkg.read(best))
    return name


def _manifest(out: Path, title: str, icon: str | None):
    data = {"name": title, "short_name": title[:24], "start_url": "./", "display": "fullscreen", "orientation": "any",
            "background_color": "#000000", "theme_color": "#000000"}
    if icon:
        data["icons"] = [{"src": icon, "sizes": "any", "type": "image/" + icon.rsplit(".", 1)[1]}]
    (out / "kalagas.webmanifest").write_text(json.dumps(data, indent=1, ensure_ascii=False), "utf-8")


def _html5(pkg: Package, out: Path, title: str) -> list[str]:
    root = web_root(pkg.names())
    if not root:
        raise KalagasError("no index.html inside the app's assets")
    for n in pkg.names():
        if n.startswith(root + "/"):
            pkg.extract(n, out, strip=root)
    for f in (*RUNTIME, "cordova-stub.js"):
        shutil.copyfile(TEMPLATES / "common" / f, out / f)
    index = out / "index.html"
    text = index.read_text("utf-8-sig", "replace")
    notes = []
    # The app's bridge script does not exist in a browser. Point the tag at the stand-in, or add it.
    text, swapped = re.subn(r'(<script\b[^>]*\bsrc=["\'])[^"\']*(?:cordova|capacitor|phonegap)\.js(["\'])',
                            r"\1cordova-stub.js\2", text, flags=re.I)
    _manifest(out, title, _icon(pkg, out))
    head = f'<link rel="manifest" href="kalagas.webmanifest">\n{CONFIG}\n<script src="kalagas-runtime.js"></script>\n'
    if not swapped:
        head += '<script src="cordova-stub.js"></script>\n'
    if not re.search(r'name=["\']viewport', text, re.I):
        head += '<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">\n'
    if csp := re.search(r'<meta[^>]+Content-Security-Policy[^>]*>', text, re.I):
        notes.append(f"index.html sets a Content-Security-Policy. If scripts are blocked, loosen it: `{csp[0][:160]}`")
    new, n = re.subn(r"(<head\b[^>]*>)", lambda m: m[1] + "\n" + head, text, count=1, flags=re.I)
    index.write_text(new if n else head + text, "utf-8")
    plugins = set()
    for p in out.rglob("*.js"):
        if p.name.startswith(("kalagas-", "cordova-stub")):
            continue
        src = p.read_text("utf-8", "replace")
        plugins |= set(re.findall(r'\bexec\(\s*[^;]{0,200}?["\'](\w+)["\']\s*,\s*["\']\w+["\']\s*,\s*\[', src))
        if "file:///android_asset" in src:
            notes.append(f"{p.relative_to(out).as_posix()} loads file:///android_asset paths. Make them relative")
    if plugins:
        notes.append("Native plugins it may call: " + ", ".join(sorted(plugins)) + ". Add web versions in cordova-stub.js")
    return notes


def scaffold(app, out, route=None, force=False) -> dict:
    info = identify(app)
    p = plan(info, str(app))
    auto = p["web"]["route"]
    with Package(app) as pkg:
        if not route:
            route = auto
            if route == "html5" and not web_root(pkg.names()):
                route = None
        if route not in (*ROUTES, None):
            if route not in ("love", "renpy", "gamemaker", "rewrite"):
                raise KalagasError(f"unknown route {route!r}; choose from {', '.join(ROUTES)}")
            route = None
        out = clean_dir(Path(out), force)
        title = str(info["app"].get("label") or "")
        if not title or title.startswith(("@", "?")):
            title = (info["app"].get("package") or Path(app).stem).split(".")[-1].replace("_", " ").title()
        title = re.sub(r"[\"\\{}$\x00-\x1f]", "", title)[:80]
        values = {"TITLE": html.escape(title) if route == "native" else title, "CHUNKS": "false",
                  "GLES3": "ON" if (info["app"].get("gles") or "0") >= "3" else "OFF"}
        notes = []
        if route == "html5":
            notes = _html5(pkg, out, title)
        elif route:
            if route != "flash":
                _copy(route, out, values)
            if route == "native":
                for f in RUNTIME:
                    shutil.copyfile(TEMPLATES / "common" / f, out / f)
                icon = _icon(pkg, out)
                _manifest(out, title, icon)
                index = out / "index.html"
                picture = f'<img src="{icon}" alt="" width="96" height="96">' if icon else ""
                index.write_text(index.read_text("utf-8").replace("{{ICON}}", picture), "utf-8")
                methods = jni.analyse(app)
                if methods:
                    jni.stubs(methods, out / "src" / "jni_exports.c")
                    notes.append(f"src/jni_exports.c has stubs for {len(methods)} native methods")
            if route in ("native", "libgdx"):
                for n in pkg.names():
                    if n.startswith("assets/"):
                        pkg.extract(n, out / "assets", strip="assets")
            if route == "flash":
                for n in pkg.names():
                    if n.lower().endswith(".swf"):
                        pkg.extract(n, out, strip="assets")
                notes.append("Add Ruffle (https://ruffle.rs) and open the largest .swf with it")
    _notes(out, info, p, route, notes)
    return {"route": route or "manual", "folder": str(out), "notes": notes}


BUILD = {
    "html5": ["kalagas web serve .", "kalagas web audit ."],
    "native": ["emcmake cmake -B build", "cmake --build build", "kalagas web serve site", "kalagas web audit site"],
    "unity": ["copy Editor/ into the project's Assets/Editor", "Kalagas > Build Web in the Unity menu"],
    "godot": ["copy export_presets.cfg into the project", "godot --headless --export-release Web ../web/index.html"],
    "libgdx": ["gradle gdx_teavm_web_js_run"], "java": ["gradle build"], "flash": ["kalagas web serve ."],
}


def _notes(out, info, p, route, notes):
    w = p["web"]
    lines = [f"# Web port: {info['app'].get('package') or info['file']}", "",
             f"Engine: {p['engine']}. {w['outcome']}.", "", "## Build", ""]
    lines += [f"1. `{c}`" if c.split()[0] in ("kalagas", "emcmake", "cmake", "godot", "gradle") else f"1. {c}"
              for c in BUILD.get(route, w["steps"])]
    if w["blockers"]:
        lines += ["", "## What stands in the way", ""] + [f"- {b}" for b in w["blockers"]]
    if notes:
        lines += ["", "## Found in this app", ""] + [f"- {n}" for n in notes]
    lines += ["", "## Done when", "",
              "- [ ] It starts with no red lines on the page (add `?debug` to the address to see the full log)",
              "- [ ] Sound plays after the first touch", "- [ ] Touch and keyboard both work",
              "- [ ] Progress is still there after a reload", "- [ ] It survives 10 minutes on the slowest device you care about",
              "- [ ] `kalagas web audit` reports no errors", ""]
    (out / "PORTING.md").write_text("\n".join(lines), "utf-8")
