/* Shared by both sides of the comparison: the same start state on the emulator and in the lifted C. */
#include "kl.h"
#define ROUNDS 12
#define BUF 4096
static uint8_t buf[BUF] __attribute__((aligned(64)));
static uint64_t seed;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static uint64_t pick(void) {
    static const uint64_t nice[] = {0, 1, ~UINT64_C(0), UINT64_C(1) << 63, INT64_MAX, 0x7fffffff, 0x80000000, 0xffffffff, 0x8000800080008000, 0x7f807f807f807f80,
        0x3f8000003f800000, 0x3ff0000000000000, 0xc0490fdbbf000000, 0x7f80000000000000, 0xfff0000000000000, 0x7fc0000080000000, 0x41e0000000000000, 0x4f0000004effffff};
    uint64_t r = rnd();
    switch (r >> 60 & 7) {
        case 0: case 1: return nice[r % (sizeof nice / 8)];
        case 2: return (uint32_t)(0x3e000000 + (rnd() & 0x3ffffff)) | (uint64_t)(0xbe000000 + (rnd() & 0x3ffffff)) << 32; /* ordinary floats */
        case 3: return UINT64_C(0x3fa0000000000000) + (rnd() & UINT64_C(0x00ffffffffffffff));                             /* ordinary doubles */
        case 4: return r & 0xff;
        default: return rnd();
    }
}
/* info: base register, index register (31 = none) and whether the instruction touches memory */
static void start(Cpu *c, unsigned test, unsigned round, uint32_t info) {
    seed = UINT64_C(0x9e3779b97f4a7c15) * (test * ROUNDS + round + 1);
    for (int i = 0; i < 8; i++) rnd();
    for (int i = 0; i < 31; i++) c->x[i] = pick();
    c->sp = info & 1 ? (uintptr_t)buf + 2048 : pick();
    c->tls = 0;
    c->ex_at = c->ex_1 = c->ex_2 = 0;
    for (int i = 0; i < 64; i++) c->v[i / 2].d[i & 1] = pick();
    uint64_t f = rnd();
    c->fn = f & 1; c->fz = f >> 1 & 1; c->fc = f >> 2 & 1; c->fv = f >> 3 & 1;
    for (int i = 0; i < BUF; i += 8) { uint64_t v = rnd(); memcpy(buf + i, &v, 8); }
    if (info & 1) {
        unsigned base = info >> 1 & 31, index = info >> 6 & 31;
        if (index != 31) c->x[index] = rnd() & 63;
        if (base != 31) c->x[base] = (uintptr_t)buf + 2048;
    }
}
/* Make the result comparable: addresses become offsets, and memory becomes a hash in tls. */
static void finish(Cpu *c, uint32_t info) {
    if (info & 1) c->sp -= (uintptr_t)buf;
    if (info & 1 && (info >> 1 & 31) != 31) c->x[info >> 1 & 31] -= (uintptr_t)buf;
    uint64_t h = 0;
    for (int i = 0; i < BUF; i++) h = h * 1099511628211u + buf[i];
    c->tls = h;
}
_Static_assert(__builtin_offsetof(Cpu, v) == 272 && __builtin_offsetof(Cpu, fn) == 784, "check_instructions.py relies on this layout");
