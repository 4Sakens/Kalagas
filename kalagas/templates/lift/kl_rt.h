/* Using a lifted library from ordinary C:
 *     kl_load("lifted");
 *     kl_attach(&kl_cpu);
 *     kl_cpu.x[0] = 2; kl_cpu.x[1] = 3;          // arguments: x0-x7, and v0-v7 for floats
 *     kl_invoke(kl_export("add"));
 *     int r = (int)kl_cpu.x[0];                  // result: x0 or v0 */
#pragma once
#include "kl.h"
#include <stdio.h>
extern KL_LOCAL Cpu kl_cpu; /* one for each thread */
int kl_load(const char *folder); /* reads image_0.bin and so on */
uint64_t kl_export(const char *name);
uint64_t kl_find(int module, const char *name); /* module -1: all */
uint64_t kl_bridge_address(const char *name);
int kl_module_of(uint64_t address);
const KlExport *kl_near(int module, uint32_t at);
uint64_t kl_date(void);  /* nanoseconds since 1970 */
uint64_t k_counter(void); /* nanoseconds on a clock that never jumps */
void kl_attach(Cpu *c);
void kl_invoke(uint64_t address);
void kl_set_jni(uint64_t low, unsigned count, void (*fn)(Cpu *, unsigned));
FILE *kl_file(uint64_t p);
uint32_t kl_errno(int host); /* the number the library knows this error by */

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
