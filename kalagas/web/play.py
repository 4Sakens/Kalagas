"""Open a build in a real browser, play a short script, and report errors, speed and memory."""
from __future__ import annotations

import json
import shutil
import threading
import time
from pathlib import Path

from .. import KalagasError
from . import site

DEVICES = {"desktop": {"viewport": {"width": 1280, "height": 720}},
           "ipad": {"viewport": {"width": 1180, "height": 820}, "has_touch": True, "device_scale_factor": 2},
           "phone": {"viewport": {"width": 844, "height": 390}, "has_touch": True, "device_scale_factor": 2}}
PROBE = """(() => {
  const k = (window.__kalagas = { frames: [], memories: [] });
  let last;
  const tick = (t) => { if (last) k.frames.push(t - last); last = t; requestAnimationFrame(tick); };
  requestAnimationFrame(tick);
  const Memory = WebAssembly.Memory;
  WebAssembly.Memory = new Proxy(Memory, { construct: (T, a) => { const m = new T(...a); k.memories.push(m); return m; } });
  const note = (r) => { for (const e of Object.values((r.instance || r).exports || {})) if (e instanceof Memory) k.memories.push(e); return r; };
  for (const f of ["instantiate", "instantiateStreaming"]) { const o = WebAssembly[f]; if (o) WebAssembly[f] = (...a) => o.apply(WebAssembly, a).then(note); }
})();"""


def _browser(p):
    args = ["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--autoplay-policy=user-gesture-required"]
    try:
        return p.chromium.launch(args=args)
    except Exception:
        exe = next((x for n in ("google-chrome", "chromium", "chromium-browser", "chrome", "msedge", "brave-browser") if (x := shutil.which(n))), None)
        if not exe:
            raise KalagasError("no browser found. Run: playwright install chromium") from None
        return p.chromium.launch(executable_path=exe, args=args)


def _step(page, s, size):
    w, h = size["width"], size["height"]
    if "tap" in s:
        x, y = s["tap"]
        page.mouse.move(x * w, y * h)
        page.mouse.down()
        page.wait_for_timeout(s.get("ms", 60))
        page.mouse.up()
    elif "drag" in s:
        (x1, y1), (x2, y2) = s["drag"]
        page.mouse.move(x1 * w, y1 * h)
        page.mouse.down()
        page.mouse.move(x2 * w, y2 * h, steps=12)
        page.mouse.up()
    elif "key" in s:
        page.keyboard.down(s["key"])
        page.wait_for_timeout(s.get("ms", 60))
        page.keyboard.up(s["key"])
    elif "wait" in s:
        page.wait_for_timeout(s["wait"] * 1000)
    elif "expect" in s:
        if not page.evaluate(f"() => !!({s['expect']})"):
            return f"expected {s['expect']}"
    else:
        raise KalagasError(f"unknown step {s}; use tap, drag, key, wait or expect")
    return None


def play(folder, seconds=8, script=None, device="desktop", out=None, baseline=None, isolate=False) -> dict:
    try:
        from playwright.sync_api import sync_playwright
    except ImportError as exc:
        raise KalagasError("this needs Playwright: pip install playwright && playwright install chromium") from exc
    steps = json.loads(Path(script).read_text("utf-8")) if script else []
    out = Path(out) if out else None
    srv = site.server(folder, 0, isolate=isolate)
    quiet = srv.RequestHandlerClass.func
    quiet.log_message = lambda *a: None
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    origin = f"http://localhost:{srv.server_address[1]}"
    errors, requests, failed = [], {}, []
    try:
        with sync_playwright() as p:
            b = _browser(p)
            ctx = b.new_context(**DEVICES[device])
            page = ctx.new_page()
            page.add_init_script(PROBE)
            page.on("pageerror", lambda e: errors.append(str(e)))
            page.on("console", lambda m: errors.append(m.text) if m.type == "error" and "GL Driver Message" not in m.text else None)
            page.on("response", lambda r: requests.__setitem__(r.url, r.status))
            page.on("requestfailed", lambda r: failed.append(r.url))
            t = time.monotonic()
            page.goto(origin, wait_until="load", timeout=60_000)
            load = time.monotonic() - t
            page.wait_for_timeout(1000)
            for s in steps:
                if why := _step(page, s, DEVICES[device]["viewport"]):
                    errors.append(why)
            page.wait_for_timeout(seconds * 1000)
            stats = page.evaluate("""() => { const k = window.__kalagas, f = k.frames.slice(-600).sort((a, b) => a - b);
                return { fps: f.length ? 1000 * f.length / f.reduce((a, b) => a + b, 0) : 0, slow_frame_ms: f[Math.floor(f.length * 0.95)] || 0,
                  wasm_bytes: Math.max(0, ...k.memories.map((m) => m.buffer.byteLength)), js_bytes: performance.memory?.usedJSHeapSize || 0,
                  download_bytes: performance.getEntriesByType("resource").reduce((a, r) => a + r.encodedBodySize, 0) }; }""")
            shot = page.screenshot()
            b.close()
    finally:
        srv.shutdown()
        srv.server_close()
    errors += [f"{u.removeprefix(origin)} answered {c}" for u, c in requests.items() if c >= 400 and not u.endswith("favicon.ico")]
    errors += [f"{u.removeprefix(origin)} did not load" for u in failed if u.startswith(origin)]
    errors = [e for e in dict.fromkeys(errors) if "favicon.ico" not in e and not e.startswith("Failed to load resource")]
    r = {"device": device, "errors": errors, "load_seconds": round(load, 2), **{k: round(v, 1) for k, v in stats.items()}}
    r.update(_picture(shot, out, baseline))
    r["ok"] = not errors and not r.get("blank") and not r.get("changed")
    if out:
        (out / "result.json").write_text(json.dumps(r, indent=1), "utf-8")
    return r


def _picture(shot: bytes, out, baseline) -> dict:
    r = {}
    if out:
        out.mkdir(parents=True, exist_ok=True)
        (out / "screen.png").write_bytes(shot)
        r["screenshot"] = str(out / "screen.png")
    try:
        import io

        from PIL import Image, ImageChops
    except ImportError:
        if baseline:
            raise KalagasError("comparing pictures needs Pillow: pip install pillow") from None
        return r
    im = Image.open(io.BytesIO(shot)).convert("RGB")
    r["blank"] = im.getcolors(maxcolors=4) is not None and len(im.getcolors(maxcolors=4)) == 1
    if baseline:
        old = Image.open(baseline).convert("RGB")
        if old.size != im.size:
            r.update(changed=True, difference=1.0)
        else:
            diff = ImageChops.difference(old, im).convert("L").point(lambda v: 255 if v > 24 else 0)
            r["difference"] = round(diff.histogram()[255] / (im.width * im.height), 4)
            r["changed"] = r["difference"] > 0.02
            if out and r["changed"]:
                diff.save(out / "difference.png")
    return r


def render(r) -> str:
    out = [f"{'ok' if r['ok'] else 'problems found'}: {r['fps']:.0f} frames a second, slowest 5% over {r['slow_frame_ms']:.0f} ms, loaded in {r['load_seconds']} s",
           f"download {r['download_bytes'] / 1e6:.1f} MB, WebAssembly memory {r['wasm_bytes'] / 1e6:.0f} MB"]
    if r.get("blank"):
        out.append("the page is one flat colour")
    if "difference" in r:
        out.append(f"{r['difference']:.1%} of the picture differs from the baseline")
    out += [f"  error: {e[:300]}" for e in r["errors"][:20]]
    if "screenshot" in r:
        out.append(f"picture: {r['screenshot']}")
    out.append("Speed here comes from software rendering on this computer. Measure on a real device before judging it.")
    return "\n".join(out)
