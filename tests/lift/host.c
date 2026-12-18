/* Runs the lifted C and compares it with what the emulator wrote. */
#include "state.h"
#include <stdio.h>
#include <stdlib.h>
extern void (*const tests[])(Cpu *);
extern const uint32_t infos[], raw[];
extern const unsigned count;
uint64_t kl_img[1];
int kl_wide;
void kl_trap(Cpu *c, uint32_t at, const char *why) { (void)c; printf("trap %x %s\n", at, why); exit(3); }
void kl_call(Cpu *c, uint64_t a) { (void)c; (void)a; abort(); }
uint64_t k_counter(void) { return 0; }
static int half_nan(uint16_t h) { return (h & 0x7fff) > 0x7c00; }
static int same(const V *a, const V *b) { /* any NaN equals any NaN: payloads are not portable */
    for (int i = 0; i < 2; i++) {
        if (a->d[i] == b->d[i] || (a->g[i] != a->g[i] && b->g[i] != b->g[i])) continue;
        for (int j = i * 2; j < i * 2 + 2; j++) {
            if (a->s[j] == b->s[j] || (a->f[j] != a->f[j] && b->f[j] != b->f[j])) continue;
            for (int k = j * 2; k < j * 2 + 2; k++)
                if (a->h[k] != b->h[k] && !(half_nan(a->h[k]) && half_nan(b->h[k]))) return 0;
        }
    }
    return 1;
}
int main(int argc, char **argv) {
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : 0;
    unsigned bad = 0;
    for (unsigned t = 0; t < count; t++) {
        int failed = 0;
        for (unsigned r = 0; r < ROUNDS; r++) {
            static Cpu c, want;
            start(&c, t, r, infos[t]);
            tests[t](&c);
            finish(&c, infos[t]);
            if (!f || fread(&want, sizeof want, 1, f) != 1) { puts("the emulator output is short"); return 2; }
            if (failed) continue;
            char what[160] = "";
            for (int i = 0; i < 31; i++) if (c.x[i] != want.x[i]) snprintf(what, sizeof what, "x%d %llx, expected %llx", i, (long long)c.x[i], (long long)want.x[i]);
            for (int i = 0; i < 32; i++) if (!same(&c.v[i], &want.v[i])) snprintf(what, sizeof what, "v%d %016llx%016llx, expected %016llx%016llx", i,
                (long long)c.v[i].d[1], (long long)c.v[i].d[0], (long long)want.v[i].d[1], (long long)want.v[i].d[0]);
            if (c.sp != want.sp) snprintf(what, sizeof what, "sp %llx, expected %llx", (long long)c.sp, (long long)want.sp);
            if (c.tls != want.tls) snprintf(what, sizeof what, "memory differs");
            if (memcmp(&c.fn, &want.fn, 4)) snprintf(what, sizeof what, "flags %d%d%d%d, expected %d%d%d%d", c.fn, c.fz, c.fc, c.fv, want.fn, want.fz, want.fc, want.fv);
            if (*what) { printf("%08x round %u: %s\n", raw[t], r, what); failed = 1; bad++; }
        }
    }
    printf("%u instructions, %u wrong\n", count, bad);
    return bad != 0;
}
