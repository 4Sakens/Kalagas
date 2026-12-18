"""Run the right decompilers for the engine and write one report about what came out."""
from __future__ import annotations

import json
from pathlib import Path

from . import KalagasError, tools
from .identify import identify, plan, render, render_plan
from .package import Package, clean_dir

ONLY = ("raw", "resources", "java", "engine")


def decompile(app, out, only=None, force=False, log=print) -> dict:
    app, out = Path(app).resolve(), Path(out)
    wanted = set(only or ONLY)
    if bad := wanted - set(ONLY):
        raise KalagasError(f"unknown stage {', '.join(bad)}; choose from {', '.join(ONLY)}")
    info = identify(app)
    if info["format"] == "aab":
        raise KalagasError("turn the AAB into an APK first: bundletool build-apks --mode=universal "
                           "(https://github.com/google/bundletool)")
    out = clean_dir(out, force).resolve()
    results = []

    def stage(name, where, fn, tool=None):
        if tool and not tools.installed(tools.get(tool)):
            results.append({"stage": name, "status": "skipped", "detail": f"run: kalagas tools install {tool}"})
            return
        log(f"[{name}]")
        try:
            detail = fn() or ""
            results.append({"stage": name, "status": "ok", "output": where, "detail": detail})
        except KalagasError as exc:
            results.append({"stage": name, "status": "failed", "detail": str(exc)})

    single = app
    with Package(app) as pkg:
        bundled = len(pkg.archives) > 1 or pkg.kind != "apk"
        if "raw" in wanted:
            def raw():
                for n in pkg.names():
                    if n.startswith(("assets/", "lib/", "assemblies/")):
                        pkg.extract(n, out / "raw")
            stage("raw files", "raw/", raw)
    if bundled:
        merged = out / "merged.apk"
        stage("merge splits", "merged.apk",
              lambda: tools.run("apkeditor", "m", "-i", app, "-o", merged) and None, "apkeditor")
        single = merged if merged.is_file() else app
    usable = not bundled or single != app
    if "resources" in wanted and usable:
        # Apktool creates its own output folder.
        stage("resources and smali", "apktool/",
              lambda: tools.run("apktool", "d", "-f", "-o", out / "apktool", single) and None, "apktool")
    if "java" in wanted and usable:
        def jadx():
            # JADX exits non-zero when some methods fail, and still writes everything else.
            r = tools.run("jadx", "-d", out / "java", "--show-bad-code", single, ok=range(256))
            if not (out / "java").is_dir():
                raise KalagasError("JADX wrote nothing:\n" + (r.stdout + r.stderr)[-1500:])
            return "some methods did not decompile cleanly" if r.returncode else ""
        stage("java", "java/", jadx, "jadx")
    if "engine" in wanted:
        _engine(info, single, app, out, stage, log)

    report = {"app": info, "stages": results}
    (out / "report.json").write_text(json.dumps(report, indent=1, ensure_ascii=False), "utf-8")
    p = plan(info, str(app), str(out / "apktool"))
    lines = ["# " + (info["app"].get("package") or info["file"]), "", "```", render(info), "```", "",
             "| Stage | Result | Output or next step |", "| --- | --- | --- |"]
    for r in results:
        note = (r.get("output", "") + " " + r["detail"]).strip().splitlines()
        lines.append(f"| {r['stage']} | {r['status']} | {(note or [''])[0]} |")
    lines += ["", "```", render_plan(p), "```", ""]
    (out / "REPORT.md").write_text("\n".join(lines), "utf-8")
    return report


def _engine(info, single, app, out, stage, log):
    kind = info["engine"]["id"]
    raw = out / "raw" / "assets"
    if kind.startswith("unity"):
        from . import assetripper
        stage("unity project", "unity-project/",
              lambda: assetripper.export(app, out / "unity-project", log=log), "assetripper")
    if kind == "unity-il2cpp":
        for fmt, where in (("dll_il_recovery", "cpp2il-dll"), ("diffable-cs", "cpp2il-cs")):
            stage(f"il2cpp {fmt}", where + "/", lambda f=fmt, w=where: tools.run(
                "cpp2il", f"--game-path={single}", f"--output-as={f}", f"--output-to={out / w}") and None, "cpp2il")
        lib = next((p for a in ("arm64-v8a", "armeabi-v7a") if (p := out / "raw/lib" / a / "libil2cpp.so").is_file()), None)
        meta = raw / "bin/Data/Managed/Metadata/global-metadata.dat"
        if lib and meta.is_file():
            stage("il2cpp ghidra script", "il2cpp-ghidra/", lambda: tools.run(
                "il2cppinspector", "process", lib, meta, "-o", out / "il2cpp-ghidra",
                "--output-disassembler-metadata", "--disassembler", "Ghidra", "--output-csharp-stub") and None, "il2cppinspector")
    elif kind == "godot":
        stage("godot project", "godot-project/", lambda: tools.run(
            "gdre", "--headless", f"--recover={single}", f"--output={out / 'godot-project'}") and None, "gdre")
    elif kind == "gamemaker" and (data := next(iter(raw.glob("game.*")), None)):
        stage("gamemaker data", "gamemaker/", lambda: tools.run(
            "utmt", "dump", data, "-o", out / "gamemaker", "-c", "UMT_DUMP_ALL", "-s", "-t", "--sprites") and None, "utmt")
    elif kind == "react-native" and (raw / "index.android.bundle").is_file():
        def hermes():
            import shutil
            import subprocess
            exe = shutil.which("hbc-decompiler")
            if not exe:
                raise KalagasError("hbc-decompiler is not on PATH")
            r = subprocess.run([exe, raw / "index.android.bundle", out / "bundle.js"], capture_output=True, text=True)
            if r.returncode:
                raise KalagasError(r.stderr[-1500:])
        if info["engine"].get("bundle", "").startswith("Hermes"):
            stage("hermes javascript", "bundle.js", hermes, "hermes-dec")
