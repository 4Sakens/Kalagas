/* Loads the lifted libraries' memory images and connects calls between lifted and ordinary code. */
#include "kl_threads.h"
#include <errno.h>
#include <stdlib.h>
#include <time.h>

#define IMPORT_SIZE 512 /* room for imported variables such as __sF */
KL_LOCAL Cpu kl_cpu;
int kl_wide;
typedef struct { uint32_t size, mask; uint64_t imports; KlFn *hash; } Loaded;
static Loaded *loaded;
static uint64_t jni_low, jni_high;
static void (*jni_call)(Cpu *, unsigned);
static uint64_t tls_code, name_code[4096]; /* addresses that stand for functions made here */
static int ready;

static void *need(void *p) {
    if (!p) { fputs("Kalagas: out of memory\n", stderr); abort(); }
    return p;
}
int kl_module_of(uint64_t a) {
    for (unsigned m = 0; loaded && m < kl_module_count; m++) if (a - kl_img[m] < loaded[m].size) return (int)m;
    return -1;
}
const KlExport *kl_near(int m, uint32_t at) {
    const KlExport *best = 0;
    for (const KlExport *e = kl_modules[m].exports; e->name; e++) if (e->at <= at && (!best || e->at >= best->at)) best = e;
    return best;
}
void kl_trap(Cpu *c, uint32_t at, const char *why) {
    /* Generated code passes an offset; the return address says which library it is in. */
    int m = kl_module_of(c->x[30]);
    const KlExport *e = m < 0 ? 0 : kl_near(m, at ? at : (uint32_t)(c->x[30] - kl_img[m]));
    fprintf(stderr, "Kalagas: stopped at %#x (in %s, after %s): %s\n", at, m < 0 ? "?" : kl_modules[m].name, e ? e->name : "?", why);
    abort();
}
void kl_missing(Cpu *c, const char *name, int *seen) {
    if (!*seen) fprintf(stderr, "Kalagas: the library called %s, which has no web version yet. It returned 0.\n", name);
    *seen = 1;
    c->x[0] = 0;
    c->v[0] = k_vd(0);
}
uint64_t k_counter(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

uint64_t kl_date(void) {
    /* Browsers give the date in whole milliseconds. Follow the finer clock, so that the two never disagree. */
    static uint64_t offset;
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    uint64_t now = (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec, fine = k_counter(), add = k_lda64((uintptr_t)&offset);
    int64_t apart = (int64_t)(now - fine - add);
    if (apart > 50000000 || apart < -50000000) { add = now - fine; k_stl64((uintptr_t)&offset, add); }
    return fine + add;
}

/* ---- calls ---- */
static void thread_local_address(Cpu *c) { /* x0: descriptor. Returns the variable's distance from the thread pointer */
    uint64_t arg = k_r64(c->x[0] + 8);
    c->x[0] = kl_tls_block(c, (unsigned)(arg >> 32)) + (uint32_t)arg - c->tls;
}
void kl_call(Cpu *c, uint64_t a) {
    for (unsigned m = 0; m < kl_module_count; m++) {
        uint64_t off = a - kl_img[m];
        if (off < loaded[m].size) {
            for (uint32_t i = (uint32_t)(off >> 2) * 2654435761u;; i++) {
                KlFn *f = &loaded[m].hash[i & loaded[m].mask];
                if (!f->fn) break;
                if (f->at == off) { f->fn(c); return; }
            }
            /* Not a function. The end of a C++ throw or a longjmp jumps into a caller that is still running:
             * every function on the way there returns, and that caller picks it up. */
            const KlModule *k = &kl_modules[m];
            for (unsigned low = 0, high = k->pad_count; low < high;) {
                unsigned mid = (low + high) / 2;
                if (k->pads[mid] == off) { c->go = a; c->stop |= 1; return; }
                if (k->pads[mid] < off) low = mid + 1; else high = mid;
            }
            c->x[30] = a;
            kl_trap(c, (uint32_t)off, "a function pointer leads to code that was not found");
        }
        off = a - loaded[m].imports;
        if (off < (uint64_t)kl_modules[m].import_count * IMPORT_SIZE) { kl_modules[m].imports[off / IMPORT_SIZE].fn(c); return; }
    }
    if (a >= jni_low && a < jni_high) { jni_call(c, (unsigned)(a - jni_low) / 8); return; }
    if (a == (uintptr_t)&tls_code) { thread_local_address(c); return; }
    if (a - (uintptr_t)name_code < sizeof name_code) { kl_names[(a - (uintptr_t)name_code) / 8].fn(c); return; }
    fprintf(stderr, "Kalagas: call to %#llx\n", (unsigned long long)a);
    kl_trap(c, 0, a ? "a function pointer is damaged" : "a null function pointer was called");
}
void kl_settle(Cpu *c) { __atomic_fetch_and(&c->stop, ~1u, __ATOMIC_SEQ_CST); }
int kl_stop(Cpu *c) {
    if (c->stop & 1) return 1;
    kl_signals(c);
    return 0;
}
void kl_set_jni(uint64_t low, unsigned count, void (*fn)(Cpu *, unsigned)) { jni_low = low; jni_high = low + count * 8u; jni_call = fn; }

uint64_t kl_find(int module, const char *name) {
    for (unsigned m = 0; m < kl_module_count; m++)
        if (module < 0 || (unsigned)module == m)
            for (const KlExport *e = kl_modules[m].exports; e->name; e++) if (!strcmp(e->name, name)) return kl_img[m] + e->at;
    return 0;
}
uint64_t kl_export(const char *name) { return kl_find(-1, name); }
uint64_t kl_bridge_address(const char *name) {
    for (unsigned i = 0; kl_names[i].name && i < 4096; i++) if (!strcmp(kl_names[i].name, name)) return (uintptr_t)&name_code[i];
    return 0;
}
FILE *kl_file(uint64_t p) { /* old NDKs use addresses inside __sF for the standard streams */
    for (unsigned m = 0; m < kl_module_count; m++)
        for (unsigned i = 0; i < kl_modules[m].import_count; i++)
            if (!strcmp(kl_modules[m].imports[i].name, "__sF")) {
                uint64_t off = p - (loaded[m].imports + i * IMPORT_SIZE);
                if (off < IMPORT_SIZE) return off < 152 ? stdin : off < 304 ? stdout : stderr;
            }
    return (FILE *)(uintptr_t)p;
}
static void set_import(const char *name, uint64_t value) {
    for (unsigned m = 0; m < kl_module_count; m++)
        for (unsigned i = 0; i < kl_modules[m].import_count; i++)
            if (!strcmp(kl_modules[m].imports[i].name, name)) k_w64(loaded[m].imports + i * IMPORT_SIZE, value);
}

void kl_invoke(uint64_t address) {
    Cpu *c = &kl_cpu;
    kl_attach(c); /* a thread that ordinary code started gets its own stack */
    uint64_t sp = c->sp, lr = c->x[30];
    c->sp = (sp - 256) & ~UINT64_C(15);
    c->x[30] = 0;
    kl_call(c, address);
    if (c->stop && kl_stop(c)) kl_trap(c, 0, c->go == 1 ? "the main thread ended itself" : "a C++ exception or longjmp left the lifted code");
    c->sp = sp;
    c->x[30] = lr;
}

/* ---- loading ---- */
static uint32_t u32(FILE *f) {
    uint8_t b[4] = {0};
    if (fread(b, 1, 4, f) != 4) { fputs("Kalagas: an image file is cut short\n", stderr); abort(); }
    return k_r32((uintptr_t)b);
}
static int load_image(const char *folder, unsigned m, uint32_t **relocs, uint32_t *count) {
    char path[512], magic[8];
    snprintf(path, sizeof path, "%s/image_%u.bin", folder, m);
    FILE *f = fopen(path, "rb");
    if (!f || fread(magic, 1, 8, f) != 8 || memcmp(magic, "KLIMG2\0", 8)) {
        fprintf(stderr, "Kalagas: %s is missing or not an image\n", path);
        if (f) fclose(f);
        return 0;
    }
    Loaded *l = &loaded[m];
    l->size = u32(f);
    uint32_t stored = u32(f);
    *count = u32(f);
    uint32_t *r = *relocs = need(malloc((size_t)*count * 12 + 1));
    char *block = need(calloc(1, (size_t)l->size + 65536u));
    uint64_t at = ((uintptr_t)block + 65535) & ~UINT64_C(65535); /* keep page arithmetic valid */
    l->imports = (uintptr_t)need(calloc(kl_modules[m].import_count + 1, IMPORT_SIZE));
    if (stored > l->size || fread(r, 12, *count, f) != *count || fread((void *)(uintptr_t)at, 1, stored, f) != stored) {
        fprintf(stderr, "Kalagas: %s is damaged\n", path);
        abort();
    }
    fclose(f);
    kl_img[m] = at;
    uint32_t n = kl_modules[m].function_count;
    for (l->mask = 64; l->mask < n * 2; l->mask *= 2) {}
    l->hash = need(calloc(l->mask--, sizeof *l->hash));
    for (uint32_t k = 0; k < n; k++) {
        uint32_t i = (kl_modules[m].functions[k].at >> 2) * 2654435761u;
        while (l->hash[i & l->mask].fn) i++;
        l->hash[i & l->mask] = kl_modules[m].functions[k];
    }
    return 1;
}
static void relocate(unsigned m, const uint32_t *r, uint32_t count) {
    for (; count--; r += 3) {
        uint64_t at = kl_img[m] + r[0], v;
        if (r[1] == UINT32_MAX) v = 0;
        else if (r[1] >> 31) v = kl_img[r[1] & 0xffff] + r[2];
        else if (r[1] >> 30) { v = (uintptr_t)&tls_code; k_w64(at + 8, (uint64_t)m << 32 | r[2]); }
        else if (r[1]) v = loaded[m].imports + (r[1] - 1) * (uint64_t)IMPORT_SIZE + (uint64_t)(int32_t)r[2];
        else v = kl_img[m] + r[2];
        k_w64(at, v);
    }
}
int kl_load(const char *folder) {
    if (ready) return 1;
    loaded = need(calloc(kl_module_count, sizeof *loaded));
    uint32_t **relocs = need(calloc(kl_module_count, sizeof *relocs)), *counts = need(calloc(kl_module_count, sizeof *counts));
    for (unsigned m = 0; m < kl_module_count; m++) if (!load_image(folder, m, &relocs[m], &counts[m])) return 0;
    for (unsigned m = 0; m < kl_module_count; m++) { relocate(m, relocs[m], counts[m]); free(relocs[m]); }
    free(relocs);
    free(counts);
    static void *no_environment;
    set_import("stdin", (uintptr_t)stdin);
    set_import("stdout", (uintptr_t)stdout);
    set_import("stderr", (uintptr_t)stderr);
    set_import("environ", (uintptr_t)&no_environment);
    set_import("__stack_chk_guard", 0x5afe5afe);
    ready = 1;
    for (unsigned m = 0; m < kl_module_count; m++)
        for (unsigned i = 0; i < kl_modules[m].init_count; i++) kl_invoke(kl_img[m] + kl_modules[m].init[i]);
    return 1;
}
