/* Built twice: as an ARM64 library that gets lifted, and directly. Both must print the same. */
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char name[12]; int score; double ratio; } Item;
static int by_score(const void *a, const void *b) { return ((const Item *)a)->score - ((const Item *)b)->score; }
static int twice(int x) { return x * 2; }
static int square(int x) { return x * x; }
static int negate(int x) { return -x; }
static int (*const table[])(int) = { twice, square, negate };
static char *text;
static void say(const char *fmt, ...) { va_list ap; va_start(ap, fmt); text += vsprintf(text, fmt, ap); va_end(ap); }
static uint32_t crc(const uint8_t *p, size_t n) { uint32_t c = ~0u; while (n--) { c ^= *p++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (0xEDB88320u & -(c & 1)); } return ~c; }
static int opcode(int op, int a, int b) { /* dense, so compilers build a jump table */
    switch (op) { case 0: return a + b; case 1: return a - b; case 2: return a * b; case 3: return b ? a / b : 0; case 4: return a ^ b; case 5: return a << (b & 7);
        case 6: return a >> (b & 7); case 7: return a | b; case 8: return a & b; case 9: return a > b; case 10: return ~a; default: return 99; }
}
typedef struct { float m[16]; } Mat;
static Mat mul(Mat a, Mat b) { Mat r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s = 0; for (int k = 0; k < 4; k++) s += a.m[k * 4 + j] * b.m[i * 4 + k]; r.m[i * 4 + j] = s; } return r; }
static long fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int blur(uint8_t *d, const uint8_t *s, int n) { int t = 0; for (int i = 1; i < n - 1; i++) { d[i] = (uint8_t)((s[i - 1] + 2 * s[i] + s[i + 1] + 2) >> 2); t += d[i]; } return t; }
static double many(int a, double b, long c, float d, int e, double f, char g, int h, int i, int j, int k, double l, double m, double n, double o, double p, double q, double r) {
    return a + b * c + d - e + f * g + h * i - j + k + l - m + n * o - p + q / r; }

void run(char *out) {
    text = out;
    Item items[40];
    unsigned seed = 7;
    for (int i = 0; i < 40; i++) { seed = seed * 1103515245 + 12345; items[i].score = (int)(seed >> 16) % 1000 - 500; items[i].ratio = items[i].score / 7.0; snprintf(items[i].name, sizeof items[i].name, "n%02d-%x", i, seed & 255); }
    qsort(items, 40, sizeof *items, by_score);
    for (int i = 0; i < 40; i += 9) say("%s %d %.4f|", items[i].name, items[i].score, items[i].ratio);
    Item key = { "", items[17].score, 0 }, *hit = bsearch(&key, items, 40, sizeof key, by_score);
    say("\nfound %d\n", hit ? hit->score : -1);
    uint8_t *a = malloc(5000), *b = malloc(5000);
    for (int i = 0; i < 5000; i++) a[i] = (uint8_t)(i * i >> 3);
    memset(b, 0, 5000);
    say("blur %d crc %08x\n", blur(b, a, 5000), crc(b, 5000));
    for (int op = 0; op < 12; op++) say("%d ", opcode(op, 1234, op + 3));
    for (int i = 0; i < 3; i++) say("%d ", table[i](i + 5));
    Mat x, y;
    for (int i = 0; i < 16; i++) { x.m[i] = (float)i * 0.25f - 1; y.m[i] = 3.5f / (float)(i + 1); }
    for (int i = 0; i < 5; i++) x = mul(x, y);
    say("\nmat %.3f %.3f %.3f\n", x.m[0], x.m[7], x.m[15]);
    say("fib %ld many %.5f\n", fib(22), many(1, 2.5, -3, 4.5f, 5, 6.5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18));
    say("%5d|%-6s|%+.2e|%lld|%#x|%c|%%|%*d|%s\n", 42, "ab", 12345.678, -9000000000LL, 255u, 'z', 6, 77, "end");
    double s = 0;
    for (int i = 1; i < 200; i++) s += sin(i) * sqrt(i) / (1 + fabs(cos(i))) + pow(1.01, i) + atan2(i, 3);
    say("math %.6f %d %u %lld\n", s, (int)-3.99, (unsigned)3e9, (long long)1e15);
    char words[] = "the quick brown fox", *save, *w;
    int len = 0;
    for (w = strtok_r(words, " ", &save); w; w = strtok_r(0, " ", &save)) len = len * 10 + (int)strlen(w);
    long n; float f; char name[16];
    int got = sscanf("item 123456789012 2.5", "%15s %ld %f", name, &n, &f);
    char *end;
    say("tokens %d scan %d %s %ld %.2f strtol %ld rest '%s'\n", len, got, name, n, f, strtol("  -77xyz", &end, 10), end);
    uint64_t h = 1469598103934665603u, q = 0;
    for (int i = 0; i < 1000; i++) { h = (h ^ a[i]) * 1099511628211u; q += h / (uint64_t)(i + 1) + h % 1000 + (uint64_t)__builtin_clzll(h | 1) + (uint64_t)__builtin_ctzll(h | 1); }
    say("hash %llx %llx\n", (unsigned long long)h, (unsigned long long)q);
    free(a); free(b);
}
