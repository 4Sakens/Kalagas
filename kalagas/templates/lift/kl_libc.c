/* Imports that need more than passing arguments along: formatted text, callbacks, pointers to pointers, pthreads. */
#include "kl_bridge.h"
#include <errno.h>
#include <sys/time.h>

#define X(n) (c->x[n])
#define P(n) ((void *)(uintptr_t)c->x[n])
#define H(name) void kh_##name(Cpu *c)
#define RET(v) (c->x[0] = (uint64_t)(v))

/* printf, reading guest arguments. Sizes differ between ARM64 and WebAssembly, so each item is passed on by itself. */
static int format(char *out, size_t cap, const char *f, KlArgs *a) {
    size_t n = 0;
    char spec[64], item[512];
#define PUT(s, len) do { size_t len_ = (len); if (out && n < cap) { size_t room_ = cap - n - 1 < len_ ? cap - n - 1 : len_; memcpy(out + n, s, room_); out[n + room_] = 0; } n += len_; } while (0)
    if (cap && out) *out = 0;
    while (*f) {
        size_t run = strcspn(f, "%");
        if (run) { PUT(f, run); f += run; continue; }
        if (f[1] == '%') { PUT("%", 1); f += 2; continue; }
        size_t s = 0;
        int wide = 0;
        spec[s++] = *f++;
        while (*f && strchr("-+ #0'123456789.*", *f) && s < 40) {
            if (*f == '*') s += (size_t)snprintf(spec + s, 14, "%d", (int32_t)kl_next(a, 0));
            else spec[s++] = *f;
            f++;
        }
        int narrow = 0;
        for (; *f && strchr("hlLqjzt", *f); f++) { if (*f == 'h') narrow++; else wide = 1; }
        char k = *f;
        if (!k) break;
        f++;
        if (strchr("diouxXc", k)) {
            uint64_t v = kl_next(a, 0);
            if (k == 'c') { spec[s++] = 'c'; spec[s] = 0; int l = snprintf(item, sizeof item, spec, (int)v); if (l > 0) PUT(item, (size_t)l); continue; }
            int sign = k == 'd' || k == 'i';
            if (!wide) v = narrow > 1 ? (sign ? (uint64_t)(int8_t)v : (uint8_t)v) : narrow ? (sign ? (uint64_t)(int16_t)v : (uint16_t)v) : sign ? (uint64_t)(int32_t)v : (uint32_t)v;
            spec[s++] = 'l'; spec[s++] = 'l'; spec[s++] = k; spec[s] = 0;
            int l = snprintf(item, sizeof item, spec, (long long)v);
            if (l > 0) PUT(item, (size_t)l < sizeof item ? (size_t)l : sizeof item - 1);
        } else if (strchr("eEfFgGaA", k)) {
            spec[s++] = k; spec[s] = 0;
            double v = kl_next_double(a);
            int l = snprintf(item, sizeof item, spec, v);
            if (l >= (int)sizeof item) { char *big = malloc((size_t)l + 1); snprintf(big, (size_t)l + 1, spec, v); PUT(big, (size_t)l); free(big); }
            else if (l > 0) PUT(item, (size_t)l);
        } else if (k == 's') {
            const char *v = (const char *)(uintptr_t)kl_next(a, 0);
            if (!v) v = "(null)";
            spec[s++] = 's'; spec[s] = 0;
            if (s == 2) { PUT(v, strlen(v)); continue; }
            int l = snprintf(0, 0, spec, v);
            if (l < 0) continue;
            char *big = malloc((size_t)l + 1);
            snprintf(big, (size_t)l + 1, spec, v);
            PUT(big, (size_t)l);
            free(big);
        } else if (k == 'p') {
            int l = snprintf(item, sizeof item, "0x%llx", (unsigned long long)kl_next(a, 0));
            PUT(item, (size_t)l);
        } else if (k == 'n') {
            kl_next(a, 0); /* ignored, as Android does */
        }
    }
    return (int)n;
}
static int print_to(FILE *f, const char *fmt, KlArgs a) {
    uint8_t keep[32];
    if (a.list) memcpy(keep, (void *)(uintptr_t)a.list, 32); /* measuring uses up a va_list */
    KlArgs b = a;
    int n = format(0, 0, fmt, &b);
    if (a.list) memcpy((void *)(uintptr_t)a.list, keep, 32);
    char *s = malloc((size_t)n + 1);
    format(s, (size_t)n + 1, fmt, &a);
    fwrite(s, 1, (size_t)n, f);
    free(s);
    return n;
}
#define INTO(buf, cap, fmt, args) { KlArgs a = args; RET((uint32_t)format(buf, cap, fmt, &a)); }
H(printf) { RET((uint32_t)print_to(stdout, P(0), kl_varargs(c, 1))); }
H(fprintf) { RET((uint32_t)print_to(kl_file(X(0)), P(1), kl_varargs(c, 2))); }
H(vprintf) { RET((uint32_t)print_to(stdout, P(0), kl_va_list(c, X(1)))); }
H(vfprintf) { RET((uint32_t)print_to(kl_file(X(0)), P(1), kl_va_list(c, X(2)))); }
H(snprintf) INTO(P(0), X(1), P(2), kl_varargs(c, 3))
H(vsnprintf) INTO(P(0), X(1), P(2), kl_va_list(c, X(3)))
H(sprintf) INTO(P(0), SIZE_MAX / 2, P(1), kl_varargs(c, 2))
H(vsprintf) INTO(P(0), SIZE_MAX / 2, P(1), kl_va_list(c, X(2)))
H(__snprintf_chk) INTO(P(0), X(1), P(4), kl_varargs(c, 5))
H(__vsnprintf_chk) INTO(P(0), X(1), P(4), kl_va_list(c, X(5)))
H(__sprintf_chk) INTO(P(0), X(2), P(3), kl_varargs(c, 4))
H(__vsprintf_chk) INTO(P(0), X(2), P(3), kl_va_list(c, X(4)))
static void allocate(Cpu *c, KlArgs a, const char *fmt) {
    uint8_t keep[32];
    uint64_t dest = X(0);
    if (a.list) memcpy(keep, (void *)(uintptr_t)a.list, 32);
    KlArgs b = a;
    int n = format(0, 0, fmt, &b);
    if (a.list) memcpy((void *)(uintptr_t)a.list, keep, 32);
    char *s = malloc((size_t)n + 1);
    format(s, (size_t)n + 1, fmt, &a);
    k_w64(dest, (uintptr_t)s);
    RET((uint32_t)n);
}
H(asprintf) { allocate(c, kl_varargs(c, 2), P(1)); }
H(vasprintf) { allocate(c, kl_va_list(c, X(2)), P(1)); }

static int scan(const char *text, const char *fmt, KlArgs a) {
    char f[512];
    size_t n = 0;
    void *p[16] = {0};
    int count = 0;
    while (*fmt && n < sizeof f - 4) { /* "long" is 64 bits for the library */
        if (*fmt != '%') { f[n++] = *fmt++; continue; }
        f[n++] = *fmt++;
        if (*fmt == '%') { f[n++] = *fmt++; continue; }
        int skip = *fmt == '*';
        while (*fmt && strchr("*0123456789", *fmt) && n < sizeof f - 8) f[n++] = *fmt++;
        int wide = 0, keep = 0;
        for (; *fmt && strchr("hlLqjzt", *fmt); fmt++) { if (*fmt == 'h') { f[n++] = 'h'; keep = 1; } else wide = 1; }
        (void)keep;
        if (wide) { f[n++] = 'l'; if (!strchr("eEfFgGaA", *fmt)) f[n++] = 'l'; }
        if (*fmt == '[') {
            do f[n++] = *fmt++; while (*fmt && (*fmt != ']' || fmt[-1] == '[' || (fmt[-1] == '^' && fmt[-2] == '[')) && n < sizeof f - 4);
        }
        if (*fmt) f[n++] = *fmt++;
        if (!skip && count < 16) p[count++] = (void *)(uintptr_t)kl_next(&a, 0);
    }
    f[n] = 0;
    return sscanf(text, f, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15]);
}
H(sscanf) { RET((uint32_t)scan(P(0), P(1), kl_varargs(c, 2))); }
H(__isoc99_sscanf) { RET((uint32_t)scan(P(0), P(1), kl_varargs(c, 2))); }
H(vsscanf) { RET((uint32_t)scan(P(0), P(1), kl_va_list(c, X(2)))); }

/* The library's char* slots are 8 bytes wide. */
#define PARSE(name, expr, put) H(name) { char *end; uint64_t slot = X(1); put(expr); if (slot) k_w64(slot, (uintptr_t)end); }
#define PUT_F(value) c->v[0] = k_vd(k_from32(value))
#define PUT_D(value) c->v[0] = k_vd(k_from64(value))
PARSE(strtol, strtoll(P(0), &end, (int)X(2)), RET)
PARSE(strtoll, strtoll(P(0), &end, (int)X(2)), RET)
PARSE(strtoul, strtoull(P(0), &end, (int)X(2)), RET)
PARSE(strtoull, strtoull(P(0), &end, (int)X(2)), RET)
PARSE(strtof, strtof(P(0), &end), PUT_F)
PARSE(strtod, strtod(P(0), &end), PUT_D)
H(strtok_r) {
    char *state = (char *)(uintptr_t)k_r64(X(2));
    uint64_t slot = X(2);
    RET((uintptr_t)strtok_r(P(0), P(1), &state));
    k_w64(slot, (uintptr_t)state);
}
H(strlcpy) {
    size_t n = strlen(P(1)), cap = X(2);
    if (cap) { size_t m = n < cap ? n : cap - 1; memcpy(P(0), P(1), m); ((char *)P(0))[m] = 0; }
    RET(n);
}
H(strlcat) {
    size_t have = strnlen(P(0), X(2)), n = strlen(P(1)), cap = X(2);
    if (have < cap) { size_t room = cap - have - 1, m = n < room ? n : room; memcpy((char *)P(0) + have, P(1), m); ((char *)P(0))[have + m] = 0; }
    RET(have + n);
}
H(posix_memalign) {
    void *p = 0;
    int e = posix_memalign(&p, X(1) < sizeof(void *) ? sizeof(void *) : X(1), X(2));
    if (!e) k_w64(X(0), (uintptr_t)p);
    RET(e);
}
H(sincosf) { float a = c->v[0].f[0]; uint32_t s = (uint32_t)k_from32(sinf(a)), t = (uint32_t)k_from32(cosf(a)); k_w32(X(0), s); k_w32(X(1), t); }
H(sincos) { double a = c->v[0].g[0]; k_w64(X(0), k_from64(sin(a))); k_w64(X(1), k_from64(cos(a))); }

/* Callbacks into lifted code. */
static int compare(Cpu *c, uint64_t fn, uint64_t a, uint64_t b) { X(0) = a; X(1) = b; kl_call(c, fn); return (int32_t)X(0); }
static void sort(Cpu *c, uint64_t base, uint64_t n, uint64_t size, uint64_t fn, char *tmp) {
    if (n < 2) return; /* merge sort: predictable, and no comparison sees a moved pivot */
    uint64_t half = n / 2, i = 0, j = half, k = 0;
    sort(c, base, half, size, fn, tmp);
    sort(c, base + half * size, n - half, size, fn, tmp);
    while (i < half || j < n) {
        int left = j == n || (i < half && compare(c, fn, base + i * size, base + j * size) <= 0);
        memcpy(tmp + k++ * size, (void *)(uintptr_t)(base + (left ? i++ : j++) * size), size);
    }
    memcpy((void *)(uintptr_t)base, tmp, n * size);
}
H(qsort) {
    uint64_t base = X(0), n = X(1), size = X(2), fn = X(3);
    char *tmp = malloc(n * size + 1);
    sort(c, base, n, size, fn, tmp);
    free(tmp);
}
H(bsearch) {
    uint64_t key = X(0), base = X(1), n = X(2), size = X(3), fn = X(4), lo = 0;
    while (lo < n) {
        uint64_t mid = lo + (n - lo) / 2, at = base + mid * size;
        int r = compare(c, fn, key, at);
        if (!r) { RET(at); return; }
        if (r < 0) n = mid; else lo = mid + 1;
    }
    RET(0);
}

/* Time: the library's structs hold two 64-bit numbers. */
H(time) { uint64_t p = X(0), t = (uint64_t)time(0); if (p) k_w64(p, t); RET(t); }
H(clock_gettime) {
    struct timespec t;
    int e = clock_gettime((int32_t)X(0) == 0 ? CLOCK_REALTIME : CLOCK_MONOTONIC, &t);
    k_w64(X(1), (uint64_t)t.tv_sec);
    k_w64(X(1) + 8, (uint64_t)t.tv_nsec);
    RET((uint32_t)e);
}
H(gettimeofday) {
    struct timeval t;
    gettimeofday(&t, 0);
    k_w64(X(0), (uint64_t)t.tv_sec);
    k_w64(X(0) + 8, (uint64_t)t.tv_usec);
    RET(0);
}
H(clock) { RET((uint64_t)clock() * (1000000 / CLOCKS_PER_SEC)); }

/* One thread: locks always succeed, and starting a thread fails so the library can take its other path. */
#define OK(name) H(name) { RET(0); }
OK(pthread_mutex_init) OK(pthread_mutex_lock) OK(pthread_mutex_unlock) OK(pthread_mutex_trylock) OK(pthread_mutex_destroy)
OK(pthread_mutexattr_init) OK(pthread_mutexattr_settype) OK(pthread_mutexattr_destroy)
OK(pthread_cond_init) OK(pthread_cond_signal) OK(pthread_cond_broadcast) OK(pthread_cond_destroy)
OK(pthread_rwlock_rdlock) OK(pthread_rwlock_wrlock) OK(pthread_rwlock_unlock) OK(pthread_rwlock_init) OK(pthread_rwlock_destroy)
OK(pthread_attr_init) OK(pthread_attr_destroy) OK(pthread_attr_setdetachstate) OK(pthread_attr_setstacksize) OK(pthread_setname_np)
OK(__cxa_atexit) OK(atexit) OK(__cxa_finalize) OK(__register_atfork) OK(__cxa_thread_atexit_impl) OK(usleep) OK(sleep) OK(nanosleep) OK(sched_yield)
OK(sigaction) OK(signal) OK(dlopen) OK(dlsym) OK(dlclose) OK(dladdr) OK(dl_iterate_phdr) OK(__cxa_guard_release) OK(__cxa_guard_abort)
H(pthread_cond_wait) { kl_trap(c, 0, "the library waits for another thread, and lifted code has only one"); }
H(pthread_cond_timedwait) { RET(110); }
H(pthread_create) {
    static int seen;
    if (!seen++) fputs("Kalagas: the library tried to start a thread. It was told that this failed.\n", stderr);
    RET(11);
}
OK(pthread_join) OK(pthread_detach)
H(pthread_self) { RET(1); }
H(pthread_equal) { RET(X(0) == X(1)); }
H(gettid) { RET(1); }
H(getpid) { RET(1); }
H(pthread_once) { uint64_t flag = X(0), fn = X(1); if (!k_r32(flag)) { k_w32(flag, 1); kl_call(c, fn); } RET(0); }
static uint64_t keys[256];
static unsigned n_keys = 1;
H(pthread_key_create) { if (n_keys == 256) { RET(11); return; } k_w32(X(0), n_keys++); RET(0); }
OK(pthread_key_delete)
H(pthread_setspecific) { keys[X(0) & 255] = X(1); RET(0); }
H(pthread_getspecific) { RET(keys[X(0) & 255]); }
H(__cxa_guard_acquire) { uint64_t g = X(0); if (k_r8(g)) { RET(0); return; } k_w8(g, 1); RET(1); }

H(__errno) { RET((uintptr_t)&errno); }
H(sysconf) { RET(X(0) == 39 || X(0) == 40 ? 4096 : 1); /* page size, else one CPU */ }
H(getauxval) { RET(0); /* no optional CPU features */ }
H(__system_property_get) { k_w8(X(1), 0); RET(0); }
H(dlerror) { RET((uintptr_t)"not available"); }
H(__stack_chk_fail) { kl_trap(c, 0, "the stack was overwritten"); }
H(abort) { kl_trap(c, 0, "the library called abort"); }
H(__assert2) { fprintf(stderr, "assertion failed: %s:%d: %s\n", (char *)P(0), (int)X(1), (char *)P(3)); kl_trap(c, 0, "assertion"); }
H(__cxa_pure_virtual) { kl_trap(c, 0, "a pure virtual function was called"); }
H(__cxa_throw) { kl_trap(c, 0, "a C++ exception was thrown, which lifted code cannot do yet"); }
H(setjmp) { RET(0); }
H(_setjmp) { RET(0); }
H(longjmp) { kl_trap(c, 0, "longjmp, which lifted code cannot do yet"); }
H(_longjmp) { kl_trap(c, 0, "longjmp, which lifted code cannot do yet"); }
H(slCreateEngine) { RET(12); /* feature unsupported, so games continue without sound */ }
H(AAudio_createStreamBuilder) { RET((uint32_t)-883); }

#ifdef KALAGAS_WEB
#include <android/log.h>
static void android_log(Cpu *c, KlArgs a) {
    uint8_t keep[32];
    if (a.list) memcpy(keep, (void *)(uintptr_t)a.list, 32);
    KlArgs b = a;
    const char *tag = P(1), *fmt = P(2);
    int level = (int)X(0), n = format(0, 0, fmt, &b);
    if (a.list) memcpy((void *)(uintptr_t)a.list, keep, 32);
    char *s = malloc((size_t)n + 1);
    format(s, (size_t)n + 1, fmt, &a);
    RET(__android_log_write(level, tag, s));
    free(s);
}
H(__android_log_print) { android_log(c, kl_varargs(c, 3)); }
H(__android_log_vprint) { android_log(c, kl_va_list(c, X(3))); }
H(__android_log_assert) { fprintf(stderr, "%s: %s\n", (char *)P(1), (char *)P(0)); kl_trap(c, 0, "assertion"); }
H(AAssetManager_fromJava) { RET(1); /* there is one asset manager */ }
H(glShaderSource) {
    GLsizei n = (GLsizei)X(1);
    const char **list = malloc((size_t)n * sizeof *list + 1);
    for (GLsizei i = 0; i < n; i++) list[i] = (const char *)(uintptr_t)k_r64(X(2) + (uint64_t)i * 8);
    glShaderSource((GLuint)X(0), n, list, P(3));
    free(list);
}
H(eglGetProcAddress) { static int seen; if (!seen++) fprintf(stderr, "Kalagas: eglGetProcAddress(%s) returned nothing\n", (char *)P(0)); RET(0); }
#else
H(__android_log_print) { KlArgs a = kl_varargs(c, 3); RET((uint32_t)print_to(stderr, P(2), a)); fputc('\n', stderr); }
#endif
