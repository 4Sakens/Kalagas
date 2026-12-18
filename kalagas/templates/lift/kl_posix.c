/* Files, memory maps, time and text functions whose structs or variable arguments differ on ARM64 Android. */
#include "kl_bridge.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>

/* Some C libraries define these as macros. */
#undef open64
#undef openat64
#undef creat64
#undef lseek64
#undef pread64
#undef pwrite64
#undef ftruncate64
#undef stat64
#undef lstat64
#undef fstat64
#undef fstatat64
#undef statfs64
#undef fstatfs64
#undef statvfs64
#undef readdir64
#undef mmap64
#undef getrlimit64
#undef setrlimit64

#define X(n) (c->x[n])
#define P(n) ((void *)(uintptr_t)c->x[n])
#define H(name) void kh_##name(Cpu *c)
#define RET(v) (c->x[0] = (uint64_t)(v))
#define INT(v) RET((int64_t)(v)) /* sign extended, so both int and long callers see it */
#define OK(name) H(name) { RET(0); }

/* ---- files ---- */
static int open_flags(int f) { /* Android's numbers on ARM64 */
    int r = f & 3;
    if (f & 0x40) r |= O_CREAT;
    if (f & 0x80) r |= O_EXCL;
    if (f & 0x200) r |= O_TRUNC;
    if (f & 0x400) r |= O_APPEND;
    if (f & 0x4000) r |= O_DIRECTORY;
    return r;
}
H(open) { INT(open(P(0), open_flags((int)X(1)), (mode_t)X(2))); }
H(__open_2) { INT(open(P(0), open_flags((int)X(1)))); }
H(open64) { kh_open(c); }
H(openat64) { INT(open(P(1), open_flags((int)X(2)), (mode_t)X(3))); }
H(unlinkat) { INT((int)X(2) & 0x200 ? rmdir(P(1)) : unlink(P(1))); }
H(mkdirat) { INT(mkdir(P(1), (mode_t)X(2))); }
H(renameat) { INT(rename(P(1), P(3))); }
H(dup2) { INT(dup2((int)X(0), (int)X(1))); }
H(openat) { INT(open(P(1), open_flags((int)X(2)), (mode_t)X(3))); }
H(creat) { INT(open(P(0), O_WRONLY | O_CREAT | O_TRUNC, (mode_t)X(1))); }
H(close) { INT(close((int)X(0))); }
H(read) { INT(read((int)X(0), P(1), X(2))); }
H(__read_chk) { INT(read((int)X(0), P(1), X(2))); }
H(write) { INT(write((int)X(0), P(1), X(2))); }
static void vector(Cpu *c, int out) { /* readv and writev: 16-byte entries */
    int64_t sum = 0;
    for (uint64_t i = 0; i < X(2); i++) {
        void *p = (void *)(uintptr_t)k_r64(X(1) + i * 16);
        size_t n = (size_t)k_r64(X(1) + i * 16 + 8);
        ssize_t r = out ? write((int)X(0), p, n) : read((int)X(0), p, n);
        if (r < 0) { if (!sum) sum = -1; break; }
        sum += r;
        if ((size_t)r < n) break;
    }
    RET(sum);
}
H(readv) { vector(c, 0); }
H(writev) { vector(c, 1); }
H(pread) { INT(pread((int)X(0), P(1), X(2), (off_t)X(3))); }
H(pread64) { INT(pread((int)X(0), P(1), X(2), (off_t)X(3))); }
H(pwrite) { INT(pwrite((int)X(0), P(1), X(2), (off_t)X(3))); }
H(pwrite64) { INT(pwrite((int)X(0), P(1), X(2), (off_t)X(3))); }
H(lseek) { INT(lseek((int)X(0), (off_t)X(1), (int)X(2))); }
H(lseek64) { INT(lseek((int)X(0), (off_t)X(1), (int)X(2))); }
H(ftruncate) { INT(ftruncate((int)X(0), (off_t)X(1))); }
H(ftruncate64) { INT(ftruncate((int)X(0), (off_t)X(1))); }
H(fsync) { INT(fsync((int)X(0))); }
H(fdatasync) { INT(fsync((int)X(0))); }
H(dup) { INT(dup((int)X(0))); }
H(fcntl) { RET(0); }
H(flock) { RET(0); }
H(isatty) { RET(0); }
H(ioctl) { c->err = 25; INT(-1); }
H(rmdir) { INT(rmdir(P(0))); }
OK(chmod) OK(fchmod) OK(utime) OK(utimes) OK(umask)
H(getcwd) { RET((uintptr_t)getcwd(P(0), X(1))); }
H(chdir) { INT(chdir(P(0))); }
H(realpath) {
    const char *from = P(0);
    char *to = X(1) ? P(1) : malloc(4096);
    struct stat s;
    if (stat(from, &s)) { RET(0); return; }
    snprintf(to, 4096, "%s", from); /* there are no links to follow */
    RET((uintptr_t)to);
}
H(readlink) { c->err = 22; INT(-1); }
static void give_stat(Cpu *c, int failed, const struct stat *s, uint64_t at) {
    if (!failed) {
        memset((void *)(uintptr_t)at, 0, 128);
        k_w64(at, (uint64_t)s->st_dev);
        k_w64(at + 8, (uint64_t)s->st_ino);
        k_w32(at + 16, s->st_mode);
        k_w32(at + 20, (uint32_t)s->st_nlink);
        k_w64(at + 48, (uint64_t)s->st_size);
        k_w32(at + 56, 4096);
        k_w64(at + 64, ((uint64_t)s->st_size + 511) / 512);
        for (int i = 0; i < 3; i++) k_w64(at + 72 + i * 16u, (uint64_t)s->st_mtime);
    }
    INT(failed);
}
#define STAT(name, call, n) H(name) { struct stat s; int r = call; give_stat(c, r, &s, X(n)); }
STAT(stat, stat(P(0), &s), 1) STAT(stat64, stat(P(0), &s), 1)
STAT(lstat, lstat(P(0), &s), 1) STAT(lstat64, lstat(P(0), &s), 1)
STAT(fstat, fstat((int)X(0), &s), 1) STAT(fstat64, fstat((int)X(0), &s), 1)
STAT(fstatat, stat(P(1), &s), 2) STAT(fstatat64, stat(P(1), &s), 2)
static void give_space(Cpu *c) { /* statfs: say there is 1 GB free */
    memset(P(1), 0, 120);
    k_w64(X(1) + 8, 4096);
    for (int i = 2; i < 5; i++) k_w64(X(1) + i * 8u, 262144);
    RET(0);
}
H(statfs) { give_space(c); }
H(statfs64) { give_space(c); }
H(fstatfs) { give_space(c); }
H(statvfs) { /* block size twice, then the counts */
    memset(P(1), 0, 112);
    k_w64(X(1), 4096);
    for (int i = 1; i < 5; i++) k_w64(X(1) + i * 8u, i == 1 ? 4096 : 262144);
    RET(0);
}

typedef struct { DIR *dir; uint8_t entry[280]; } Dir;
H(opendir) {
    DIR *d = opendir(P(0));
    if (!d) { RET(0); return; }
    Dir *g = calloc(1, sizeof *g);
    g->dir = d;
    RET((uintptr_t)g);
}
H(readdir) {
    Dir *g = P(0);
    struct dirent *e = readdir(g->dir);
    if (!e) { RET(0); return; }
    uint64_t at = (uintptr_t)g->entry;
    k_w64(at, (uint64_t)e->d_ino);
    k_w16(at + 16, 280);
    k_w8(at + 18, e->d_type);
    snprintf((char *)g->entry + 19, 256, "%s", e->d_name);
    RET(at);
}
H(readdir64) { kh_readdir(c); }
H(closedir) { Dir *g = P(0); closedir(g->dir); free(g); RET(0); }
H(rewinddir) { rewinddir(((Dir *)P(0))->dir); }

/* ---- memory maps ---- */
typedef struct Map { uint64_t at, size; struct Map *next; } Map;
static Map *maps;
static pthread_mutex_t map_lock = PTHREAD_MUTEX_INITIALIZER;
static void map(Cpu *c) {
    uint64_t want = X(0), size = (X(1) + 4095) & ~UINT64_C(4095), from = X(5);
    int flags = (int)X(3), fd = (int)X(4);
    void *p = P(0);
    if (!(flags & 0x10)) { /* not MAP_FIXED */
        p = 0;
        if (!size || size > SIZE_MAX / 2 || posix_memalign(&p, 65536, (size_t)size)) { c->err = 12; RET(-1); return; }
        Map *m = malloc(sizeof *m);
        pthread_mutex_lock(&map_lock);
        *m = (Map){(uintptr_t)p, size, maps};
        maps = m;
        pthread_mutex_unlock(&map_lock);
    }
    (void)want;
    memset(p, 0, (size_t)size);
    if (!(flags & 0x20)) /* a copy of the file; changes are not written back */
        for (uint64_t n = 0; n < size;) {
            ssize_t got = pread(fd, (char *)p + n, (size_t)(size - n), (off_t)(from + n));
            if (got <= 0) break;
            n += (uint64_t)got;
        }
    RET((uintptr_t)p);
}
H(mmap) { map(c); }
H(mmap64) { map(c); }
H(munmap) { /* only a whole map gives its memory back */
    uint64_t at = X(0), size = (X(1) + 4095) & ~UINT64_C(4095);
    pthread_mutex_lock(&map_lock);
    for (Map **p = &maps; *p; p = &(*p)->next)
        if ((*p)->at == at && (*p)->size == size) { Map *m = *p; *p = m->next; free((void *)(uintptr_t)at); free(m); break; }
    pthread_mutex_unlock(&map_lock);
    RET(0);
}
H(madvise) { if ((int)X(2) == 4) memset(P(0), 0, X(1)); /* MADV_DONTNEED reads as zero afterwards */ RET(0); }
OK(mprotect) OK(msync) OK(mlock) OK(munlock)
H(mincore) { memset(P(2), 1, (X(1) + 4095) / 4096); RET(0); }
H(getpagesize) { RET(4096); }
H(malloc_usable_size) { RET(0); }

/* ---- time: struct tm ends in a 64-bit offset and a pointer ---- */
static void give_tm(const struct tm *t, uint64_t at) {
    const int v[9] = {t->tm_sec, t->tm_min, t->tm_hour, t->tm_mday, t->tm_mon, t->tm_year, t->tm_wday, t->tm_yday, t->tm_isdst};
    memset((void *)(uintptr_t)at, 0, 56);
    for (int i = 0; i < 9; i++) k_w32(at + i * 4u, (uint32_t)v[i]);
    k_w64(at + 40, (uint64_t)(int64_t)t->tm_gmtoff);
    k_w64(at + 48, (uintptr_t)t->tm_zone);
}
static struct tm take_tm(uint64_t at) {
    struct tm t = {0};
    int *v[9] = {&t.tm_sec, &t.tm_min, &t.tm_hour, &t.tm_mday, &t.tm_mon, &t.tm_year, &t.tm_wday, &t.tm_yday, &t.tm_isdst};
    for (int i = 0; i < 9; i++) *v[i] = (int32_t)k_r32(at + i * 4u);
    t.tm_gmtoff = (long)k_r64(at + 40);
    t.tm_zone = (const char *)(uintptr_t)k_r64(at + 48);
    return t;
}
static KL_LOCAL uint64_t tm_buffer[7];
#define BROKEN_DOWN(name, host, out) H(name) { time_t t = (time_t)k_r64(X(0)); struct tm r; uint64_t at = out; host(&t, &r); give_tm(&r, at); RET(at); }
BROKEN_DOWN(gmtime, gmtime_r, (uintptr_t)tm_buffer) BROKEN_DOWN(gmtime_r, gmtime_r, X(1))
BROKEN_DOWN(localtime, localtime_r, (uintptr_t)tm_buffer) BROKEN_DOWN(localtime_r, localtime_r, X(1))
H(mktime) { struct tm t = take_tm(X(0)); int64_t r = mktime(&t); give_tm(&t, X(0)); RET(r); }
H(timegm) { struct tm t = take_tm(X(0)); int64_t r = timegm(&t); give_tm(&t, X(0)); RET(r); }
H(strftime) { struct tm t = take_tm(X(3)); RET(strftime(P(0), X(1), P(2), &t)); }
H(strftime_l) { struct tm t = take_tm(X(3)); RET(strftime(P(0), X(1), P(2), &t)); }
H(difftime) { c->v[0] = k_vd(k_from64((double)((int64_t)X(0) - (int64_t)X(1)))); }
OK(tzset)
H(clock_getres) { if (X(1)) { k_w64(X(1), 0); k_w64(X(1) + 8, 1000); } RET(0); }
H(times) { if (X(0)) memset(P(0), 0, 32); RET(clock() / (CLOCKS_PER_SEC / 100)); }

/* ---- the system ---- */
H(uname) {
    static const char *const v[6] = {"Linux", "localhost", "5.10.0", "#1", "aarch64", ""};
    for (int i = 0; i < 6; i++) snprintf((char *)P(0) + i * 65, 65, "%s", v[i]);
    RET(0);
}
H(getrusage) { memset(P(1), 0, 144); RET(0); }
H(getrlimit) { k_w64(X(1), 1 << 20); k_w64(X(1) + 8, 1 << 20); RET(0); }
OK(setrlimit)
H(getuid) { RET(10000); }
H(geteuid) { RET(10000); }
H(getgid) { RET(10000); }
H(getegid) { RET(10000); }
H(getppid) { RET(1); }
H(setenv) { INT(setenv(P(0), P(1), (int)X(2))); }
H(unsetenv) { INT(unsetenv(P(0))); }
H(system) { INT(-1); }
H(fork) { c->err = 38; INT(-1); }
H(pipe) { c->err = 38; INT(-1); }
H(pipe2) { c->err = 38; INT(-1); }
H(__cxa_demangle) { if (X(3)) k_w32(X(3), -2u); RET(0); }
H(android_set_abort_message) { if (X(0)) fprintf(stderr, "abort message: %s\n", (char *)P(0)); }

/* Plain sockets do not exist in a browser: games see a device that is offline. */
#define OFFLINE(name) H(name) { c->err = 101; INT(-1); }
OFFLINE(socket) OFFLINE(connect) OFFLINE(bind) OFFLINE(listen) OFFLINE(accept) OFFLINE(accept4) OFFLINE(send) OFFLINE(recv) OFFLINE(sendto)
OFFLINE(recvfrom) OFFLINE(sendmsg) OFFLINE(recvmsg) OFFLINE(shutdown) OFFLINE(setsockopt) OFFLINE(getsockopt) OFFLINE(getsockname)
OFFLINE(getpeername) OFFLINE(socketpair) OFFLINE(epoll_create) OFFLINE(epoll_create1) OFFLINE(epoll_ctl) OFFLINE(epoll_wait) OFFLINE(eventfd)
OFFLINE(inotify_init) OFFLINE(inotify_add_watch) OFFLINE(inotify_rm_watch) OFFLINE(getifaddrs)
H(getaddrinfo) { if (X(3)) k_w64(X(3), 0); RET(7); }
H(getnameinfo) { RET(8); }
OK(freeaddrinfo) OK(freeifaddrs) OK(poll) OK(select) OK(gethostbyname)
H(gai_strerror) { RET((uintptr_t)"offline"); }
H(gethostname) { snprintf(P(0), X(1), "localhost"); RET(0); }

/* ---- text ---- */
static uint64_t c_locale[64];
H(newlocale) { RET((uintptr_t)c_locale); }
H(duplocale) { RET((uintptr_t)c_locale); }
H(uselocale) { RET((uintptr_t)c_locale); }
OK(freelocale)
H(setlocale) { RET((uintptr_t)"C"); }
H(localeconv) { /* ten pointers, then small numbers */
    static uint64_t v[12];
    for (int i = 0; i < 10; i++) v[i] = (uintptr_t)"";
    v[0] = (uintptr_t)".";
    memset(&v[10], 127, 16);
    RET((uintptr_t)v);
}
H(__ctype_get_mb_cur_max) { RET(4); }
#define NUMBER(name, call, put) H(name) { char *end; uint64_t slot = X(1); put(call); if (slot) k_w64(slot, (uintptr_t)end); }
#define PUT_D(value) c->v[0] = k_vd(k_from64(value))
#define PUT_F(value) c->v[0] = k_vd(k_from32(value))
NUMBER(strtod_l, strtod(P(0), &end), PUT_D) NUMBER(strtof_l, strtof(P(0), &end), PUT_F)
NUMBER(strtoll_l, strtoll(P(0), &end, (int)X(2)), RET) NUMBER(strtoull_l, strtoull(P(0), &end, (int)X(2)), RET)
NUMBER(wcstod, wcstod(P(0), (wchar_t **)&end), PUT_D) NUMBER(wcstof, wcstof(P(0), (wchar_t **)&end), PUT_F)
NUMBER(wcstol, wcstoll(P(0), (wchar_t **)&end, (int)X(2)), RET) NUMBER(wcstoll, wcstoll(P(0), (wchar_t **)&end, (int)X(2)), RET)
NUMBER(wcstoul, wcstoull(P(0), (wchar_t **)&end, (int)X(2)), RET) NUMBER(wcstoull, wcstoull(P(0), (wchar_t **)&end, (int)X(2)), RET)
H(strerror_r) { snprintf(P(1), X(2), "error %d", (int)X(0)); RET(0); }
H(__gnu_strerror_r) { snprintf(P(1), X(2), "error %d", (int)X(0)); RET(X(1)); }
/* Multibyte state: the library's is 4 bytes or more, WebAssembly's is 8. Only whole characters are handled. */
H(mbrtowc) { mbstate_t s = {0}; wchar_t w = 0; uint64_t out = X(0); size_t r = X(1) ? mbrtowc(&w, P(1), X(2), &s) : 0; if (out && X(1)) k_w32(out, (uint32_t)w); INT((int64_t)(intptr_t)r); }
H(wcrtomb) { mbstate_t s = {0}; INT((int64_t)(intptr_t)(X(0) ? wcrtomb(P(0), (wchar_t)X(1), &s) : 1)); }
H(mbtowc) { wchar_t w = 0; int r = X(1) ? mbtowc(&w, P(1), X(2)) : 0; if (X(0) && X(1)) k_w32(X(0), (uint32_t)w); INT(r); }
H(btowc) { RET((uint32_t)btowc((int)X(0))); }
H(wctob) { RET((uint32_t)wctob((wint_t)X(0))); }
H(mbrlen) { mbstate_t s = {0}; INT((int64_t)(intptr_t)mbrlen(P(0), X(1), &s)); }
H(mbstowcs) { INT((int64_t)(intptr_t)mbstowcs(P(0), P(1), X(2))); }
H(wcstombs) { INT((int64_t)(intptr_t)wcstombs(P(0), P(1), X(2))); }
static void many_to_wide(Cpu *c, size_t in, size_t cap) {
    uint64_t slot = X(1), out = X(0);
    const char *s = (const char *)(uintptr_t)k_r64(slot), *end = in == SIZE_MAX ? 0 : s + in;
    mbstate_t st = {0};
    size_t n = 0;
    while (!out || n < cap) {
        if (end && s >= end) break;
        wchar_t w;
        size_t r = mbrtowc(&w, s, end ? (size_t)(end - s) : 4, &st);
        if (r >= (size_t)-2) { c->err = 84; INT(-1); return; }
        if (out) k_w32(out + n * 4, (uint32_t)w);
        if (!r) { s = 0; break; }
        s += r;
        n++;
    }
    if (out) k_w64(slot, (uintptr_t)s);
    RET(n);
}
H(mbsrtowcs) { many_to_wide(c, SIZE_MAX, X(2)); }
H(mbsnrtowcs) { many_to_wide(c, X(2), X(3)); }
static void wide_to_many(Cpu *c, size_t in, size_t cap) {
    uint64_t slot = X(1), out = X(0), s = k_r64(slot);
    size_t n = 0;
    for (size_t i = 0; i < in; i++) {
        char b[8];
        mbstate_t st = {0};
        wchar_t w = (wchar_t)k_r32(s);
        size_t r = wcrtomb(b, w, &st);
        if (r == (size_t)-1) { c->err = 84; INT(-1); return; }
        if (out && n + r > cap) break;
        if (out) memcpy((char *)(uintptr_t)out + n, b, r);
        if (!w) { s = 0; break; }
        n += r;
        s += 4;
    }
    if (out) k_w64(slot, s);
    RET(n);
}
H(wcsrtombs) { wide_to_many(c, SIZE_MAX, X(2)); }
H(wcsnrtombs) { wide_to_many(c, X(2), X(3)); }
H(getrandom) { for (uint64_t i = 0; i < X(1); i++) k_w8(X(0) + i, (uint64_t)rand() >> 4); RET(X(1)); }
H(arc4random) { RET((uint32_t)rand() << 16 ^ (uint32_t)rand()); }
H(arc4random_buf) { for (uint64_t i = 0; i < X(1); i++) k_w8(X(0) + i, (uint64_t)rand() >> 4); }
