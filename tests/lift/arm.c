/* Runs on the emulator, with no C library. Executes each real instruction. */
#include "state.h"
extern void (*const tests[])(void);
extern const uint32_t infos[];
extern const unsigned count;
Cpu state;
int kl_wide;
uint64_t saved[14];
void *memcpy(void *d, const void *s, size_t n) { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int v, size_t n) { char *a = d; while (n--) *a++ = (char)v; return d; }
static long call(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
    return x0;
}
void _start(void) {
    for (unsigned t = 0; t < count; t++)
        for (unsigned r = 0; r < ROUNDS; r++) {
            start(&state, t, r, infos[t]);
            tests[t]();
            finish(&state, infos[t]);
            for (long at = 0; at < (long)sizeof state;) at += call(64, 1, (long)&state + at, sizeof state - at);
        }
    call(94, 0, 0, 0);
    __builtin_unreachable();
}
