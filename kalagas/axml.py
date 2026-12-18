"""Minimal reader for Android binary XML (AndroidManifest.xml inside an APK).

Standard library only, so triage works before any tool is installed.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass, field

# Some builds strip attribute name strings, leaving only resource ids.
ATTR_IDS = {
    0x01010001: "label", 0x01010003: "name", 0x0101000F: "debuggable",
    0x01010010: "exported", 0x0101020C: "minSdkVersion", 0x0101021B: "versionCode",
    0x0101021C: "versionName", 0x01010270: "targetSdkVersion", 0x01010024: "value",
    0x010104EA: "extractNativeLibs", 0x0101001E: "screenOrientation",
    0x01010281: "glEsVersion", 0x0101028E: "required",
}


@dataclass
class Element:
    tag: str
    attrs: dict = field(default_factory=dict)
    children: list = field(default_factory=list)

    def iter(self, tag=None):
        if tag is None or self.tag == tag:
            yield self
        for child in self.children:
            yield from child.iter(tag)


def _strings(buf: bytes, off: int) -> list[str]:
    _, header, _, count, _, flags, start, _ = struct.unpack_from("<HHIIIIII", buf, off)
    utf8 = bool(flags & 0x100)
    out = []
    for i in range(count):
        p = off + start + struct.unpack_from("<I", buf, off + header + 4 * i)[0]
        try:
            if utf8:
                for _ in range(2):  # char count, then byte count; keep the second
                    n = buf[p]
                    p += 1
                    if n & 0x80:
                        n = ((n & 0x7F) << 8) | buf[p]
                        p += 1
                out.append(buf[p:p + n].decode("utf-8", "replace"))
            else:
                n = struct.unpack_from("<H", buf, p)[0]
                p += 2
                if n & 0x8000:
                    n = ((n & 0x7FFF) << 16) | struct.unpack_from("<H", buf, p)[0]
                    p += 2
                out.append(buf[p:p + n * 2].decode("utf-16-le", "replace"))
        except (IndexError, struct.error):
            out.append("")
    return out


def _value(kind: int, data: int, strings: list[str]):
    if kind == 0x03:
        return strings[data] if data < len(strings) else ""
    if kind == 0x12:
        return data != 0
    if kind == 0x10:
        return data - (1 << 32) if data & 0x80000000 else data
    if kind == 0x11:
        return data
    if kind == 0x04:
        return struct.unpack("<f", struct.pack("<I", data))[0]
    if kind == 0x01:
        return f"@0x{data:08x}"
    if kind == 0x02:
        return f"?0x{data:08x}"
    return data


def parse(buf: bytes) -> Element:
    if len(buf) < 8 or struct.unpack_from("<H", buf)[0] != 0x0003:
        raise ValueError("not Android binary XML")
    off = struct.unpack_from("<H", buf, 2)[0]
    strings: list[str] = []
    resmap: list[int] = []
    root = Element("#document")
    stack = [root]
    while off + 8 <= len(buf):
        kind, header, size = struct.unpack_from("<HHI", buf, off)
        if size < 8:
            break
        if kind == 0x0001 and not strings:
            strings = _strings(buf, off)
        elif kind == 0x0180:
            resmap = list(struct.unpack_from(f"<{(size - header) // 4}I", buf, off + header))
        elif kind == 0x0102:
            body = off + header
            _, name, a_start, a_size, a_count = struct.unpack_from("<IIHHH", buf, body)
            el = Element(strings[name] if name < len(strings) else "?")
            for i in range(a_count):
                p = body + a_start + i * (a_size or 20)
                _, a_name, raw, _, _, vkind, data = struct.unpack_from("<IIIHBBI", buf, p)
                key = strings[a_name] if a_name < len(strings) else ""
                if a_name < len(resmap) and (not key or resmap[a_name] in ATTR_IDS):
                    key = ATTR_IDS.get(resmap[a_name], key or f"0x{resmap[a_name]:08x}")
                value = _value(vkind, data, strings)
                if value == "" and raw < len(strings):
                    value = strings[raw]
                el.attrs[key] = value
            stack[-1].children.append(el)
            stack.append(el)
        elif kind == 0x0103 and len(stack) > 1:
            stack.pop()
        off += size
    if not root.children:
        raise ValueError("binary XML has no elements")
    return root.children[0]


def manifest_summary(buf: bytes) -> dict:
    root = parse(buf)
    app = next(root.iter("application"), Element("application"))
    sdk = next(root.iter("uses-sdk"), Element("uses-sdk"))
    package = root.attrs.get("package", "")

    def full(name):
        name = str(name)
        return package + name if name.startswith(".") else name

    launcher = None
    for act in list(app.iter("activity")) + list(app.iter("activity-alias")):
        names = {str(x.attrs.get("name", "")) for x in act.iter()}
        if "android.intent.category.LAUNCHER" in names:
            launcher = full(act.attrs.get("targetActivity") or act.attrs.get("name", ""))
            break
    gles = next((f.attrs["glEsVersion"] for f in root.iter("uses-feature")
                 if "glEsVersion" in f.attrs), None)
    return {
        "package": package,
        "version_name": root.attrs.get("versionName"),
        "version_code": root.attrs.get("versionCode"),
        "min_sdk": sdk.attrs.get("minSdkVersion"),
        "target_sdk": sdk.attrs.get("targetSdkVersion"),
        "split": root.attrs.get("split"),
        "label": app.attrs.get("label"),
        "debuggable": bool(app.attrs.get("debuggable", False)),
        "extract_native_libs": app.attrs.get("extractNativeLibs"),
        "gles": f"{gles >> 16}.{gles & 0xFFFF}" if isinstance(gles, int) else None,
        "launcher": launcher,
        "activities": [full(a.attrs.get("name", "")) for a in app.iter("activity")],
        "permissions": sorted({str(p.attrs.get("name")) for p in root.iter("uses-permission")}),
        "meta": {str(m.attrs.get("name")): m.attrs.get("value") for m in app.iter("meta-data")},
    }
