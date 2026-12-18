"""Can this native code live in a browser? Sort every symbol a .so imports by how the web handles it."""
from __future__ import annotations

import re

from .. import elf
from ..package import Package

# First match wins. status: ok (Emscripten has it), shim (Kalagas template has it),
# work (you write a replacement), blocked (redesign needed).
RULES = [
    ("JNI", "shim", r"^(JNI_|Java_)", "include/jni.h in the native scaffold"),
    ("Android log, assets, properties", "shim", r"^(__android_log_|AAsset|__system_property_get$)", "src/android_shim.c"),
    ("Native activity and input", "work", r"^(ANative|AInput|AKeyEvent|AMotionEvent|ALooper|AConfiguration|ASensor|AChoreographer)",
     "replace with the main loop and touch callbacks in src/main.c"),
    ("OpenSL ES audio", "work", r"^(sl[A-Z]|SL_IID_)", "rewrite the audio back end on OpenAL or SDL2 audio"),
    ("AAudio / Oboe", "work", r"^(AAudio|_ZN4oboe)", "rewrite the audio back end on OpenAL or SDL2 audio"),
    ("Media codecs and camera", "work", r"^(AMedia|ACamera|AImage)", "use browser video, WebCodecs or getUserMedia"),
    ("Vulkan", "blocked", r"^vk[A-Z]", "browsers have no Vulkan; use the game's GLES renderer or write a WebGPU one"),
    ("GLES 3.1+ (compute and image access)", "blocked",
     r"^gl(DispatchCompute|MemoryBarrier|BindImageTexture|DrawArraysIndirect|DrawElementsIndirect|PatchParameter|ProgramUniform|"
     r"GenProgramPipelines|BindProgramPipeline|UseProgramStages|BindVertexBuffer|VertexAttribFormat)",
     "WebGL 2 stops at GLES 3.0; find a fallback path or port to WebGPU"),
    ("GLES 1 fixed pipeline", "work",
     r"^gl(MatrixMode|LoadIdentity|LoadMatrix|MultMatrix|PushMatrix|PopMatrix|Ortho|Frustum|Translate|Rotate|Scale[fx]|Color4|"
     r"Light|Material|TexEnv|EnableClientState|DisableClientState|VertexPointer|ColorPointer|TexCoordPointer|NormalPointer|"
     r"ShadeModel|AlphaFunc|Fog|ClientActiveTexture|PointParameter)",
     "use gl4es, or Emscripten's partial -sLEGACY_GL_EMULATION"),
    ("GLES 2 and 3", "ok", r"^gl[A-Z]", "WebGL 1 or 2 through Emscripten"),
    ("EGL", "ok", r"^egl[A-Z]", "Emscripten EGL; one context only"),
    ("Processes and debugging", "blocked", r"^(fork|vfork|exec[lv]|ptrace|waitpid|wait4|prctl|inotify_|epoll_|syscall$|process_vm)",
     "browsers have no processes; usually crash reporters or anti-tamper code you can leave out"),
    ("Threads", "work", r"^(pthread_create|_ZNSt6__ndk16thread|_ZNSt6thread|clone$|sem_)",
     "build with -pthread and serve COOP/COEP headers, or run the work on the main loop"),
    ("Sockets", "work", r"^(socket|connect|bind|listen|accept4?|send(to|msg)?|recv(from|msg)?|getaddrinfo|gethostbyname|setsockopt|poll|select)$",
     "browsers offer fetch, WebSocket and WebRTC only"),
    ("Loading code at run time", "work", r"^(dlopen|dlsym|dlclose|dladdr|dl_iterate_phdr|android_dlopen_ext)$", "link everything into one program"),
    ("Signals and stack tricks", "work", r"^(sigaction|signal|sigaltstack|raise|kill|setjmp|longjmp|_?siglongjmp|_?sigsetjmp|makecontext|swapcontext)$",
     "setjmp works; drop crash handlers and rewrite context switching"),
    ("OpenAL", "ok", r"^alc?[A-Z]", "Emscripten OpenAL"),
    ("zlib", "ok", r"^(inflate|deflate|crc32|adler32|compress|uncompress|gz[a-z]+|zlib)", "-sUSE_ZLIB=1"),
    ("C++ runtime", "ok", r"^(_Z|__cxa_|_Unwind_|__gxx_|__dynamic_cast|__aeabi_|__gnu_)", "libc++ in Emscripten; add -fexceptions if the code throws"),
    ("C library", "ok", r".", "musl in Emscripten"),
]
_RULES = [(c, s, re.compile(p), a) for c, s, p, a in RULES]
ORDER = {"blocked": 0, "work": 1, "shim": 2, "ok": 3}


def classify(symbol: str) -> tuple[str, str, str]:
    for cat, status, pattern, advice in _RULES:
        if pattern.search(symbol):
            return cat, status, advice
    raise AssertionError(symbol)


def analyse(app, abi=None) -> dict:
    with Package(app) as pkg:
        abis = sorted({n.split("/")[1] for n in pkg.names() if n.startswith("lib/") and n.endswith(".so")})
        if not abis:
            return {"abi": None, "libraries": [], "summary": {}, "note": "this app has no native code"}
        pick = abi or next((a for a in ("arm64-v8a", "armeabi-v7a", "x86_64", "x86") if a in abis), abis[0])
        parsed, problems = {}, {}
        for n in pkg.names():
            if n.startswith(f"lib/{pick}/") and n.endswith(".so"):
                try:
                    parsed[n.split("/")[-1]] = elf.parse(pkg.read(n))
                except elf.ElfError as exc:
                    problems[n.split("/")[-1]] = str(exc)
    inside = {s for p in parsed.values() for s in p["exports"]}
    libs, total = [], {}
    for name, p in sorted(parsed.items()):
        groups: dict[str, dict] = {}
        for s in p["imports"]:
            if s in inside:
                continue
            cat, status, advice = classify(s)
            g = groups.setdefault(cat, {"category": cat, "status": status, "advice": advice, "symbols": []})
            g["symbols"].append(s)
            total.setdefault(status, set()).add(s)
        libs.append({"name": name, "exports": len(p["exports"]), "needed": p["needed"],
                     "groups": sorted(groups.values(), key=lambda g: (ORDER[g["status"]], g["category"]))})
    return {"abi": pick, "libraries": libs, "unreadable": problems,
            "summary": {k: len(total.get(k, ())) for k in ORDER}}


def render(r: dict) -> str:
    if not r["libraries"] and not r.get("unreadable"):
        return r.get("note", "no libraries")
    s = r["summary"]
    out = [f"Native imports for {r['abi']}: {s['ok']} ready, {s['shim']} covered by Kalagas shims, "
           f"{s['work']} need a replacement, {s['blocked']} blocked"]
    for lib in r["libraries"]:
        out.append(f"\n{lib['name']}")
        for g in lib["groups"]:
            if g["status"] == "ok":
                continue
            more = f" and {len(g['symbols']) - 4} more" if len(g["symbols"]) > 4 else ""
            out += [f"  [{g['status']}] {g['category']}: {', '.join(g['symbols'][:4])}{more}", f"      {g['advice']}"]
        if all(g["status"] == "ok" for g in lib["groups"]):
            out.append("  nothing special needed")
    for name, why in r["unreadable"].items():
        out.append(f"\n{name}\n  unreadable: {why}")
    out.append("\nThis counts library calls only. The game's own machine code still has to be rebuilt from C or C++.")
    return "\n".join(out)
