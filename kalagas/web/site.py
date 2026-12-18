"""Serve, check and split a finished web build."""
from __future__ import annotations

import http.server
import json
import mimetypes
import posixpath
import re
from functools import partial
from pathlib import Path
from urllib.parse import unquote

from .. import KalagasError
from ..package import human

MB = 1_000_000
TYPES = {".wasm": "application/wasm", ".js": "text/javascript", ".mjs": "text/javascript", ".json": "application/json",
         ".data": "application/octet-stream", ".pck": "application/octet-stream", ".webmanifest": "application/manifest+json",
         ".ktx2": "image/ktx2", ".ogg": "audio/ogg", ".m4a": "audio/mp4"}
TEXT = {".html", ".js", ".css", ".json", ".mjs"}


def content_type(name) -> str:
    return TYPES.get(Path(name).suffix.lower()) or mimetypes.guess_type(str(name))[0] or "application/octet-stream"


class Handler(http.server.SimpleHTTPRequestHandler):
    isolate = True

    def end_headers(self):
        self.send_header("Cache-Control", "no-cache")
        if self.isolate:
            self.send_header("Cross-Origin-Opener-Policy", "same-origin")
            self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        super().end_headers()

    def guess_type(self, path):
        return content_type(path)


def server(folder, port=8080, lan=False, isolate=True) -> http.server.ThreadingHTTPServer:
    if not (Path(folder) / "index.html").is_file():
        raise KalagasError(f"{folder} has no index.html")
    handler = type("H", (Handler,), {"isolate": isolate})
    return http.server.ThreadingHTTPServer(("0.0.0.0" if lan else "127.0.0.1", port),
                                           partial(handler, directory=str(folder)))


def _files(folder: Path):
    return [p for p in folder.rglob("*") if p.is_file() and not any(x.startswith(".") for x in p.relative_to(folder).parts)]


def audit(folder) -> dict:
    folder = Path(folder)
    if not folder.is_dir():
        raise KalagasError(f"no such folder: {folder}")
    files = _files(folder)
    names = {p.relative_to(folder).as_posix() for p in files}
    lower = {n.lower(): n for n in names}
    found = []

    def add(level, where, msg):
        found.append({"level": level, "file": where, "problem": msg})

    if "index.html" not in names:
        add("error", "", "no index.html at the top level")
    total = sum(p.stat().st_size for p in files)
    if total > 1000 * MB:
        add("error", "", f"{human(total)} in total; GitHub Pages sites may be at most 1 GB")
    chunked = set()
    if "kalagas-chunks.json" in names:
        chunked = set(json.loads((folder / "kalagas-chunks.json").read_text("utf-8"))["files"])
    isolated = any("kalagas-sw.js" in n or "coi-serviceworker" in n for n in names)
    for p in files:
        rel, size, ext = p.relative_to(folder).as_posix(), p.stat().st_size, p.suffix.lower()
        if size > 100 * 1024 * 1024:
            add("error", rel, f"{human(size)}; GitHub refuses files over 100 MB. Run: kalagas web split")
        if ext == ".wasm" and size > 80 * MB:
            add("warning", rel, f"{human(size)} of code; iPads may run out of memory while compiling it")
        if ext == ".so":
            add("error", rel, "Android machine code; a browser cannot load it")
        if ext == ".dds":
            add("warning", rel, "DDS textures do not work on iPad or iPhone")
        if ext not in TEXT or size > 8 * MB:
            continue
        text = p.read_text("utf-8", "replace")
        if ext == ".html":
            if not re.search(r'<meta[^>]+name=["\']viewport', text, re.I):
                add("warning", rel, "no viewport tag, so phones and tablets show it zoomed out")
            for m in re.finditer(r'(?:src|href)\s*=\s*["\']([^"\'#?]+)', text):
                url = m[1]
                if re.match(r"(?:[a-z][a-z0-9+.-]*:|//)", url, re.I):
                    if url.lower().startswith("http://"):
                        add("error", rel, f"{url} is not https, so browsers block it")
                    continue
                if url.startswith("/"):
                    add("error", rel, f"{url} starts with /, which breaks on GitHub project pages. Use a relative path")
                    continue
                # Work on the text of the path. Asking Windows or macOS would hide wrong letter case.
                want = posixpath.normpath(posixpath.join(posixpath.dirname(rel), unquote(url)))
                if want.startswith("..") or want in names or want in chunked or "{{" in url or (folder / want).is_dir():
                    continue
                real = lower.get(want.lower())
                add("error", rel, f"{url} should be spelled {real}; web servers are case-sensitive" if real
                    else f"{url} does not exist")
        if ext == ".js":
            if re.search(r"\bnew SharedArrayBuffer\b|shared:\s*(?:true|!0)", text) and not isolated:
                add("warning", rel, "uses threads, which need COOP and COEP headers or kalagas-sw.js")
            if "file:///android_asset" in text:
                add("error", rel, "loads file:///android_asset paths; use relative paths")
    found.sort(key=lambda f: (f["level"] != "error", f["file"]))
    return {"files": len(files), "size": total, "problems": found, "ok": not any(f["level"] == "error" for f in found)}


def split(folder, limit_mb=90) -> list[str]:
    """Cut files above the limit into parts that kalagas-sw.js joins again in the browser."""
    folder = Path(folder)
    if not 1 <= limit_mb <= 100:
        raise KalagasError("--mb must be between 1 and 100")
    if not (folder / "kalagas-sw.js").is_file() or not (folder / "index.html").is_file():
        raise KalagasError("this needs a page made by kalagas web scaffold (kalagas-sw.js and index.html)")
    index = folder / "index.html"
    html = index.read_text("utf-8")
    if not re.search(r"chunks:\s*(true|false)", html):
        raise KalagasError("index.html has no window.KALAGAS chunks setting to switch on")
    manifest = folder / "kalagas-chunks.json"
    data = json.loads(manifest.read_text("utf-8")) if manifest.is_file() else {"files": {}}
    limit, done = limit_mb * 1024 * 1024, []
    for p in _files(folder):
        size, rel = p.stat().st_size, p.relative_to(folder).as_posix()
        if size <= limit:
            continue
        if p.suffix.lower() in (".html", ".js"):
            raise KalagasError(f"{rel} is too large to split safely; move its data into a separate file")
        parts = []
        with open(p, "rb") as f:
            while block := f.read(limit):
                name = f"{rel}.part{len(parts):03d}"
                (folder / name).write_bytes(block)
                parts.append(name)
        if sum((folder / n).stat().st_size for n in parts) != size:
            raise KalagasError(f"splitting {rel} went wrong; the original is untouched")
        data["files"][rel] = {"size": size, "type": content_type(rel), "parts": parts}
        manifest.write_text(json.dumps(data, indent=1), "utf-8")
        p.unlink()
        done.append(rel)
    if done:
        index.write_text(re.sub(r"chunks:\s*false", "chunks: true", html), "utf-8")
    return done
