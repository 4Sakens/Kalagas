/* Loads the lifted library's memory image and connects calls between lifted and ordinary code. */
#include "kl_rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define IMPORT_SIZE 512 /* room for imported variables such as __sF */
uint64_t kl_img;
Cpu kl_cpu;
static uint32_t image_size;
static uint64_t import_base;
static KlFn *hash;
static uint32_t hash_mask;
static uint64_t jni_low, jni_high;
static void (*jni_call)(Cpu *, unsigned);

static void *need(void *p) {
    if (!p) { fputs("Kalagas: out of memory\n", stderr); abort(); }
    return p;
}
static const char *name_at(uint32_t at) {
    const char *best = "?";
    uint32_t near = 0;
    for (const KlExport *e = kl_exports; e->name; e++)
        if (e->at <= at && e->at >= near) { near = e->at; best = e->name; }
    return best;
}
void kl_trap(Cpu *c, uint32_t at, const char *why) {
    fprintf(stderr, "Kalagas: stopped at %#x (after %s): %s\n", at, name_at(at), why);
    (void)c;
    abort();
}
void kl_missing(Cpu *c, unsigned i, int *seen) {
    if (!*seen) fprintf(stderr, "Kalagas: the library called %s, which has no web version yet. It returned 0.\n", kl_imports[i].name);
    *seen = 1;
    c->x[0] = 0;
    c->v[0] = k_vd(0);
}
uint64_t k_counter(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
void kl_call(Cpu *c, uint64_t a) {
    uint64_t off = a - kl_img;
    if (off < image_size) {
        for (uint32_t i = (uint32_t)(off >> 2) * 2654435761u;; i++) {
            KlFn *f = &hash[i & hash_mask];
            if (f->at == off && f->fn) { f->fn(c); return; }
            if (!f->fn) break;
        }
        kl_trap(c, (uint32_t)off, "a function pointer leads to code that was not found");
    }
    off = a - import_base;
    if (off < (uint64_t)kl_import_count * IMPORT_SIZE) { kl_imports[off / IMPORT_SIZE].fn(c); return; }
    if (a >= jni_low && a < jni_high) { jni_call(c, (unsigned)(a - jni_low) / 8); return; }
    fprintf(stderr, "Kalagas: call to %#llx\n", (unsigned long long)a);
    kl_trap(c, 0, a ? "a function pointer is damaged" : "a null function pointer was called");
}
void kl_set_jni(uint64_t low, unsigned count, void (*fn)(Cpu *, unsigned)) { jni_low = low; jni_high = low + count * 8u; jni_call = fn; }

uint64_t kl_export(const char *name) {
    for (const KlExport *e = kl_exports; e->name; e++) if (!strcmp(e->name, name)) return kl_img + e->at;
    return 0;
}
FILE *kl_file(uint64_t p) { /* old NDKs use addresses inside __sF for the standard streams */
    for (unsigned i = 0; i < kl_import_count; i++)
        if (!strcmp(kl_imports[i].name, "__sF")) {
            uint64_t off = p - (import_base + i * IMPORT_SIZE);
            if (off < IMPORT_SIZE) return off < 152 ? stdin : off < 304 ? stdout : stderr;
        }
    return (FILE *)(uintptr_t)p;
}
static void set_import(const char *name, uint64_t value) {
    for (unsigned i = 0; i < kl_import_count; i++)
        if (!strcmp(kl_imports[i].name, name)) k_w64(import_base + i * IMPORT_SIZE, value);
}

void kl_invoke(uint64_t address) {
    Cpu *c = &kl_cpu;
    uint64_t sp = c->sp;
    c->sp = (sp - 256) & ~UINT64_C(15);
    kl_call(c, address);
    c->sp = sp;
}

static uint32_t u32(FILE *f) {
    uint8_t b[4] = {0};
    if (fread(b, 1, 4, f) != 4) { fputs("Kalagas: image.bin is cut short\n", stderr); abort(); }
    return k_r32((uintptr_t)b);
}
int kl_load(const char *path) {
    if (kl_img) return 1;
    FILE *f = fopen(path, "rb");
    char magic[8];
    if (!f || fread(magic, 1, 8, f) != 8 || memcmp(magic, "KLIMG1\0", 8)) {
        fprintf(stderr, "Kalagas: %s is missing or not an image\n", path);
        if (f) fclose(f);
        return 0;
    }
    uint32_t stored, relocs;
    image_size = u32(f);
    stored = u32(f);
    relocs = u32(f);
    uint32_t *r = need(malloc(relocs * 12 + 1));
    char *block = need(calloc(1, image_size + 65536u));
    kl_img = ((uintptr_t)block + 65535) & ~UINT64_C(65535); /* keep page arithmetic valid */
    import_base = (uintptr_t)need(calloc(kl_import_count + 1, IMPORT_SIZE));
    if (stored > image_size || fread(r, 12, relocs, f) != relocs || fread((void *)(uintptr_t)kl_img, 1, stored, f) != stored) {
        fputs("Kalagas: image.bin is damaged\n", stderr);
        abort();
    }
    fclose(f);
    for (uint32_t i = 0; i < relocs; i++) {
        uint64_t v = r[i * 3 + 1] == UINT32_MAX ? 0 : r[i * 3 + 1] ? import_base + (r[i * 3 + 1] - 1) * (uint64_t)IMPORT_SIZE + (int32_t)r[i * 3 + 2] : kl_img + r[i * 3 + 2];
        k_w64(kl_img + r[i * 3], v);
    }
    free(r);
    for (hash_mask = 64; hash_mask < kl_function_count * 2; hash_mask *= 2) {}
    hash = need(calloc(hash_mask--, sizeof *hash));
    for (unsigned n = 0; n < kl_function_count; n++) {
        uint32_t i = (kl_functions[n].at >> 2) * 2654435761u;
        while (hash[i & hash_mask].fn) i++;
        hash[i & hash_mask] = kl_functions[n];
    }
    static void *no_environment;
    set_import("stdin", (uintptr_t)stdin);
    set_import("stdout", (uintptr_t)stdout);
    set_import("stderr", (uintptr_t)stderr);
    set_import("environ", (uintptr_t)&no_environment);
    set_import("__stack_chk_guard", 0x5afe5afe);

    const size_t stack = 1 << 20;
    kl_cpu.sp = ((uintptr_t)need(malloc(stack)) + stack - 64) & ~(uintptr_t)15;
    kl_cpu.tls = (uintptr_t)need(calloc(1, 4096)) + 2048;
    for (unsigned i = 0; i < kl_init_count; i++) kl_invoke(kl_img + kl_init[i]);
    return 1;
}
