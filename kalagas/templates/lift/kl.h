/* Support code for lifted functions: the ARM64 register file and instruction helpers. */
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

typedef union __attribute__((aligned(16))) {
    uint8_t b[16]; int8_t sb[16]; uint16_t h[8]; int16_t sh[8]; uint32_t s[4]; int32_t ss[4];
    uint64_t d[2]; int64_t sd[2]; float f[4]; double g[2];
} V;
typedef struct Cpu {
    uint64_t x[31], sp, tls;
    V v[32];
    uint8_t fn, fz, fc, fv;
    uint64_t ex_at, ex_1, ex_2; /* what the last load-exclusive saw */
    uint64_t go;                /* unwinding to this address; 0 when not */
    volatile uint32_t stop;     /* 1: unwinding, 2: a signal waits */
    uint32_t err;               /* the library's errno */
    struct KlThread *thread;
} Cpu;
typedef struct { uint32_t at; void (*fn)(Cpu *); } KlFn;
typedef struct { const char *name; void (*fn)(Cpu *); } KlImport;
typedef struct { const char *name; uint32_t at; } KlExport;
typedef struct {
    const char *name;
    const KlFn *functions; unsigned function_count;
    const KlImport *imports; unsigned import_count;
    const KlExport *exports;
    const uint32_t *init; unsigned init_count;
    const uint32_t *pads; unsigned pad_count; /* where unwinding may continue */
    uint32_t tls, tls_stored, tls_size;
} KlModule;
extern const KlModule kl_modules[];
extern const unsigned kl_module_count;
extern const KlImport kl_names[]; /* every bridge by name, for dlsym */

extern uint64_t kl_img[];                     /* where each library's memory image lives */
void kl_call(Cpu *c, uint64_t address);       /* call through a function pointer */
void kl_trap(Cpu *c, uint32_t at, const char *why) __attribute__((noreturn, cold));
void kl_missing(Cpu *c, const char *name, int *seen);
#define k_trap kl_trap
int kl_stop(Cpu *c);    /* after a call with c->stop set: 1 if the caller must return too */
void kl_settle(Cpu *c); /* unwinding is over */
void kl_signals(Cpu *c); /* run handlers of signals that arrived */
void kl_svc(Cpu *c);
#define K_RARE(x) __builtin_expect(!!(x), 0)
#if defined __EMSCRIPTEN__ && !defined __EMSCRIPTEN_PTHREADS__
#define KL_THREADS 0
#define KL_LOCAL
#else
#define KL_THREADS 1
#define KL_LOCAL _Thread_local
#endif
#if defined __EMSCRIPTEN_PTHREADS__
int kl_on_main(Cpu *c, void (*fn)(Cpu *)); /* from another thread: runs fn there and returns 1 */
#define KL_MAIN(fn) if (kl_on_main(c, fn)) return;
#else
#define KL_MAIN(fn)
#endif

#define K static inline __attribute__((always_inline, unused))
#define K_DUP(v, f, n, e) { v = k_vd(0); for (int i = 0; i < (n); i++) v.f[i] = e; }
#define K_MAX(a, b) ((a) > (b) ? (a) : (b))
#define K_MIN(a, b) ((a) < (b) ? (a) : (b))
#define K_ADD(a, b) ((a) + (b))

/* ---- memory: guest addresses are host addresses ---- */
#define K_MEM(n) \
    K uint##n##_t k_r##n(uint64_t a) { uint##n##_t v; memcpy(&v, (const void *)(uintptr_t)a, sizeof v); return v; } \
    K void k_w##n(uint64_t a, uint64_t x) { uint##n##_t v = (uint##n##_t)x; memcpy((void *)(uintptr_t)a, &v, sizeof v); }
K_MEM(8) K_MEM(16) K_MEM(32) K_MEM(64)
K V k_rv(uint64_t a) { V v; memcpy(&v, (const void *)(uintptr_t)a, 16); return v; }
K void k_wv(uint64_t a, V v) { memcpy((void *)(uintptr_t)a, &v, 16); }
K V k_vd(uint64_t x) { V v; v.d[0] = x; v.d[1] = 0; return v; }

/* ---- atomics ---- */
K void k_fence(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
#define K_ATOMIC(n) \
    K uint##n##_t *k_at##n(uint64_t a) { return (uint##n##_t *)(uintptr_t)a; } \
    K uint64_t k_lda##n(uint64_t a) { return __atomic_load_n(k_at##n(a), __ATOMIC_SEQ_CST); } \
    K void k_stl##n(uint64_t a, uint64_t v) { __atomic_store_n(k_at##n(a), (uint##n##_t)v, __ATOMIC_SEQ_CST); } \
    K uint64_t k_ldx##n(Cpu *c, uint64_t a) { c->ex_at = a; return c->ex_1 = k_lda##n(a); } \
    K uint64_t k_cas##n(uint64_t a, uint64_t old, uint64_t v) { \
        uint##n##_t e = (uint##n##_t)old; \
        __atomic_compare_exchange_n(k_at##n(a), &e, (uint##n##_t)v, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return e; } \
    K uint32_t k_stx##n(Cpu *c, uint64_t a, uint64_t v) { /* 0 is success */ \
        if (c->ex_at != a) return 1; \
        c->ex_at = 0; \
        return k_cas##n(a, c->ex_1, v) != c->ex_1; } \
    K uint64_t k_swp##n(uint64_t a, uint64_t v) { return __atomic_exchange_n(k_at##n(a), (uint##n##_t)v, __ATOMIC_SEQ_CST); } \
    K uint64_t k_add##n(uint64_t a, uint64_t v) { return __atomic_fetch_add(k_at##n(a), (uint##n##_t)v, __ATOMIC_SEQ_CST); } \
    K uint64_t k_clr##n(uint64_t a, uint64_t v) { return __atomic_fetch_and(k_at##n(a), (uint##n##_t)~v, __ATOMIC_SEQ_CST); } \
    K uint64_t k_eor##n(uint64_t a, uint64_t v) { return __atomic_fetch_xor(k_at##n(a), (uint##n##_t)v, __ATOMIC_SEQ_CST); } \
    K uint64_t k_set##n(uint64_t a, uint64_t v) { return __atomic_fetch_or(k_at##n(a), (uint##n##_t)v, __ATOMIC_SEQ_CST); } \
    K_PICK(n, smax, int, >) K_PICK(n, smin, int, <) K_PICK(n, umax, uint, >) K_PICK(n, umin, uint, <)
#define K_PICK(n, name, T, OP) \
    K uint64_t k_##name##n(uint64_t a, uint64_t v) { \
        for (uint64_t old = k_lda##n(a);;) { \
            uint64_t next = (T##n##_t)old OP (T##n##_t)v ? old : v, seen = k_cas##n(a, old, next); \
            if (seen == old) return old; \
            old = seen; } }
K_ATOMIC(8) K_ATOMIC(16) K_ATOMIC(32) K_ATOMIC(64)
K void k_ldxp32(Cpu *c, uint64_t a, uint64_t *x, uint64_t *y) { uint64_t v = k_ldx64(c, a); *x = (uint32_t)v; *y = v >> 32; }
K uint32_t k_stxp32(Cpu *c, uint64_t a, uint64_t x, uint64_t y) { return k_stx64(c, a, (uint32_t)x | y << 32); }
/* 16 bytes at once need a lock, which only other 16-byte exclusives respect. */
extern int kl_wide;
K void k_lock(void) { while (__atomic_exchange_n(&kl_wide, 1, __ATOMIC_ACQUIRE)) {} }
K void k_unlock(void) { __atomic_store_n(&kl_wide, 0, __ATOMIC_RELEASE); }
K void k_ldxp64(Cpu *c, uint64_t a, uint64_t *x, uint64_t *y) {
    k_lock();
    *x = c->ex_1 = k_r64(a); *y = c->ex_2 = k_r64(a + 8); c->ex_at = a;
    k_unlock();
}
K uint32_t k_stxp64(Cpu *c, uint64_t a, uint64_t x, uint64_t y) {
    if (c->ex_at != a) return 1;
    c->ex_at = 0;
    k_lock();
    int ok = k_r64(a) == c->ex_1 && k_r64(a + 8) == c->ex_2;
    if (ok) { k_w64(a, x); k_w64(a + 8, y); }
    k_unlock();
    return !ok;
}

/* ---- integer ---- */
#define K_INT(n, half) \
    K uint##n##_t k_ror##n(uint##n##_t a, unsigned s) { s &= n - 1; return s ? a >> s | a << (n - s) : a; } \
    K uint##n##_t k_adcs##n(uint##n##_t a, uint##n##_t b, unsigned cin, uint8_t *fn, uint8_t *fz, uint8_t *fc, uint8_t *fv) { \
        uint##n##_t r = a + b + cin; \
        *fn = r >> (n - 1); *fz = !r; *fc = cin ? r <= a : r < a; *fv = ((a ^ r) & (b ^ r)) >> (n - 1); return r; } \
    K uint##n##_t k_adds##n(uint##n##_t a, uint##n##_t b, uint8_t *fn, uint8_t *fz, uint8_t *fc, uint8_t *fv) { \
        uint##n##_t r = a + b; \
        *fn = r >> (n - 1); *fz = !r; *fc = r < a; *fv = ((a ^ r) & (b ^ r)) >> (n - 1); return r; } \
    K uint##n##_t k_subs##n(uint##n##_t a, uint##n##_t b, uint8_t *fn, uint8_t *fz, uint8_t *fc, uint8_t *fv) { \
        uint##n##_t r = a - b; \
        *fn = r >> (n - 1); *fz = a == b; *fc = a >= b; *fv = ((a ^ b) & (a ^ r)) >> (n - 1); return r; } \
    K uint##n##_t k_sdiv##n(int##n##_t a, int##n##_t b) { return !b ? 0 : b == -1 ? 0 - (uint##n##_t)a : (uint##n##_t)(a / b); }
K_INT(32, 16) K_INT(64, 32)
K uint64_t k_udiv(uint64_t a, uint64_t b) { return b ? a / b : 0; }
K void k_nzcv(unsigned v, uint8_t *fn, uint8_t *fz, uint8_t *fc, uint8_t *fv) { *fn = v >> 3; *fz = v >> 2 & 1; *fc = v >> 1 & 1; *fv = v & 1; }
K unsigned k_clz32(uint32_t a) { return a ? __builtin_clz(a) : 32; }
K unsigned k_clz64(uint64_t a) { return a ? __builtin_clzll(a) : 64; }
K unsigned k_cls32(uint32_t a) { return k_clz32(a ^ (uint32_t)((int32_t)a >> 1)) - 1; }
K unsigned k_cls64(uint64_t a) { return k_clz64(a ^ (uint64_t)((int64_t)a >> 1)) - 1; }
K uint64_t k_rev16(uint64_t a) { return (a >> 8 & UINT64_C(0x00ff00ff00ff00ff)) | (a & UINT64_C(0x00ff00ff00ff00ff)) << 8; }
K uint64_t k_rev32(uint64_t a) { a = __builtin_bswap64(a); return a >> 32 | a << 32; }
K uint64_t k_rbit64(uint64_t a) {
    a = (a >> 1 & UINT64_C(0x5555555555555555)) | (a & UINT64_C(0x5555555555555555)) << 1;
    a = (a >> 2 & UINT64_C(0x3333333333333333)) | (a & UINT64_C(0x3333333333333333)) << 2;
    a = (a >> 4 & UINT64_C(0x0f0f0f0f0f0f0f0f)) | (a & UINT64_C(0x0f0f0f0f0f0f0f0f)) << 4;
    return __builtin_bswap64(a);
}
K uint32_t k_rbit32(uint32_t a) { return (uint32_t)(k_rbit64(a) >> 32); }
K uint64_t k_umulh(uint64_t a, uint64_t b) {
    uint64_t al = (uint32_t)a, ah = a >> 32, bl = (uint32_t)b, bh = b >> 32;
    uint64_t t = ah * bl + (al * bl >> 32), u = al * bh + (uint32_t)t;
    return ah * bh + (t >> 32) + (u >> 32);
}
K uint64_t k_smulh(uint64_t a, uint64_t b) { return k_umulh(a, b) - ((int64_t)a < 0 ? b : 0) - ((int64_t)b < 0 ? a : 0); }
K uint32_t k_crc32(uint32_t crc, uint64_t data, int bytes, uint32_t poly) {
    while (bytes--) {
        crc ^= (uint8_t)data;
        data >>= 8;
        for (int i = 0; i < 8; i++) crc = crc >> 1 ^ (poly & (0u - (crc & 1)));
    }
    return crc;
}
uint64_t k_counter(void);

/* ---- vector integer ---- */
K V k_ext(V a, V b, int at, int n) {
    V r = k_vd(0);
    for (int i = 0; i < n; i++) r.b[i] = at + i < n ? a.b[at + i] : b.b[at + i - n];
    return r;
}
K int64_t k_clamp(int64_t v, int64_t lo, int64_t hi) { return v < lo ? lo : v > hi ? hi : v; }
K uint64_t k_uclamp(uint64_t v, uint64_t hi) { return v > hi ? hi : v; }
/* Right shift by 1..64, optionally rounding. */
K uint64_t k_ushr(uint64_t v, int s, int round) { return (s > 63 ? 0 : v >> s) + (round ? v >> (s - 1) & 1 : 0); }
K int64_t k_sshr(int64_t v, int s, int round) { return (int64_t)((uint64_t)(v >> (s > 63 ? 63 : s)) + (round ? (uint64_t)v >> (s - 1) & 1 : 0)); }
K uint64_t k_ushl(uint64_t v, int s, int w, int round) {
    if (s >= 0) return s >= w ? 0 : v << s;
    return -s > w ? 0 : k_ushr(v, -s, round);
}
K uint64_t k_sshl(int64_t v, int s, int w, int round) {
    if (s >= 0) return s >= w ? 0 : (uint64_t)v << s;
    if (round && -s > w) return 0;
    return (uint64_t)k_sshr(v, -s > 64 ? 64 : -s, round);
}
#define K_SAT(n) \
    K uint##n##_t k_uqadd##n(uint##n##_t a, uint##n##_t b) { uint##n##_t r = a + b; return r < a ? (uint##n##_t)-1 : r; } \
    K uint##n##_t k_uqsub##n(uint##n##_t a, uint##n##_t b) { return a > b ? a - b : 0; } \
    K int##n##_t k_sqadd##n(int##n##_t a, int##n##_t b) { int##n##_t r; return __builtin_add_overflow(a, b, &r) ? (a < 0 ? INT##n##_MIN : INT##n##_MAX) : r; } \
    K int##n##_t k_sqsub##n(int##n##_t a, int##n##_t b) { int##n##_t r; return __builtin_sub_overflow(a, b, &r) ? (a < 0 ? INT##n##_MIN : INT##n##_MAX) : r; }
K_SAT(8) K_SAT(16) K_SAT(32) K_SAT(64)
#define K_QSHL(n) \
    K uint##n##_t k_uqshl##n(uint##n##_t v, int s, int round) { \
        if (s <= 0) return (uint##n##_t)k_ushl(v, s, n, round); \
        return !v ? 0 : s >= n || (v >> (n - s)) ? (uint##n##_t)-1 : (uint##n##_t)(v << s); } \
    K uint##n##_t k_sqshl##n(int##n##_t v, int s, int round) { \
        if (s <= 0) return (uint##n##_t)k_sshl(v, s, n, round); \
        int##n##_t r = s >= n ? 0 : (int##n##_t)((uint##n##_t)v << s); \
        return (uint##n##_t)(!v ? 0 : s >= n || r >> s != v ? (v < 0 ? INT##n##_MIN : INT##n##_MAX) : r); } \
    K uint##n##_t k_sqshlu##n(int##n##_t v, int s) { return v < 0 ? 0 : k_uqshl##n((uint##n##_t)v, s, 0); } \
    K int##n##_t k_sqabs##n(int##n##_t v) { return v == INT##n##_MIN ? INT##n##_MAX : v < 0 ? -v : v; } \
    K int##n##_t k_sqneg##n(int##n##_t v) { return v == INT##n##_MIN ? INT##n##_MAX : -v; }
K_QSHL(8) K_QSHL(16) K_QSHL(32) K_QSHL(64)
K int32_t k_sqdmull32(int16_t a, int16_t b) { return a == INT16_MIN && b == INT16_MIN ? INT32_MAX : 2 * (int32_t)a * b; }
K int64_t k_sqdmull64(int32_t a, int32_t b) { return a == INT32_MIN && b == INT32_MIN ? INT64_MAX : 2 * (int64_t)a * b; }
K int16_t k_sqdmulh16(int16_t a, int16_t b, int round) { return (int16_t)k_clamp((2 * (int64_t)a * b + (round ? 1 << 15 : 0)) >> 16, INT16_MIN, INT16_MAX); }
K int32_t k_sqdmulh32(int32_t a, int32_t b, int round) {
    if (a == INT32_MIN && b == INT32_MIN) return INT32_MAX;
    return (int32_t)((2 * (int64_t)a * b + (round ? INT64_C(1) << 31 : 0)) >> 32);
}
K uint16_t k_pmull8(uint8_t a, uint8_t b) { uint16_t r = 0; for (int i = 0; i < 8; i++) if (b >> i & 1) r ^= (uint16_t)(a << i); return r; }
K uint8_t k_pmul8(uint8_t a, uint8_t b) { return (uint8_t)k_pmull8(a, b); }

/* ---- floating point ---- */
K uint64_t k_from32(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
K uint64_t k_from64(double f) { uint64_t u; memcpy(&u, &f, 8); return u; }
K double k_pow2(int n) { double d; uint64_t u = (uint64_t)(1023 + n) << 52; memcpy(&d, &u, 8); return d; }
K float k_rint32(float x) { return __builtin_nearbyintf(x); }
K double k_rint64(double x) { return __builtin_nearbyint(x); }
/* ARM fuses a*b+c into one rounding. WebAssembly has no such instruction and a software one is very slow,
 * so by default: exact for nearly every float (through double), one extra rounding for double.
 * Define KL_EXACT_FMA when results must match the phone bit for bit. */
#if defined(KL_EXACT_FMA) || defined(__FMA__)
K float k_fma32(float a, float b, float c) { return __builtin_fmaf(a, b, c); }
K double k_fma64(double a, double b, double c) { return __builtin_fma(a, b, c); }
#else
K float k_fma32(float a, float b, float c) { return (float)((double)a * b + c); }
K double k_fma64(double a, double b, double c) { return a * b + c; }
#endif
K int k_snan32(float a) { return a != a && !(k_from32(a) >> 22 & 1); }
K int k_snan64(double a) { return a != a && !(k_from64(a) >> 51 & 1); }
#define K_FLOAT(n, T, NANV, ABS, TWO, THREE) \
    K T k_fmax##n(T a, T b) { return a != a ? a : b != b ? b : a == b ? (signbit(a) ? b : a) : a > b ? a : b; } \
    K T k_fmin##n(T a, T b) { return a != a ? a : b != b ? b : a == b ? (signbit(a) ? a : b) : a < b ? a : b; } \
    /* These prefer a number over a quiet NaN, but a signalling NaN still wins. */ \
    K T k_fmaxnm##n(T a, T b) { return a != a ? (k_snan##n(a) ? (T)NAN : k_snan##n(b) ? (T)NAN : b) : b != b ? (k_snan##n(b) ? (T)NAN : a) : k_fmax##n(a, b); } \
    K T k_fminnm##n(T a, T b) { return a != a ? (k_snan##n(a) ? (T)NAN : k_snan##n(b) ? (T)NAN : b) : b != b ? (k_snan##n(b) ? (T)NAN : a) : k_fmin##n(a, b); } \
    K int k_zero_inf##n(T a, T b) { return (a == 0 && ABS(b) == INFINITY) || (b == 0 && ABS(a) == INFINITY); } \
    K T k_fmulx##n(T a, T b) { return k_zero_inf##n(a, b) ? (!signbit(a) != !signbit(b) ? -TWO : TWO) : a * b; } \
    K T k_frecps##n(T a, T b) { return k_zero_inf##n(a, b) ? TWO : k_fma##n(-a, b, TWO); } \
    K T k_frsqrts##n(T a, T b) { return k_zero_inf##n(a, b) ? (T)1.5 : k_fma##n(a / -TWO, b, THREE / TWO); }
K_FLOAT(32, float, NAN, __builtin_fabsf, 2.0f, 3.0f)
K_FLOAT(64, double, NAN, __builtin_fabs, 2.0, 3.0)
/* Double to integer, truncating, with ARM's saturation: NaN is 0. */
K int32_t k_f2s32(double x) { return x != x ? 0 : x >= 2147483648.0 ? INT32_MAX : x <= -2147483649.0 ? INT32_MIN : (int32_t)x; }
K int64_t k_f2s64(double x) { return x != x ? 0 : x >= 9223372036854775808.0 ? INT64_MAX : x < -9223372036854775808.0 ? INT64_MIN : (int64_t)x; }
K uint32_t k_f2u32(double x) { return !(x > -1) ? 0 : x >= 4294967296.0 ? UINT32_MAX : (uint32_t)(int64_t)x; }
K uint64_t k_f2u64(double x) { return !(x > 0) ? 0 : x >= 18446744073709551616.0 ? UINT64_MAX : (uint64_t)x; }
K void k_fcmp(double a, double b, uint8_t *fn, uint8_t *fz, uint8_t *fc, uint8_t *fv) {
    int nan = a != a || b != b;
    *fn = a < b; *fz = a == b; *fc = nan || a >= b; *fv = nan;
}
K float k_from_half(uint16_t h) {
    uint32_t s = (uint32_t)(h & 0x8000) << 16, e = h >> 10 & 31, m = h & 1023, u;
    float f;
    if (e == 31) u = s | 0x7f800000 | m << 13 | (m ? 0x400000 : 0);
    else if (e) u = s | (e + 112) << 23 | m << 13;
    else { f = (float)m / 16777216.0f; memcpy(&u, &f, 4); u |= s; }
    memcpy(&f, &u, 4);
    return f;
}
K uint16_t k_to_half64(double x) {
    uint16_t s = signbit(x) ? 0x8000 : 0;
    double a = __builtin_fabs(x);
    if (a != a) return s | 0x7e00;
    if (a >= 65520.0) return s | 0x7c00;
    if (a < 6.103515625e-05) return s | (uint16_t)k_rint64(a * 16777216.0);
    int e;
    double m = __builtin_frexp(a, &e); /* 0.5 <= m < 1 */
    return s | (uint16_t)(((e + 14) << 10) + (int)k_rint64((m * 2 - 1) * 1024.0));
}
K uint16_t k_to_half(float x) { return k_to_half64(x); }
/* The architecture's 8-bit reciprocal estimates. */
K double k_est(double a, int sqrt_) {
    if (!sqrt_) { int q = (int)(a * 512.0); double r = 1.0 / ((q + 0.5) / 512.0); return (int)(256.0 * r + 0.5) / 256.0; }
    double r;
    if (a < 0.5) { int q = (int)(a * 512.0); r = 1.0 / __builtin_sqrt((q + 0.5) / 512.0); }
    else { int q = (int)(a * 256.0); r = 1.0 / __builtin_sqrt((q + 0.5) / 256.0); }
    return (int)(256.0 * r + 0.5) / 256.0;
}
K double k_frecpe(double x, double tiny, double huge_) {
    if (x != x) return x;
    double a = __builtin_fabs(x);
    if (a == INFINITY) return __builtin_copysign(0.0, x);
    if (a < tiny) return __builtin_copysign(INFINITY, x);
    (void)huge_;
    int e;
    double m = __builtin_frexp(a, &e);
    return __builtin_copysign(__builtin_ldexp(k_est(m, 0), -e), x);
}
K double k_frsqrte(double x) {
    if (x != x) return x;
    if (x == 0) return __builtin_copysign(INFINITY, x);
    if (x < 0) return NAN;
    if (x == INFINITY) return 0;
    int e;
    double m = __builtin_frexp(x, &e);
    if (e & 1) { m /= 2; e++; }
    return __builtin_ldexp(k_est(m, 1), -e / 2);
}
K float k_frecpe32(float x) { return (float)k_frecpe(x, 2.938735877055719e-39, 0); }
K double k_frecpe64(double x) { return k_frecpe(x, 5.562684646268003e-309, 0); }
K float k_frsqrte32(float x) { return (float)k_frsqrte(x); }
K double k_frsqrte64(double x) { return k_frsqrte(x); }
