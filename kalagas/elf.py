"""Small ELF reader: what a .so needs, what it offers, and how it is aligned."""
from __future__ import annotations

import struct

MACHINES = {3: "x86", 40: "armeabi-v7a", 62: "x86_64", 183: "arm64-v8a", 243: "riscv64"}
PT_LOAD, PT_DYNAMIC = 1, 2
DT_NEEDED, DT_HASH, DT_STRTAB, DT_SYMTAB, DT_STRSZ, DT_SONAME = 1, 4, 5, 6, 10, 14
DT_GNU_HASH = 0x6FFFFEF5


class ElfError(ValueError):
    pass


def _gnu_hash_count(b: bytes, off: int, word: int) -> int:
    """Number of dynamic symbols according to DT_GNU_HASH."""
    nbuckets, symoffset, bloom, _ = struct.unpack_from("<4I", b, off)
    buckets_at = off + 16 + bloom * word
    buckets = struct.unpack_from(f"<{nbuckets}I", b, buckets_at)
    last = max(buckets, default=0)
    if last < symoffset:
        return symoffset
    chain = buckets_at + nbuckets * 4
    while not struct.unpack_from("<I", b, chain + (last - symoffset) * 4)[0] & 1:
        last += 1
    return last + 1


def parse(b: bytes) -> dict:
    if b[:4] != b"\x7fELF":
        raise ElfError("not an ELF file")
    if b[5] != 1:
        raise ElfError("big-endian ELF is not supported")
    is64 = b[4] == 2
    try:
        return _parse(b, is64)
    except (struct.error, IndexError) as exc:
        raise ElfError(f"damaged or packed ELF: {exc}") from exc


def _parse(b: bytes, is64: bool) -> dict:
    machine = struct.unpack_from("<H", b, 18)[0]
    if is64:
        phoff = struct.unpack_from("<Q", b, 32)[0]
        phsize, phnum = struct.unpack_from("<HH", b, 54)
    else:
        phoff = struct.unpack_from("<I", b, 28)[0]
        phsize, phnum = struct.unpack_from("<HH", b, 42)
    loads, dyn = [], None
    for i in range(phnum):
        p = phoff + i * phsize
        if is64:
            kind, _, off, va, _, fsz, _, align = struct.unpack_from("<IIQQQQQQ", b, p)
        else:
            kind, off, va, _, fsz, _, _, align = struct.unpack_from("<8I", b, p)
        if kind == PT_LOAD:
            loads.append((va, off, fsz, align))
        elif kind == PT_DYNAMIC:
            dyn = (off, fsz)
    out = {"abi": MACHINES.get(machine, f"machine-{machine}"), "bits": 64 if is64 else 32,
           "soname": None, "needed": [], "imports": [], "exports": [],
           "page_align": min((a for *_, a in loads), default=0)}
    if not dyn:
        return out

    def fileoff(va):
        for seg, off, size, _ in loads:
            if seg <= va < seg + size:
                return va - seg + off
        raise ElfError(f"address 0x{va:x} is outside every segment")

    tags: dict[int, list[int]] = {}
    fmt, step = ("<qQ", 16) if is64 else ("<iI", 8)
    for p in range(dyn[0], dyn[0] + dyn[1], step):
        tag, val = struct.unpack_from(fmt, b, p)
        if tag == 0:
            break
        tags.setdefault(tag & 0xFFFFFFFF, []).append(val)
    if DT_STRTAB not in tags:
        return out
    st = fileoff(tags[DT_STRTAB][0])
    limit = st + tags.get(DT_STRSZ, [len(b) - st])[0]

    def name(i):
        end = b.find(b"\0", st + i, limit)
        return b[st + i:end if end >= 0 else limit].decode("utf-8", "replace")

    out["needed"] = [name(v) for v in tags.get(DT_NEEDED, [])]
    if DT_SONAME in tags:
        out["soname"] = name(tags[DT_SONAME][0])
    if DT_SYMTAB not in tags:
        return out
    count = 0
    if DT_HASH in tags:
        count = struct.unpack_from("<II", b, fileoff(tags[DT_HASH][0]))[1]
    elif DT_GNU_HASH in tags:
        count = _gnu_hash_count(b, fileoff(tags[DT_GNU_HASH][0]), 8 if is64 else 4)
    sym, size = fileoff(tags[DT_SYMTAB][0]), 24 if is64 else 16
    imports, exports = set(), set()
    for i in range(1, count):
        p = sym + i * size
        if is64:
            nm, info, _, shndx, _, _ = struct.unpack_from("<IBBHQQ", b, p)
        else:
            nm, _, _, info, _, shndx = struct.unpack_from("<IIIBBH", b, p)
        text = name(nm)
        if text and info >> 4 in (1, 2):  # global or weak
            (exports if shndx else imports).add(text)
    out["imports"], out["exports"] = sorted(imports), sorted(exports)
    return out
