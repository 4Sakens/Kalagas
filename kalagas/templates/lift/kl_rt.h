/* Using a lifted library from ordinary C:
 *     kl_load("image.bin");
 *     kl_cpu.x[0] = 2; kl_cpu.x[1] = 3;          // arguments: x0-x7, and v0-v7 for floats
 *     kl_invoke(kl_export("add"));
 *     int r = (int)kl_cpu.x[0];                  // result: x0 or v0 */
#pragma once
#include "kl.h"
#include <stdio.h>
extern Cpu kl_cpu;
extern const KlFn kl_functions[];
extern const KlImport kl_imports[];
extern const KlExport kl_exports[];
extern const uint32_t kl_init[];
extern const unsigned kl_function_count, kl_import_count, kl_init_count;
int kl_load(const char *path);
uint64_t kl_export(const char *name);
void kl_invoke(uint64_t address);
void kl_set_jni(uint64_t low, unsigned count, void (*fn)(Cpu *, unsigned));
FILE *kl_file(uint64_t p);

/* Reads variable arguments: either straight from a call, or from a guest va_list. */
typedef struct { const Cpu *c; int gp, fp; uint64_t stack, list; } KlArgs;
K KlArgs kl_varargs(const Cpu *c, int gp) { KlArgs a = { c, gp, 0, c->sp, 0 }; return a; }
K KlArgs kl_va_list(const Cpu *c, uint64_t list) { KlArgs a = { c, 0, 0, 0, list }; return a; }
K uint64_t kl_next(KlArgs *a, int fp) {
    if (a->list) { /* struct { void *stack, *gr_top, *vr_top; int gr_offs, vr_offs; } */
        uint64_t at = a->list + (fp ? 28 : 24);
        int32_t off = (int32_t)k_r32(at);
        if (off < 0) {
            k_w32(at, off + (fp ? 16 : 8));
            return k_r64(k_r64(a->list + (fp ? 16 : 8)) + (int64_t)off);
        }
        uint64_t s = k_r64(a->list);
        k_w64(a->list, s + 8);
        return k_r64(s);
    }
    if (fp ? a->fp < 8 : a->gp < 8) return fp ? a->c->v[a->fp++].d[0] : a->c->x[a->gp++];
    uint64_t v = k_r64(a->stack);
    a->stack += 8;
    return v;
}
K double kl_next_double(KlArgs *a) { uint64_t u = kl_next(a, 1); double d; memcpy(&d, &u, 8); return d; }
