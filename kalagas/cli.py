"""Command line. Every reading command takes --json so scripts and AI agents get structured output."""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from . import KalagasError, __version__


def out(args, data, text):
    print(json.dumps(data, indent=1, ensure_ascii=False) if args.json else text)


def log(msg):
    print(msg, file=sys.stderr, flush=True)


def cmd_identify(a):
    from .identify import identify, render
    info = identify(a.app)
    out(a, info, render(info))


def cmd_plan(a):
    from .identify import identify, plan, render_plan
    p = plan(identify(a.app), a.app)
    out(a, p, render_plan(p))


def cmd_report(a):
    from . import report
    r = report.analyse(a.app)
    if a.out:
        log(f"wrote {report.write(r, a.out)}")
    out(a, r, report.to_markdown(r))


def cmd_compare(a):
    from .compare import compare, render
    r = compare(a.before, a.after)
    out(a, r, render(r))


def cmd_jni(a):
    from .web import jni
    methods = jni.analyse(a.app)
    if a.stubs:
        log(f"wrote {jni.stubs(methods, a.stubs)}")
    out(a, methods, jni.render(methods))


def cmd_decompile(a):
    from .decompile import decompile
    r = decompile(a.app, a.out, a.only, a.force, log)
    lines = [f"{s['status']:<8} {s['stage']:<24} {(s.get('output') or s['detail']).splitlines()[0] if (s.get('output') or s['detail']) else ''}"
             for s in r["stages"]]
    out(a, r, "\n".join(lines) + f"\n\nRead {Path(a.out) / 'REPORT.md'} next.")
    if any(s["status"] == "failed" for s in r["stages"]):
        return 1


def cmd_build(a):
    from .rebuild import build
    path = build(a.folder, a.out, a.keystore, a.alias, log)
    out(a, {"apk": str(path)}, f"{path}\nA re-signed app cannot update the original. Uninstall the original first, which erases its saves.")


def cmd_strings(a):
    from . import strings
    if a.action == "export":
        n = strings.export(a.folder, a.out, a.lang, a.library)
        out(a, {"strings": n, "file": a.out}, f"{n} strings written to {a.out}")
    elif a.action == "check":
        problems = strings.check(a.file, a.folder)
        errors = sum(p["level"] == "error" for p in problems)
        text = "\n".join(f"{p['level']:<8} {p['key']}: {p['problem']}" for p in problems)
        out(a, problems, (text + "\n\n" if text else "") + f"{errors} errors, {len(problems) - errors} other notes")
        return 1 if errors else 0
    else:
        r = strings.apply(a.file, a.folder, a.lang, a.allow_errors)
        out(a, r, f"{r['applied']} translations written to {r['folder']}" + (f", {r['skipped']} skipped" if r["skipped"] else ""))


def cmd_unity(a):
    from . import unity
    if a.action == "export":
        r = unity.export(a.source, a.out, force=a.force)
        out(a, r, ", ".join(f"{v} {k}" for k, v in r["exported"].items()) + f"; {r['failed']} failed")
    elif a.action == "inspect":
        r = unity.inspect(a.source)
        out(a, r, unity.render_inspect(r))
    elif a.action == "text":
        n = unity.text_export(a.source, a.out)
        out(a, {"texts": n}, f"{n} text assets written to {a.out}")
    else:
        n = unity.text_apply(a.source, a.strings, a.out)
        out(a, {"changed": n}, f"{n} text assets changed" + (f" in {a.out}" if n else "; nothing was written"))


def cmd_tools(a):
    from . import tools
    if a.action == "list":
        rows = tools.registry()
        text = "\n".join(f"{'*' if tools.installed(t) else ' '} {t['id']:<16} {t['use']}" for t in rows)
        out(a, rows, text + "\n\n* installed")
        return None
    ids = [t["id"] for t in tools.registry() if t.get("core")] if a.core else a.ids
    if not ids:
        raise KalagasError("name the tools to install, or use --core")
    failed = 0
    for i in ids:
        try:
            print(tools.install(i, log))
        except KalagasError as exc:
            failed = 1
            log(f"{i}: {exc}")
    return failed


def cmd_doctor(a):
    from .tools import doctor
    rows = doctor()
    out(a, [{"check": n, "ok": ok, "detail": d} for n, ok, d in rows],
        "\n".join(f"{'ok' if ok else '--':<3} {n:<42} {d}" for n, ok, d in rows))


def cmd_web(a):
    from .web import scaffold, site, symbols
    if a.action == "symbols":
        r = symbols.analyse(a.app, a.abi)
        out(a, r, symbols.render(r))
    elif a.action == "scaffold":
        r = scaffold.scaffold(a.app, a.out, a.route, a.force)
        out(a, r, f"{r['route']} port starter in {r['folder']}. Read PORTING.md there.\n" + "\n".join("  - " + n for n in r["notes"]))
    elif a.action == "lift":
        from .web import lift
        if a.scan:
            rows = lift.scan(a.app, log)
            out(a, rows, lift.render_scan(rows))
        else:
            r = lift.lift(a.app, a.out, a.lib, a.force, log)
            out(a, r, f"lifted port in {r['folder']}\n" + "\n".join("  - " + n for n in r["notes"])
                + "\n\nBuild it: emcmake cmake -B build && cmake --build build -j4")
    elif a.action == "test":
        from .web import play
        r = play.play(a.folder, a.seconds, a.script, a.device, a.out, a.baseline, a.isolate)
        out(a, r, play.render(r))
        return 0 if r["ok"] else 1
    elif a.action == "optimize":
        from .package import human
        from .web.optimize import optimize
        r = optimize(a.folder, a.out, a.quality, a.max_side, a.audio_kbps, a.m4a, a.force)
        out(a, r, f"{human(r['before'])} to {human(r['after'])} in {a.out}\n" + "\n".join(f"  {k}: {human(v)} saved" for k, v in r["saved"].items())
            + "".join(f"\n  - {n}" for n in r["notes"]))
    elif a.action == "deploy":
        from .web.deploy import deploy
        made = deploy(a.folder, a.repo, a.host)
        out(a, made, "\n".join(f"wrote {m}" for m in made) + "\nNothing was published. Commit and push when you are ready.")
    elif a.action == "audit":
        r = site.audit(a.folder)
        text = "\n".join(f"{p['level']:<8} {p['file'] or '(site)'}: {p['problem']}" for p in r["problems"])
        from .package import human
        out(a, r, (text + "\n\n" if text else "") + f"{r['files']} files, {human(r['size'])}. " + ("No errors." if r["ok"] else "Fix the errors above."))
        return 0 if r["ok"] else 1
    elif a.action == "split":
        done = site.split(a.folder, a.mb)
        out(a, {"split": done}, f"split {', '.join(done)}" if done else "nothing is over the limit")
    else:
        srv = site.server(a.folder, a.port, a.lan, not a.no_isolation)
        log(f"http://localhost:{srv.server_address[1]}  (Ctrl+C stops it)")
        if a.lan:
            log("Open to your local network. Service workers and threads need https on other devices, so use a tunnel or Pages for those.")
        try:
            srv.serve_forever()
        except KeyboardInterrupt:
            srv.server_close()


def cmd_mcp(a):
    from .mcp import serve
    serve(Path(a.root))


def parser():
    j = argparse.ArgumentParser(add_help=False)
    j.add_argument("--json", action="store_true", help="structured output")
    p = argparse.ArgumentParser(prog="kalagas", description="Take an Android app apart, translate it, rebuild it, or port it to the web.")
    p.add_argument("--version", action="version", version=__version__)
    sub = p.add_subparsers(dest="cmd", required=True, metavar="command")

    def add(to, name, fn, help):
        c = to.add_parser(name, help=help, parents=[j], description=help)
        c.set_defaults(fn=fn)
        return c

    def actions(name, fn, help):
        g = sub.add_parser(name, help=help, description=help).add_subparsers(dest="action", required=True, metavar="action")
        return lambda action, text: add(g, action, fn, text)

    add(sub, "identify", cmd_identify, "engine, versions, CPU types, protection").add_argument("app")
    add(sub, "plan", cmd_plan, "what to do with this app, step by step").add_argument("app")
    c = add(sub, "report", cmd_report, "portability score, Android features to replace, missing parts")
    c.add_argument("app")
    c.add_argument("-o", "--out", help="also write a .html, .md or .json file")
    c = add(sub, "compare", cmd_compare, "what changed between two builds")
    c.add_argument("before")
    c.add_argument("after")
    c = add(sub, "decompile", cmd_decompile, "run every decompiler that fits, and write REPORT.md")
    c.add_argument("app")
    c.add_argument("-o", "--out", default="work")
    c.add_argument("--only", nargs="+", choices=("raw", "resources", "java", "engine"))
    c.add_argument("--force", action="store_true", help="replace an output folder Kalagas made earlier")
    c = add(sub, "jni", cmd_jni, "native methods with exact C prototypes")
    c.add_argument("app")
    c.add_argument("--stubs", metavar="FILE.c")
    c = add(sub, "build", cmd_build, "Apktool folder to aligned, signed APK")
    c.add_argument("folder")
    c.add_argument("-o", "--out", default="rebuilt.apk")
    c.add_argument("--keystore")
    c.add_argument("--alias")

    act = actions("strings", cmd_strings, "translate Android text")
    c = act("export", "write strings to a JSON file")
    c.add_argument("folder")
    c.add_argument("-o", "--out", default="strings.json")
    c.add_argument("--lang", required=True)
    c.add_argument("--library", action="store_true", help="include text that comes from libraries")
    c = act("check", "find lost placeholders, broken tags and missing text")
    c.add_argument("file")
    c.add_argument("folder", nargs="?")
    c = act("apply", "write translations into the decoded app")
    c.add_argument("file")
    c.add_argument("folder")
    c.add_argument("--lang")
    c.add_argument("--allow-errors", action="store_true", help="skip broken entries instead of stopping")

    act = actions("unity", cmd_unity, "Unity assets and text (needs UnityPy)")
    c = act("export", "textures, sprites, audio, text and meshes")
    c.add_argument("source")
    c.add_argument("-o", "--out", default="unity-assets")
    c.add_argument("--force", action="store_true")
    c = act("inspect", "what is inside, what depends on what, and what is missing or broken")
    c.add_argument("source")
    c = act("text", "write text assets to a JSON file")
    c.add_argument("source")
    c.add_argument("-o", "--out", default="unity-text.json")
    c = act("apply", "write translated text assets into a copy of one Unity file")
    c.add_argument("source")
    c.add_argument("strings")
    c.add_argument("-o", "--out", required=True)

    act = actions("web", cmd_web, "optional web port")
    c = act("symbols", "which native calls a browser can handle")
    c.add_argument("app")
    c.add_argument("--abi")
    c = act("scaffold", "create a port starter for this engine")
    c.add_argument("app")
    c.add_argument("-o", "--out", default="web")
    c.add_argument("--route", choices=("html5", "native", "unity", "godot", "libgdx", "java", "flash"))
    c.add_argument("--force", action="store_true")
    c = act("lift", "experimental: recompile the app's ARM64 library for the browser (needs Rust)")
    c.add_argument("app")
    c.add_argument("-o", "--out", default="web")
    c.add_argument("--lib", action="append", help="library the app loads; repeat for more. What it needs is added by itself")
    c.add_argument("--scan", action="store_true", help="only report how much can be lifted")
    c.add_argument("--force", action="store_true")
    c = act("serve", "local server with the right headers")
    c.add_argument("folder", nargs="?", default=".")
    c.add_argument("--port", type=int, default=8080)
    c.add_argument("--lan", action="store_true", help="let other devices on your network connect")
    c.add_argument("--no-isolation", action="store_true", help="leave out COOP/COEP, like GitHub Pages does")
    c = act("test", "open the build in a real browser: errors, speed, memory, picture (needs Playwright)")
    c.add_argument("folder", nargs="?", default=".")
    c.add_argument("--seconds", type=float, default=8)
    c.add_argument("--script", help='JSON steps, such as [{"tap": [0.5, 0.5]}, {"wait": 2}, {"key": "Space", "ms": 500}]')
    c.add_argument("--device", choices=("desktop", "ipad", "phone"), default="desktop", help="screen size and touch only, not real hardware")
    c.add_argument("--isolate", action="store_true", help="send COOP and COEP headers")
    c.add_argument("--baseline", help="an earlier screen.png that this run should look like")
    c.add_argument("-o", "--out", help="folder for screen.png and result.json")
    c = act("optimize", "write a smaller copy: pictures, sound and WebAssembly")
    c.add_argument("folder")
    c.add_argument("-o", "--out", required=True)
    c.add_argument("--quality", type=int, default=85, help="for JPEG and WebP")
    c.add_argument("--max-side", type=int, help="shrink pictures larger than this many pixels")
    c.add_argument("--audio-kbps", type=int, help="re-encode sound at this rate")
    c.add_argument("--m4a", action="store_true", help="turn .ogg into .m4a for older iPads")
    c.add_argument("--force", action="store_true")
    c = act("deploy", "write the GitHub Pages workflow or Netlify headers; publishes nothing")
    c.add_argument("folder")
    c.add_argument("--repo", default=".", help="the repository folder")
    c.add_argument("--host", choices=("pages", "netlify"), default="pages")
    c = act("audit", "find what will break on a real host or an iPad")
    c.add_argument("folder", nargs="?", default=".")
    c = act("split", "cut files that are too large for GitHub")
    c.add_argument("folder", nargs="?", default=".")
    c.add_argument("--mb", type=int, default=90)

    act = actions("tools", cmd_tools, "the open-source tools Kalagas runs")
    act("list", "every tool and what it is for")
    c = act("install", "download pinned versions")
    c.add_argument("ids", nargs="*")
    c.add_argument("--core", action="store_true", help="Apktool, JADX, APKEditor and the signer")
    add(sub, "doctor", cmd_doctor, "check this computer")
    c = add(sub, "mcp", cmd_mcp, "run as an MCP server for AI agents")
    c.add_argument("--root", default=".", help="the only folder the agent may read and write")
    return p


def main(argv=None) -> int:
    for s in (sys.stdout, sys.stderr):
        if hasattr(s, "reconfigure"):
            s.reconfigure(encoding="utf-8", errors="replace")
    args = parser().parse_args(argv)
    try:
        return args.fn(args) or 0
    except KalagasError as exc:
        log(f"error: {exc}")
        return 2
    except KeyboardInterrupt:
        return 130
    except BrokenPipeError:
        sys.stderr.close()
        return 0
