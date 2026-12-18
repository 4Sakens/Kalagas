"""Compare lifted C with an ARM64 emulator, one instruction at a time.

    python tests/lift/check_instructions.py [--per 12] [--seed 1]

Random encodings are grouped by name and shape, so rare instructions get tested as often as common ones.
Needs qemu-aarch64, clang, lld and llvm-objdump.
"""
import argparse
import collections
import random
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
RUNTIME = ROOT / "kalagas" / "templates" / "lift"
LIFTER = ROOT / "rust" / "target" / "release" / "kalagas-lift"
# Need context, or differ between machines on purpose: branches, system registers, pc-relative, atomics by exclusives.
SKIP = re.compile(r"^(b|bl|b\.\w+|bc\.\w+|cbn?z|tbn?z|br|blr|ret|\w*aa\w*|\w*ab\w*z?|adrp?|brk|hlt|svc|hvc|smc|mrs|msr|sys\w*|nop|hint|yield|"
                  r"wf[ei]t?|sevl?|dmb|dsb|isb|ssbb|pssbb|sb|bti|csdb|esb|psb|tsb|prfu?m|st\w*xr\w?|st\w*xp|ld\w*xr\w?|ld\w*xp|cas\w*|udf|dcps\d|eret|drps|clrex)$")


def tool(name):
    return next((p for n in (name, f"{name}-18", f"{name}-19", f"{name}-20") if (p := shutil.which(n))), None)


def disassemble(words, tmp):
    (tmp / "w.bin").write_bytes(b"".join(w.to_bytes(4, "little") for w in words))
    subprocess.run([tool("llvm-objcopy"), "-I", "binary", "-O", "elf64-littleaarch64", "--rename-section", ".data=.text,code",
                    tmp / "w.bin", tmp / "w.o"], check=True)
    out = subprocess.run([tool("llvm-objdump"), "-d", "--no-show-raw-insn", "--mattr=+v8.1a,+crc,+lse,+fp-armv8,+neon", "-M", "no-aliases",
                          tmp / "w.o"], check=True, capture_output=True, text=True).stdout
    return [m[1].strip() for m in re.finditer(r"^\s*[0-9a-f]+:\s*(.*)$", out, re.M)]


def memory_info(w):
    """Base and index register for loads and stores, or None when registers clash in undefined ways."""
    if w >> 27 & 1 == 0 or w >> 25 & 1:
        return 0
    simd, rt, rn, rt2, rm, index = w >> 26 & 1, w & 31, w >> 5 & 31, w >> 10 & 31, w >> 16 & 31, 31
    used = set() if simd else {rt}
    kind = w >> 27 & 7
    if kind == 3:
        return None  # literal
    if kind == 5:
        used |= set() if simd else {rt2}
        if not simd and rt == rt2:
            return None
    elif kind == 7 and not w >> 24 & 1 and w >> 21 & 1:
        if w >> 10 & 3 == 2:
            index = rm
        else:
            used.add(rm)  # atomics
            if rm == rt:
                return None
    elif kind == 1 and simd and w >> 23 & 1:
        index = rm
    if rn in used or rn == index and rn != 31 or index in used and index != 31:
        return None
    return 1 | rn << 1 | index << 6


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--per", type=int, default=12, help="encodings per instruction shape")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--words", type=int, default=1_500_000, help="random encodings to draw")
    ap.add_argument("--keep", help="leave the generated files in this folder")
    ap.add_argument("--show-missing", action="store_true")
    a = ap.parse_args()
    rng = random.Random(a.seed)
    with tempfile.TemporaryDirectory() as t:
        tmp = Path(a.keep or t)
        tmp.mkdir(exist_ok=True)
        words = []
        for _ in range(a.words):
            w = rng.getrandbits(32)
            group = rng.choice((8, 9, 4, 6, 12, 14, 5, 13, 7, 7, 15, 15))
            w = w & ~(15 << 25) | group << 25
            if w >> 27 & 7 == 7 and w >> 25 & 1 == 0 and w >> 24 & 1:
                w &= ~(0xFC0 << 10)  # keep scaled offsets inside the test buffer
            if w >> 24 & 0x3F == 8:
                w |= 0x1F << 10 | (0 if w >> 21 & 1 else 0x1F << 16)  # fields that must be ones
            words.append(w)
        shapes, missing = collections.defaultdict(list), collections.Counter()
        texts = disassemble(words, tmp)
        assert len(texts) == len(words), (len(texts), len(words))
        (tmp / "all.txt").write_text("\n".join(f"{w:08x}" for w in words))
        unknown = {int(x, 16) for x in subprocess.run([LIFTER, "words", tmp / "all.txt", tmp / "all.c"], check=True, capture_output=True, text=True).stdout.split()}
        for w, text in zip(words, texts):
            if text.startswith("<unknown>") or not text:
                continue
            name = text.split()[0]
            shape = name + " " + re.sub(r"#?-?(0x[0-9a-f]+|\d+(\.\d+)?)", "", re.sub(r"v\d+\.", ".", text[len(name):]))
            shape = re.sub(r"\b([xwdsqhb])\b", r"\1", shape)
            if SKIP.match(name):
                continue
            if w in unknown:
                missing[name] += 1
                continue
            info = memory_info(w)
            if info is not None and len(shapes[shape]) < a.per:
                shapes[shape].append((w, info))
        tests = [x for v in shapes.values() for x in v]
        (tmp / "tests.txt").write_text("\n".join(f"{w:08x}" for w, _ in tests))
        subprocess.run([LIFTER, "words", tmp / "tests.txt", tmp / "lifted.c"], check=True)
        meta = f"#include <stdint.h>\nconst unsigned count={len(tests)};const uint32_t infos[]={{{','.join(str(i) for _, i in tests)}}};"
        (tmp / "meta.c").write_text(meta + f"const uint32_t raw[]={{{','.join(hex(w) for w, _ in tests)}}};")
        x = "\n".join(f"  {{0}} x{i}, x{i + 1}, [x30, #{i * 8}]" for i in range(0, 30, 2))
        v = "\n".join(f"  {{0}} q{i}, q{i + 1}, [x30, #{272 + i * 16}]" for i in range(0, 32, 2))
        asm = f""".text
.macro T n, word
t\\n:
  adrp x9, saved
  add x9, x9, :lo12:saved
  stp x19, x20, [x9]
  stp x21, x22, [x9, #16]
  stp x23, x24, [x9, #32]
  stp x25, x26, [x9, #48]
  stp x27, x28, [x9, #64]
  stp x29, x30, [x9, #80]
  mov x10, sp
  str x10, [x9, #96]
  adrp x30, state
  add x30, x30, :lo12:state
{v.format('ldp')}
  ldrb w0, [x30, #784]
  ldrb w1, [x30, #785]
  ldrb w2, [x30, #786]
  ldrb w3, [x30, #787]
  orr w0, w1, w0, lsl #1
  orr w0, w2, w0, lsl #1
  orr w0, w3, w0, lsl #1
  lsl x0, x0, #28
  msr nzcv, x0
  ldr x0, [x30, #248]
  mov sp, x0
{x.format('ldp')}
  ldr x30, [x30, #240]
  .inst \\word
  msr tpidr_el0, x30
  adrp x30, state
  add x30, x30, :lo12:state
{x.format('stp')}
{v.format('stp')}
  mov x0, sp
  str x0, [x30, #248]
  mrs x0, tpidr_el0
  str x0, [x30, #240]
  mrs x0, nzcv
  ubfx x1, x0, #31, #1
  strb w1, [x30, #784]
  ubfx x1, x0, #30, #1
  strb w1, [x30, #785]
  ubfx x1, x0, #29, #1
  strb w1, [x30, #786]
  ubfx x1, x0, #28, #1
  strb w1, [x30, #787]
  adrp x9, saved
  add x9, x9, :lo12:saved
  ldr x10, [x9, #96]
  mov sp, x10
  ldp x19, x20, [x9]
  ldp x21, x22, [x9, #16]
  ldp x23, x24, [x9, #32]
  ldp x25, x26, [x9, #48]
  ldp x27, x28, [x9, #64]
  ldp x29, x30, [x9, #80]
  ret
.endm
"""
        asm += "\n".join(f"T {i}, {w:#x}" for i, (w, _) in enumerate(tests))
        asm += "\n.section .rodata\n.balign 8\n.global tests\ntests:\n" + "\n".join(f".quad t{i}" for i in range(len(tests)))
        (tmp / "arm.s").write_text(asm + "\n")
        inc = [f"-I{RUNTIME}", f"-I{HERE}"]
        subprocess.run(["clang", "--target=aarch64-linux-gnu", "-O1", "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-nostdlib", "-nostdinc",
                        f"-I{HERE / 'bare'}", "-isystem", subprocess.run(["clang", "-print-resource-dir"], capture_output=True, text=True).stdout.strip() + "/include",
                        "-static", "-fuse-ld=lld", *inc, HERE / "arm.c", tmp / "meta.c", tmp / "arm.s", "-o", tmp / "arm"], check=True)
        names = {f"{w:08x}": t for w, t in zip(words, texts)}
        with open(tmp / "want.bin", "wb") as f:
            ran = subprocess.run([shutil.which("qemu-aarch64") or "qemu-aarch64-static", "-cpu", "max", tmp / "arm"], stdout=f, timeout=200)
        if ran.returncode:
            word = f"{tests[(tmp / 'want.bin').stat().st_size // 800 // 12][0]:08x}"
            sys.exit(f"the emulator stopped with {ran.returncode} at {word} {names[word]}")
        subprocess.run(["clang", "-O1", "-mfma", "-DKL_EXACT_FMA", "-ffp-contract=off", "-w", *inc, HERE / "host.c", tmp / "meta.c", tmp / "lifted.c", "-lm", "-o", tmp / "host"], check=True)
        r = subprocess.run([tmp / "host", tmp / "want.bin"], capture_output=True, text=True)
        groups = collections.defaultdict(list)
        for line in r.stdout.splitlines():
            if line[:8] in names:
                groups[names[line[:8]].split()[0]].append(f"{names[line[:8]]:<44} {line}")
        for g in groups.values():
            print("\n".join(g[:3]) + (f"\n  ... {len(g) - 3} more like it" if len(g) > 3 else ""))
        print(r.stdout.splitlines()[-1] if r.stdout else r.stderr, f"({len(shapes)} shapes, {len({s.split()[0] for s in shapes})} mnemonics)")
        if a.show_missing:
            print("not supported:", ", ".join(f"{n}" for n, _ in missing.most_common()))
        return r.returncode


if __name__ == "__main__":
    sys.exit(main())
