"""Just enough DEX parsing to list classes and the exact native methods an app declares."""
from __future__ import annotations

import struct

ACC_STATIC, ACC_NATIVE = 0x0008, 0x0100
C_TYPES = {"V": "void", "Z": "jboolean", "B": "jbyte", "C": "jchar", "S": "jshort",
           "I": "jint", "J": "jlong", "F": "jfloat", "D": "jdouble"}


def _uleb(b, p):
    val = shift = 0
    while True:
        x = b[p]
        p += 1
        val |= (x & 0x7F) << shift
        if not x & 0x80:
            return val, p
        shift += 7


class Dex:
    def __init__(self, b: bytes):
        if b[:4] != b"dex\n":
            raise ValueError("not a DEX file")
        self.b = b
        (self.n_str, self.o_str, self.n_type, self.o_type, self.n_proto, self.o_proto,
         _, _, self.n_meth, self.o_meth, self.n_cls, self.o_cls) = struct.unpack_from("<12I", b, 56)

    def string(self, i):
        _, p = _uleb(self.b, struct.unpack_from("<I", self.b, self.o_str + 4 * i)[0])
        return self.b[p:self.b.index(b"\0", p)].decode("utf-8", "surrogatepass")

    def type(self, i):
        return self.string(struct.unpack_from("<I", self.b, self.o_type + 4 * i)[0])

    def types(self):
        """Every type the code mentions, including Android's own."""
        for i in range(self.n_type):
            yield self.type(i)

    def classes(self):
        for i in range(self.n_cls):
            yield self.type(struct.unpack_from("<I", self.b, self.o_cls + 32 * i)[0])

    def _method(self, i):
        cls, proto, name = struct.unpack_from("<HHI", self.b, self.o_meth + 8 * i)
        _, ret, params = struct.unpack_from("<III", self.b, self.o_proto + 12 * proto)
        args = []
        if params:
            n = struct.unpack_from("<I", self.b, params)[0]
            args = [self.type(t) for t in struct.unpack_from(f"<{n}H", self.b, params + 4)]
        return self.type(cls), self.string(name), args, self.type(ret)

    def native_methods(self):
        for i in range(self.n_cls):
            p = struct.unpack_from("<I", self.b, self.o_cls + 32 * i + 24)[0]
            if not p:
                continue
            counts = []
            for _ in range(4):
                v, p = _uleb(self.b, p)
                counts.append(v)
            for _ in range(2 * (counts[0] + counts[1])):
                _, p = _uleb(self.b, p)
            for group in counts[2:]:
                idx = 0
                for _ in range(group):
                    diff, p = _uleb(self.b, p)
                    flags, p = _uleb(self.b, p)
                    _, p = _uleb(self.b, p)
                    idx += diff
                    if flags & ACC_NATIVE:
                        cls, name, args, ret = self._method(idx)
                        yield {"class": cls[1:-1], "name": name, "args": args, "ret": ret,
                               "static": bool(flags & ACC_STATIC)}


def _mangle(text):
    out = []
    for ch in text:
        if ch.isascii() and ch.isalnum():
            out.append(ch)
        elif ch in "/.":
            out.append("_")
        elif ch == "_":
            out.append("_1")
        elif ch == ";":
            out.append("_2")
        elif ch == "[":
            out.append("_3")
        else:
            raw = ch.encode("utf-16-be")
            out += [f"_0{raw[i]:02x}{raw[i + 1]:02x}" for i in range(0, len(raw), 2)]
    return "".join(out)


def jni_symbols(m: dict) -> tuple[str, str]:
    """The short JNI symbol, and the long one used when the method is overloaded."""
    short = f"Java_{_mangle(m['class'])}_{_mangle(m['name'])}"
    return short, f"{short}__{_mangle(''.join(m['args']))}"


def c_type(d: str) -> str:
    if d in C_TYPES:
        return C_TYPES[d]
    if d.startswith("["):
        return C_TYPES[d[1]] + "Array" if d[1] in C_TYPES else "jobjectArray"
    return {"Ljava/lang/String;": "jstring", "Ljava/lang/Class;": "jclass"}.get(d, "jobject")


def prototype(m: dict, symbol: str) -> str:
    args = ["JNIEnv *env", "jclass cls" if m["static"] else "jobject self"]
    args += [f"{c_type(a)} a{i}" for i, a in enumerate(m["args"])]
    return f"JNIEXPORT {c_type(m['ret'])} JNICALL {symbol}({', '.join(args)})"
