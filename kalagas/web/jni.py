"""Match the native methods declared in Java with the functions the .so files export."""
from __future__ import annotations

from collections import Counter
from pathlib import Path

from .. import elf
from ..dex import Dex, jni_symbols, prototype
from ..package import Package

RETURNS = {"V": "", "Z": "    return JNI_FALSE;\n"}


def analyse(app) -> list[dict]:
    with Package(app) as pkg:
        methods = [m for n in sorted(pkg.names()) if n.startswith("classes") and n.endswith(".dex")
                   for m in Dex(pkg.read(n)).native_methods()]
        exports = {}
        for n in pkg.names():
            if n.startswith("lib/") and n.endswith(".so"):
                try:
                    for s in elf.parse(pkg.read(n))["exports"]:
                        exports.setdefault(s, n.split("/")[-1])
                except elf.ElfError:
                    continue
    names = Counter((m["class"], m["name"]) for m in methods)
    for m in methods:
        short, long = jni_symbols(m)
        # JNI looks for the short name first, so prefer whichever one really exists.
        m["symbol"] = next((s for s in (long, short) if s in exports),
                           long if names[m["class"], m["name"]] > 1 else short)
        m["library"] = exports.get(m["symbol"])
        m["prototype"] = prototype(m, m["symbol"])
    return methods


def render(methods) -> str:
    if not methods:
        return "No native methods are declared in Java."
    found = sum(bool(m["library"]) for m in methods)
    out = [f"{len(methods)} native methods, {found} found in the .so files"]
    if found < len(methods):
        out.append("The rest are registered at run time. Look for RegisterNatives in JNI_OnLoad.")
    cls = None
    for m in methods:
        if m["class"] != cls:
            cls = m["class"]
            out.append(f"\n{cls.replace('/', '.')}")
        out.append(f"  {m['library'] or 'run time':<20} {m['prototype']}")
    return "\n".join(out)


def stubs(methods, dest) -> Path:
    body = ["/* Made by Kalagas: every native method this app declares, with its exact signature.",
            " * Delete a stub when the recovered version of that function is in the build. */",
            "#include <android/log.h>", "#include <jni.h>", "",
            '#define TODO(name) do { static int seen; if (!seen++) __android_log_print(ANDROID_LOG_WARN, "stub", '
            '"not written yet: %s", name); } while (0)', ""]
    for m in methods:
        ret = RETURNS.get(m["ret"], "    return 0;\n")
        body.append(f"{m['prototype']} {{\n    TODO(\"{m['class'].split('/')[-1]}.{m['name']}\");\n{ret}}}\n")
    dest = Path(dest)
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_text("\n".join(body), "utf-8")
    return dest
