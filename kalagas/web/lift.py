"""Turn an app's ARM64 library into C that runs in a browser, using the Rust recompiler in rust/."""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

from .. import KalagasError
from ..dex import c_type, jni_symbols
from ..package import Package
from . import jni

REPO = Path(__file__).resolve().parent.parent.parent
TEMPLATES = Path(__file__).resolve().parent.parent / "templates"
EXE = "kalagas-lift" + (".exe" if os.name == "nt" else "")


def lifter(log=print) -> str:
    """Find the recompiler, building it from this checkout if Rust is available."""
    built = REPO / "rust" / "target" / "release" / EXE
    if env := os.environ.get("KALAGAS_LIFT"):
        return env
    if (REPO / "rust" / "Cargo.toml").is_file() and shutil.which("cargo"):
        newest = max(p.stat().st_mtime for p in (REPO / "rust" / "src").iterdir())
        if not built.is_file() or built.stat().st_mtime < newest:
            log("building the recompiler (first time only)")
            r = subprocess.run(["cargo", "build", "--release", "--quiet"], cwd=REPO / "rust", capture_output=True, text=True)
            if r.returncode:
                raise KalagasError(f"cargo could not build the recompiler:\n{r.stderr[-2000:]}")
    if built.is_file():
        return str(built)
    if found := shutil.which("kalagas-lift"):
        return found
    raise KalagasError("the recompiler is not built yet. Install Rust from https://rustup.rs, then run this again "
                       "from a copy of the Kalagas repository")


def _run(*args, log=print) -> dict:
    r = subprocess.run([lifter(log), *map(str, args)], capture_output=True, text=True)
    if r.returncode:
        raise KalagasError(r.stderr.strip().removeprefix("error: "))
    return json.loads(r.stdout)


def _libraries(pkg: Package) -> list[str]:
    libs = [n for n in pkg.names() if n.startswith("lib/arm64-v8a/") and n.endswith(".so")]
    if not libs:
        raise KalagasError("this app has no arm64-v8a library, and only 64-bit ARM can be lifted")
    return libs


def scan(app, log=print) -> list[dict]:
    """How much of each library can be lifted."""
    out = []
    with Package(app) as pkg, tempfile.TemporaryDirectory() as tmp:
        for n in _libraries(pkg):
            try:
                r = _run("scan", pkg.extract(n, Path(tmp)), log=log)
            except KalagasError as exc:
                out.append({"library": n.split("/")[-1], "problem": str(exc)})
                continue
            done = 1 - r["unsupported"] / max(r["instructions"], 1)
            out.append({"library": n.split("/")[-1], "covered": round(done, 5), **{k: r[k] for k in (
                "functions", "functions_complete", "instructions", "imports_missing", "unsupported_top")}})
    return sorted(out, key=lambda r: -r.get("instructions", 0))


def render_scan(rows) -> str:
    out = []
    for r in rows:
        if "problem" in r:
            out.append(f"{r['library']}\n  {r['problem']}")
            continue
        out.append(f"{r['library']}\n  {r['covered']:.2%} of {r['instructions']:,} instructions, "
                   f"{r['functions_complete']:,} of {r['functions']:,} functions complete")
        if miss := r["imports_missing"]:
            out.append(f"  {len(miss)} imports need a web version: {', '.join(miss[:8])}" + (" ..." if len(miss) > 8 else ""))
    return "\n".join(out)


def _wrapper(i: int, m: dict) -> str:
    """A normal C function with the Java method's signature that calls the lifted code."""
    short, long = jni_symbols(m)
    gp, fp, stack, lines = 2, 0, 0, []
    for n, t in enumerate(m["args"]):
        if t in "FD":
            value = f"k_from{32 if t == 'F' else 64}(a{n})"
            place = f"kl_cpu.v[{fp}]=k_vd({value});" if fp < 8 else None
            fp += 1
        else:
            value = f"(uint64_t)a{n}" if t in "JZ" else f"(uint32_t)a{n}" if t in "BCSI" else f"(uintptr_t)a{n}"
            place = f"kl_cpu.x[{gp}]={value};" if gp < 8 else None
            gp += 1
        if not place:
            place = f"k_w64(((kl_cpu.sp-256)&~UINT64_C(15))+{stack * 8},{value});"
            stack += 1
        lines.append(place)
    sig = f"({''.join(m['args'])}){m['ret']}"
    ret = {"V": "", "F": "return kl_cpu.v[0].f[0];", "D": "return kl_cpu.v[0].g[0];"}.get(
        m["ret"], f"return ({c_type(m['ret'])}){'(uintptr_t)' if m['ret'][0] in 'L[' else ''}kl_cpu.x[0];")
    self = "cls" if m["static"] else "self"
    return (f"{m['prototype']} {{\n    static uint64_t at;\n    kl_cpu.x[1]=(uintptr_t){self};{''.join(lines)}\n"
            f"    kl_jni_invoke(&at,{json.dumps(short)},{json.dumps(long)},{json.dumps(m['class'])},{json.dumps(m['name'])},{json.dumps(sig)});\n"
            f"    {ret}\n}}\n")


HOOKS = (
    ("start", r"^(on_?surface_?created|native_?(on_?)?surface_?created)$", {"()V": ""}),
    ("resize", r"^(native_?)?(on_?)?(surface_?changed|resize|init|set_?(window|screen|size|surface)\w*)$", {"(II)V": ", width, height"}),
    ("frame", r"^(native_?)?(on_?)?(draw_?frame|render|draw|step|tick|update|update_?frame|render_?frame)$",
     {"()V": "", "(F)V": ", (jfloat)seconds", "(D)V": ", seconds", "(J)V": ", (jlong)(seconds * 1000)", "(I)V": ", (jint)(seconds * 1000)"}),
    ("touch", r"^(native_?)?(on_?)?touch(_?event)?$", {"(IIFF)V": ", phase == TOUCH_MOVE ? 2 : (jint)phase / 2, finger, x, y",
                                                       "(IFF)V": ", phase == TOUCH_MOVE ? 2 : (jint)phase / 2, x, y"}),
)


def _hooks(methods) -> tuple[str, list[str]]:
    """Guess which native methods the page should call. Only clear matches are connected."""
    body, notes = {k: [] for k, _, _ in HOOKS}, []
    for hook, pattern, shapes in HOOKS:
        hits = [(m, shapes[s]) for m in methods if re.match(pattern, m["name"], re.I)
                and (s := f"({''.join(m['args'])}){m['ret']}") in shapes]
        if len(hits) == 1:
            m, args = hits[0]
            body[hook].append(f"    {m['symbol']}(env, 0{args});")
            notes.append(f"game_{hook} calls {m['class'].split('/')[-1]}.{m['name']}")
        elif hits:
            body[hook] += [f"    /* {m['symbol']}(env, 0{args}); */" for m, args in hits]
            notes.append(f"game_{hook} has {len(hits)} candidates; pick one in src/hooks.c")
        else:
            notes.append(f"game_{hook}: no clear match, so connect it by hand in src/hooks.c")
    heads = {"start": "void game_start(JNIEnv *env)", "resize": "void game_resize(JNIEnv *env, int width, int height)",
             "frame": "void game_frame(JNIEnv *env, double seconds)",
             "touch": "void game_touch(JNIEnv *env, enum TouchPhase phase, int finger, float x, float y)"}
    text = ["/* Made by Kalagas from method names, so check it. 0 stands for the Java object the method belongs to.",
            " * Every native method, ready to call, is in jni_lifted.c. */", '#include "hooks.h"', ""]
    text += [m["prototype"] + ";" for m in methods]
    for k, head in heads.items():
        text += ["", head + " {", *body[k], "}"]
    return "\n".join(text) + "\n", notes


def choose(files: dict[str, Path], first: list[str]) -> list[str]:
    """The libraries a game needs, dependencies first: the ones its main libraries link to or load by name."""
    from .. import elf
    data = {n: p.read_bytes() for n, p in files.items()}
    order, busy = [], set()

    def visit(name):
        if name in busy or name not in data:
            return
        busy.add(name)
        try:
            linked = elf.parse(data[name])["needed"]
        except Exception:
            linked = []
        for other in [*linked, *(n for n in data if n.encode() + b"\0" in data[name])]:
            visit(other)
        order.append(name)

    for name in first:
        visit(name)
    return order


def lift(app, out, lib=None, force=False, log=print) -> dict:
    from .scaffold import scaffold
    methods = jni.analyse(app)
    with Package(app) as pkg, tempfile.TemporaryDirectory() as tmp:
        libs = _libraries(pkg)
        short = {n.split("/")[-1]: n for n in libs}
        if lib:
            first = [lib] if isinstance(lib, str) else list(lib)
            if missing := [n for n in first if n not in short]:
                raise KalagasError(f"no {missing[0]} here; choose from {', '.join(short)}")
        elif {"libmain.so", "libunity.so"} <= short.keys():
            first = ["libmain.so"]  # Unity: this one loads the others
        else:
            home = [m["library"] for m in methods if m["library"]]
            first = [next((n for n in short if home and n == max(set(home), key=home.count)),
                          max(short, key=lambda n: pkg.entries[short[n]][1].file_size))]
        files = {n: Path(pkg.extract(full, Path(tmp) / "so")) for n, full in short.items()}
        chosen = choose(files, first)
        log(f"lifting {', '.join(chosen)}")
        r = _run("lift", *(files[n] for n in chosen), Path(tmp) / "lifted", log=log)
        done = scaffold(app, out, "native", force)
        out = Path(out)
        shutil.copytree(Path(tmp) / "lifted", out / "lifted")
    threads = "pthread_create" in r["imports"]
    changes = []
    if r["gles3"]:
        changes.append(("CMakeLists.txt", 'uses OpenGL ES 3" OFF', 'uses OpenGL ES 3" ON'))
    if threads:
        changes += [("CMakeLists.txt", "isolate: true in index.html\" OFF", "isolate: true in index.html\" ON"),
                               ("index.html", "isolate: false", "isolate: true")]
    for name, old, new in changes:
        text = (out / name).read_text("utf-8")
        (out / name).write_text(text.replace(old, new, 1), "utf-8")
    (out / "runtime").mkdir()
    for p in (TEMPLATES / "lift").iterdir():
        shutil.copyfile(p, out / "runtime" / p.name)
    (out / "src" / "jni_exports.c").unlink(missing_ok=True)
    load = ('JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved) {\n    (void)vm; (void)reserved;\n'
            f'    static const char *const libraries[] = {{{", ".join(json.dumps(n) for n in first)}, 0}};\n'
            '    kl_jni_start("/lifted", libraries);\n    return JNI_VERSION_1_6;\n}\n')
    (out / "src" / "jni_lifted.c").write_text(
        "/* Made by Kalagas: the app's native methods, running the lifted library. */\n#include <jni.h>\n#include \"kl_jni.h\"\n\n"
        + load + "\n" + "\n".join(_wrapper(i, m) for i, m in enumerate(methods)), "utf-8")
    hooks, notes = _hooks(methods)
    (out / "src" / "hooks.c").write_text(hooks, "utf-8")
    covered = 1 - r["unsupported"] / max(r["instructions"], 1)
    others = [n for n in short if n not in chosen]
    notes = [f"lifted {', '.join(chosen)}: {covered:.2%} of {r['instructions']:,} instructions", *notes]
    if threads:
        notes.append("it uses threads, so the page needs isolation: that is already set up (isolate: true in index.html)")
    if r["imports_missing"]:
        notes.append(f"{len(r['imports_missing'])} imports have no web version yet and return 0: {', '.join(r['imports_missing'][:12])}")
    if others:
        notes.append(f"not lifted: {', '.join(others)}, because nothing above asks for them by name. Add one with --lib")
    with open(out / "PORTING.md", "a", encoding="utf-8") as f:
        f.write("\n## Lifted library\n\n" + "\n".join(f"- {n}" for n in notes) + "\n- This is experimental. "
                "Anything without a web version is named once in the log\n")
    return {"library": first[0], "libraries": chosen, "threads": threads, "folder": str(out), "covered": covered, "missing": r["imports_missing"], "notes": notes,
            "assets": done["route"]}
