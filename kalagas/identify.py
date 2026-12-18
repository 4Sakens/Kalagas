"""Fingerprint a package: engine, backend, versions, CPU types, protection and size."""
from __future__ import annotations

import fnmatch
import json
import re
import struct
from collections import Counter
from pathlib import Path

from . import elf
from .dex import Dex
from .package import Package, human

DATA = Path(__file__).parent / "data"
UNITY_VERSION = re.compile(rb"(?<![\d.])((?:[3-5]|20\d\d|[67]000)\.\d+\.\d+[abcfpx]\d+)")
IL2CPP_MAGIC = 0xFAB11BAF
HERMES_MAGIC = bytes.fromhex("c61fbc03c103191f")

# Commercial packers and integrity wrappers. Kalagas reports these and stops there.
PROTECTION = {
    "libjiagu*.so": "360 Jiagu packer", "libDexHelper*.so": "SecNeo / Bangcle packer",
    "libSecShell*.so": "SecNeo packer", "libshell*.so": "Tencent Legu packer",
    "libtprt.so": "Tencent protection", "libtersafe*.so": "Tencent anti-tamper",
    "libpairipcore.so": "Google Play automatic integrity protection",
    "libNSaferOnly.so": "NHN AppGuard", "libloader.so+libAppGuard.so": "AppGuard",
    "libdexprotector*.so": "DexProtector", "libcovault-appsec.so": "AppSealing",
}
TEXTURES = {".ktx": "KTX", ".ktx2": "KTX2", ".astc": "ASTC", ".pvr": "PVRTC", ".pkm": "ETC", ".dds": "DDS"}


def engines() -> list[dict]:
    return json.loads((DATA / "engines.json").read_text("utf-8"))["engines"]


def engine(engine_id: str) -> dict:
    return next(e for e in engines() if e["id"] == engine_id)


def _score(names, classes):
    for e in engines():
        hits = [p for p in e["match"]["files"] if fnmatch.filter(names, p)]
        hits += [f"class {c}*" for c in e["match"]["classes"] if any(x.startswith(c) for x in classes)]
        if hits:
            yield e, hits


def _unity(pkg, names):
    info = {}
    for cand in ("assets/bin/Data/globalgamemanagers", "assets/bin/Data/data.unity3d",
                 "assets/bin/Data/mainData", "assets/bin/Data/unity default resources"):
        if cand in names and (m := UNITY_VERSION.search(pkg.read(cand, 4096))):
            info["unity_version"] = m.group(1).decode()
            break
    meta = "assets/bin/Data/Managed/Metadata/global-metadata.dat"
    if meta in names:
        head = pkg.read(meta, 8)
        if len(head) == 8 and struct.unpack("<I", head[:4])[0] == IL2CPP_MAGIC:
            info["il2cpp_metadata_version"] = struct.unpack("<i", head[4:])[0]
        else:
            info["il2cpp_metadata"] = "not in the standard format (encrypted or protected)"
    return info


def identify(path) -> dict:
    with Package(path) as pkg:
        return _identify(pkg)


def _identify(pkg: Package) -> dict:
    names = pkg.names()
    classes, warnings, natives = [], [], 0
    dex_files = sorted(n for n in names if re.fullmatch(r"classes\d*\.dex", n))
    for n in dex_files:
        try:
            dex = Dex(pkg.read(n))
            classes += list(dex.classes())
            natives += sum(1 for _ in dex.native_methods())
        except (ValueError, IndexError, struct.error) as exc:
            warnings.append(f"{n} could not be parsed: {exc}")

    libs = {}
    for n in names:
        if not (n.startswith("lib/") and n.endswith(".so")):
            continue
        abi, lib = n.split("/")[1], n.split("/")[-1]
        entry = {"name": lib, "size": pkg.entries[n][1].file_size}
        try:
            info = elf.parse(pkg.read(n))
            entry.update(bits=info["bits"], page_align=info["page_align"], needed=info["needed"],
                         jni_exports=sum(s.startswith("Java_") for s in info["exports"]))
        except elf.ElfError as exc:
            entry["problem"] = str(exc)
        libs.setdefault(abi, []).append(entry)

    ranked = sorted(_score(names, classes), key=lambda h: (h[0].get("generic", False), -len(h[1])))
    if ranked:
        best, why = ranked[0]
        confidence = "high" if len(why) > 1 or any(w.startswith("lib/") for w in why) else "medium"
    elif libs and (natives or any(x.get("jni_exports") for v in libs.values() for x in v)
                   or sum(x["size"] for v in libs.values() for x in v) > 2_000_000):
        best, why, confidence = engine("native"), ["native libraries and no known engine"], "medium"
    else:
        best, why, confidence = engine("java"), ["no known engine files"], "medium"

    details = _unity(pkg, names) if best["id"].startswith("unity") else {}
    if best["id"] == "react-native":
        head = pkg.read("assets/index.android.bundle", 12)
        hermes = head[:8] == HERMES_MAGIC and len(head) == 12
        details["bundle"] = f"Hermes bytecode v{struct.unpack('<I', head[8:])[0]}" if hermes else "plain JavaScript"

    libnames = {n.split("/")[-1] for n in names if n.endswith(".so")}
    protection = sorted({label for pat, label in PROTECTION.items()
                         if all(fnmatch.filter(libnames, part) for part in pat.split("+"))})
    if "il2cpp_metadata" in details:
        protection.append("IL2CPP metadata is encrypted or altered")

    sizes = Counter()
    textures = Counter()
    for n in names:
        size = pkg.entries[n][1].file_size
        top = n.split("/")[0] if "/" in n else ("dex" if n.endswith(".dex") else "other")
        sizes[top if top in ("assets", "lib", "res", "dex") else "other"] += size
        if (ext := Path(n).suffix.lower()) in TEXTURES:
            textures[TEXTURES[ext]] += 1

    short = [c[1:-1] for c in classes if c.startswith("L")]
    obf = sum(len(c.split("/")[-1]) <= 2 for c in short) / len(short) if len(short) > 50 else 0
    manifest = pkg.manifest()
    misaligned = sorted({x["name"] for abi, v in libs.items() if abi in ("arm64-v8a", "x86_64")
                         for x in v if 0 < x.get("page_align", 0) < 16384})
    if misaligned:
        warnings.append("not built for 16 KB page devices: " + ", ".join(misaligned[:6]))
    if len(pkg.archives) > 1:
        warnings.append("split package: merge it before editing (kalagas decompile does this with APKEditor)")
    if pkg.obb:
        warnings.append("extra game data in OBB files: " + ", ".join(pkg.obb))
    if protection:
        warnings.append("protected app: decompiled output may be incomplete. Kalagas does not remove protection")

    return {
        "file": pkg.path.name, "format": pkg.kind, "size": pkg.path.stat().st_size,
        "app": manifest,
        "engine": {"id": best["id"], "name": best["name"], "confidence": confidence, "evidence": why,
                   "also_seen": [e["name"] for e, _ in ranked[1:4]], **details},
        "native": libs, "native_methods": natives,
        "dex": {"files": len(dex_files), "classes": len(classes), "obfuscated_ratio": round(obf, 2)},
        "textures": dict(textures), "content_bytes": dict(sizes),
        "protection": protection, "warnings": warnings,
    }


def plan(info: dict, app: str, decoded="work/apktool") -> dict:
    e = engine(info["engine"]["id"])

    def fill(s):
        return s.replace("{app}", app).replace("{decoded}", decoded)

    return {"engine": e["name"], "decompile": [fill(s) for s in e["steps"]],
            "translate": fill(e["translate"]),
            "rebuild": [f"kalagas build {decoded} -o rebuilt.apk"],
            "web": {**e["web"], "steps": [fill(s) for s in e["web"]["steps"]]},
            "warnings": info["warnings"]}


def render(info: dict) -> str:
    a, e = info["app"], info["engine"]
    rows = [("App", f"{a.get('package') or '?'} {a.get('version_name') or ''}".strip()),
            ("Format", f"{info['format'].upper()}, {human(info['size'])}"),
            ("Engine", f"{e['name']} ({e['confidence']} confidence)"),
            ("Evidence", ", ".join(e["evidence"][:3]))]
    for key, label in (("unity_version", "Unity"), ("il2cpp_metadata_version", "IL2CPP meta"), ("bundle", "Bundle")):
        if key in e:
            rows.append((label, str(e[key])))
    if a.get("min_sdk"):
        rows.append(("Android", f"min SDK {a['min_sdk']}, target SDK {a.get('target_sdk')}"))
    if info["native"]:
        rows.append(("CPU types", ", ".join(info["native"])))
        first = next(iter(info["native"].values()))
        rows.append(("Libraries", ", ".join(x["name"] for x in sorted(first, key=lambda x: -x["size"])[:6])))
    rows.append(("Java", f"classes: {info['dex']['classes']}, native methods: {info['native_methods']}"))
    if info["dex"]["obfuscated_ratio"] > 0.3:
        rows.append(("Names", f"{info['dex']['obfuscated_ratio']:.0%} of classes look obfuscated"))
    rows.append(("Contents", ", ".join(f"{k} {human(v)}" for k, v in
                                       sorted(info["content_bytes"].items(), key=lambda kv: -kv[1]))))
    if info["protection"]:
        rows.append(("Protection", "; ".join(info["protection"])))
    text = "\n".join(f"{k:<12} {v}" for k, v in rows)
    if info["warnings"]:
        text += "\n\nWatch out:\n" + "\n".join(f"  - {w}" for w in info["warnings"])
    return text


EFFORT = {1: "easy", 2: "moderate", 3: "a real project", 4: "hard", 5: "very hard"}


def render_plan(p: dict) -> str:
    w = p["web"]

    def block(title, items):
        return f"{title}\n" + "\n".join(f"  {i}. {s}" for i, s in enumerate(items, 1))

    parts = [f"Plan for a {p['engine']} app", block("Decompile", p["decompile"]),
             f"Translate\n  {p['translate']}", block("Rebuild", p["rebuild"]),
             f"Web port (optional): {EFFORT[w['effort']]}\n  {w['outcome']}\n" + block("  Steps", w["steps"])]
    if w["needs"]:
        parts.append("Needs\n  " + ", ".join(w["needs"]))
    if w["blockers"]:
        parts.append("Blockers\n" + "\n".join(f"  - {b}" for b in w["blockers"]))
    if p["warnings"]:
        parts.append("Watch out\n" + "\n".join(f"  - {b}" for b in p["warnings"]))
    return "\n\n".join(parts)
