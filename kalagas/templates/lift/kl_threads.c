/* Threads, locks, signals and thread-local data for lifted code.
 * Everything that waits is built on kl_wait and kl_wake, which work like Linux's futex. Locks live in the library's own
 * memory, so ones it set up statically work too. One place to wait also means a signal can reach a sleeping thread. */
#include "kl_threads.h"
#include <errno.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#ifdef __EMSCRIPTEN_PTHREADS__
#include <emscripten/threading.h>
#endif

#define X(n) (c->x[n])
#define P(n) ((void *)(uintptr_t)c->x[n])
#define H(name) void kh_##name(Cpu *c)
#define RET(v) (c->x[0] = (uint64_t)(v))
#define OK(name) H(name) { RET(0); }
#define SECOND UINT64_C(1000000000)

static uint32_t load(uint64_t a) { return (uint32_t)k_lda32(a); }
static int swap_if(uint64_t a, uint32_t old, uint32_t v) { return (uint32_t)k_cas32(a, old, v) == old; }

/* ---- threads ---- */
static pthread_mutex_t list_lock = PTHREAD_MUTEX_INITIALIZER;
static KlThread *threads;
static uint32_t next_tid = 1;
static uint64_t key_end[256];
static unsigned n_keys = 1;

static KlThread *new_thread(uint64_t stack_size) {
    KlThread *t = calloc(1, sizeof *t);
    if (!t) return 0;
    t->stack_size = stack_size;
    t->stack = (uintptr_t)malloc(stack_size);
    if (!t->stack) { free(t); return 0; }
    pthread_mutex_init(&t->lock, 0);
    pthread_cond_init(&t->wake, 0);
    pthread_mutex_lock(&list_lock);
    t->tid = next_tid++;
    t->next = threads;
    threads = t;
    pthread_mutex_unlock(&list_lock);
    return t;
}
static void free_thread(KlThread *t) {
    pthread_mutex_lock(&list_lock);
    for (KlThread **p = &threads; *p; p = &(*p)->next) if (*p == t) { *p = t->next; break; }
    pthread_mutex_unlock(&list_lock);
    free((void *)(uintptr_t)t->stack);
    free(t);
}
static void enter(Cpu *c, KlThread *t) {
    c->thread = t;
    t->cpu = c;
    t->host = pthread_self();
    c->sp = (t->stack + t->stack_size - 64) & ~UINT64_C(15);
    c->tls = (uintptr_t)calloc(1, 4096) + 2048;
    t->tls = calloc(kl_module_count + 1, sizeof *t->tls);
    /* Signals that came before the thread ran. */
    pthread_mutex_lock(&t->lock);
    if (t->signals & ~t->blocked) c->stop |= 2;
    pthread_mutex_unlock(&t->lock);
}
void kl_attach(Cpu *c) {
    if (c->thread) return;
    KlThread *t = new_thread(1 << 20);
    if (!t) { fputs("Kalagas: out of memory\n", stderr); abort(); }
    enter(c, t);
}
uint64_t kl_tls_block(Cpu *c, unsigned m) {
    uint64_t *p = &c->thread->tls[m];
    if (!*p) {
        const KlModule *k = &kl_modules[m];
        void *b = 0;
        if (posix_memalign(&b, 64, k->tls_size + 64)) kl_trap(c, 0, "out of memory");
        memset(b, 0, k->tls_size + 64);
        memcpy(b, (void *)(uintptr_t)(kl_img[m] + k->tls), k->tls_stored);
        *p = (uintptr_t)b;
    }
    return *p;
}

/* ---- waiting ---- */
static struct Bucket { pthread_mutex_t lock; KlThread *first; } buckets[64] = {[0 ... 63] = {PTHREAD_MUTEX_INITIALIZER, 0}};
static struct Bucket *bucket(uint64_t a) { return &buckets[(a >> 2) * 2654435761u >> 12 & 63]; }

int kl_wait(Cpu *c, uint64_t a, uint32_t value, uint64_t until) {
    KlThread *t = c->thread;
    if (load(a) != value) return KL_CHANGED;
#if !KL_THREADS
    if (until) return KL_TIMEOUT;
    kl_trap(c, 0, "the library waits for another thread. Build with -DKALAGAS_THREADS=ON");
#endif
    struct Bucket *b = bucket(a);
    pthread_mutex_lock(&b->lock);
    if (load(a) != value) { pthread_mutex_unlock(&b->lock); return KL_CHANGED; }
    t->waits_at = a;
    t->woken = 0;
    t->next_waiting = 0;
    KlThread **end = &b->first; /* first come, first served */
    while (*end) end = &(*end)->next_waiting;
    *end = t;
    pthread_mutex_unlock(&b->lock);

    int timed_out = 0;
    pthread_mutex_lock(&t->lock);
    while (!t->woken && !(t->signals & ~t->blocked) && !timed_out) {
        if (!until) { pthread_cond_wait(&t->wake, &t->lock); continue; }
        uint64_t now = k_counter();
        if (now >= until) { timed_out = 1; break; }
        struct timespec at;
        clock_gettime(CLOCK_REALTIME, &at);
        uint64_t ns = (uint64_t)at.tv_nsec + (until - now) % SECOND;
        at.tv_sec += (time_t)((until - now) / SECOND + ns / SECOND);
        at.tv_nsec = (long)(ns % SECOND);
        pthread_cond_timedwait(&t->wake, &t->lock, &at);
    }
    pthread_mutex_unlock(&t->lock);

    pthread_mutex_lock(&b->lock);
    int woken = 1;
    for (KlThread **p = &b->first; *p; p = &(*p)->next_waiting) if (*p == t) { *p = t->next_waiting; woken = 0; break; }
    pthread_mutex_unlock(&b->lock);
    return woken ? KL_OK : timed_out ? KL_TIMEOUT : KL_INTERRUPTED;
}
int kl_wake(uint64_t a, int count) {
    struct Bucket *b = bucket(a);
    int n = 0;
    pthread_mutex_lock(&b->lock);
    for (KlThread **p = &b->first; *p && n < count;) {
        KlThread *t = *p;
        if (t->waits_at != a) { p = &t->next_waiting; continue; }
        *p = t->next_waiting;
        pthread_mutex_lock(&t->lock);
        t->woken = 1;
        pthread_cond_signal(&t->wake);
        pthread_mutex_unlock(&t->lock);
        n++;
    }
    pthread_mutex_unlock(&b->lock);
    return n;
}
/* Wait, and run signal handlers that arrive meanwhile. */
static int wait_on(Cpu *c, uint64_t a, uint32_t value, uint64_t until) {
    int r;
    while ((r = kl_wait(c, a, value, until)) == KL_INTERRUPTED) kl_signals(c);
    return r;
}
static uint64_t deadline(int clock, uint64_t at) { /* a moment in the library's struct timespec */
    uint64_t now = k_counter(), then = k_r64(at) * SECOND + k_r64(at + 8);
    int64_t left = (int64_t)(then - (clock ? now : kl_date()));
    return now + (left > 0 ? (uint64_t)left : 0);
}
static uint64_t duration(uint64_t at) { return k_counter() + k_r64(at) * SECOND + k_r64(at + 8); }

/* ---- starting and ending ---- */
static void clean_up(Cpu *c) {
    KlThread *t = c->thread;
    for (struct KlExit *e; (e = t->at_exit);) {
        t->at_exit = e->next;
        X(0) = e->arg;
        kl_call(c, e->fn);
        free(e);
    }
    for (int round = 0, again = 1; again && round < 4; round++) {
        again = 0;
        for (unsigned i = 1; i < 256; i++) {
            uint64_t v = t->keys[i];
            if (!v || !key_end[i]) continue;
            t->keys[i] = 0;
            X(0) = v;
            kl_call(c, key_end[i]);
            again = 1;
        }
    }
}
/* Starting a browser worker needs the page's main thread to be free, which it may not be. So threads that are done
 * stay, and take the next job. */
static pthread_cond_t job_ready = PTHREAD_COND_INITIALIZER;
static KlThread *jobs;
static unsigned idle; /* threads that are free, or will be in a moment, without a job set aside for them */

static void run_thread(KlThread *t) {
    Cpu *c = &kl_cpu;
    memset(c, 0, sizeof *c);
    enter(c, t);
    X(0) = t->arg;
    kl_call(c, t->start);
    if (c->stop & 1) {
        if (c->go != 1) kl_trap(c, 0, "nobody caught a C++ exception in this thread");
        c->go = 0;
        kl_settle(c);
    } else t->result = X(0);
    clean_up(c);
    for (unsigned m = 0; m < kl_module_count; m++) free((void *)(uintptr_t)t->tls[m]);
    free(t->tls);
    free((void *)(uintptr_t)(c->tls - 2048));
    c->thread = 0;
    pthread_mutex_lock(&list_lock);
    t->cpu = 0;
    int detached = t->detached;
    t->done = 1;
    idle++;
    pthread_mutex_unlock(&list_lock);
    if (detached) free_thread(t);
    else kl_wake((uintptr_t)&t->done, 1 << 30);
}
static void *host_thread(void *first) {
    for (KlThread *t = first;;) {
        run_thread(t);
        pthread_mutex_lock(&list_lock);
        while (!jobs) pthread_cond_wait(&job_ready, &list_lock);
        t = jobs;
        jobs = t->next_waiting;
        pthread_mutex_unlock(&list_lock);
    }
    return 0;
}
/* Our pthread_attr_t: detached (32 bits), stack address, stack size. */
#define DEFAULT_STACK (1 << 20)
H(pthread_attr_init) { memset(P(0), 0, 24); k_w64(X(0) + 16, DEFAULT_STACK); RET(0); }
OK(pthread_attr_destroy)
H(pthread_attr_setdetachstate) { k_w32(X(0), X(1)); RET(0); }
H(pthread_attr_getdetachstate) { k_w32(X(1), k_r32(X(0))); RET(0); }
H(pthread_attr_setstacksize) { k_w64(X(0) + 16, X(1)); RET(0); }
H(pthread_attr_getstacksize) { k_w64(X(1), k_r64(X(0) + 16)); RET(0); }
H(pthread_attr_setstack) { k_w64(X(0) + 16, X(2)); RET(0); }
H(pthread_attr_getstack) { k_w64(X(1), k_r64(X(0) + 8)); k_w64(X(2), k_r64(X(0) + 16)); RET(0); }
H(pthread_attr_getguardsize) { k_w64(X(1), 0); RET(0); }
OK(pthread_attr_setguardsize) OK(pthread_attr_setschedparam) OK(pthread_attr_setschedpolicy) OK(pthread_attr_setinheritsched) OK(pthread_attr_setscope)
H(pthread_attr_getschedparam) { k_w32(X(1), 0); RET(0); }
H(pthread_getattr_np) {
    KlThread *t = P(0);
    k_w64(X(1), 0);
    k_w64(X(1) + 8, t->stack);
    k_w64(X(1) + 16, t->stack_size);
    RET(0);
}
H(pthread_create) {
#if KL_THREADS
    uint64_t size = X(1) ? k_r64(X(1) + 16) : DEFAULT_STACK, out = X(0);
    KlThread *t = new_thread(size < 65536 ? 65536 : size);
    if (!t) { RET(11); return; }
    t->detached = X(1) && k_r32(X(1)) == 1;
    t->start = X(2);
    t->arg = X(3);
    t->blocked = c->thread->blocked;
    k_w64(out, (uintptr_t)t);
    pthread_mutex_lock(&list_lock);
    int free_one = idle > 0;
#ifdef KALAGAS_POOL
    static int hosts;
    if (!free_one && ++hosts == KALAGAS_POOL + 1)
        fprintf(stderr, "Kalagas: the game runs more than %d threads at once. If it freezes now, build with a higher -DKALAGAS_POOL\n", KALAGAS_POOL);
#endif
    if (free_one) {
        idle--;
        t->next_waiting = jobs;
        jobs = t;
        pthread_cond_signal(&job_ready);
    }
    pthread_mutex_unlock(&list_lock);
    if (free_one) { RET(0); return; }
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 1 << 20);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); /* joining goes through t->done */
    pthread_t host;
    int e = pthread_create(&host, &a, host_thread, t);
    pthread_attr_destroy(&a);
    if (e) { fprintf(stderr, "Kalagas: a thread could not start (%s). Raise KALAGAS_POOL in CMake\n", strerror(e)); free_thread(t); RET(11); return; }
    RET(0);
#else
    static int seen;
    if (!seen++) fputs("Kalagas: the library tried to start a thread. Build with -DKALAGAS_THREADS=ON to allow it\n", stderr);
    RET(11);
#endif
}
H(pthread_join) {
    KlThread *t = P(0);
    uint64_t out = X(1);
    while (!__atomic_load_n(&t->done, __ATOMIC_SEQ_CST)) wait_on(c, (uintptr_t)&t->done, 0, 0);
    if (out) k_w64(out, t->result);
    pthread_mutex_lock(&bucket((uintptr_t)&t->done)->lock); /* the thread may still be in kl_wake */
    pthread_mutex_unlock(&bucket((uintptr_t)&t->done)->lock);
    free_thread(t);
    RET(0);
}
H(pthread_detach) {
    KlThread *t = P(0);
    pthread_mutex_lock(&list_lock);
    t->detached = 1;
    int done = t->done;
    pthread_mutex_unlock(&list_lock);
    if (done) free_thread(t);
    RET(0);
}
H(pthread_exit) { c->thread->result = X(0); c->go = 1; __atomic_fetch_or(&c->stop, 1, __ATOMIC_SEQ_CST); }
H(pthread_self) { RET((uintptr_t)c->thread); }
H(pthread_equal) { RET(X(0) == X(1)); }
H(gettid) { RET(c->thread->tid); }
H(getpid) { RET(1); }
H(pthread_gettid_np) { RET(((KlThread *)P(0))->tid); }
OK(pthread_setname_np) OK(pthread_setschedparam) OK(pthread_setschedprio) OK(setpriority) OK(getpriority) OK(prctl)
OK(sched_setaffinity) OK(sched_setscheduler) OK(sched_get_priority_min) OK(sched_get_priority_max) OK(pthread_atfork)
H(pthread_getname_np) { if (X(2)) k_w8(X(1), 0); RET(0); }
H(pthread_getschedparam) { k_w32(X(1), 0); k_w32(X(2), 0); RET(0); }
static int cores(void) {
#if !KL_THREADS
    return 1;
#elif defined __EMSCRIPTEN__
    int n = emscripten_num_logical_cores();
    return n < 1 ? 1 : n > 4 ? 4 : n; /* games start one worker for each, and tablets have little memory */
#else
    return 4;
#endif
}
H(sched_getaffinity) { memset(P(2), 0, X(1)); k_w8(X(2), (1u << cores()) - 1); RET(0); }
H(sched_getcpu) { RET(0); }
H(get_nprocs) { RET(cores()); }
H(get_nprocs_conf) { RET(cores()); }
H(sysconf) {
    switch ((int)X(0)) { /* Android's numbers, then Linux's */
        case 39: case 40: case 30: RET(4096); break;
        case 96: case 97: case 83: case 84: RET(cores()); break;
        case 98: case 85: RET(262144); break; /* 1 GB of pages */
        case 99: case 86: RET(131072); break;
        case 6: case 2: RET(100); break;
        default: RET(-1);
    }
}

H(sched_yield) {
#if KL_THREADS
    sched_yield();
#endif
    RET(0);
}
static void rest(Cpu *c, uint64_t until) {
#if KL_THREADS
    static uint32_t never;
    while (k_counter() < until) wait_on(c, (uintptr_t)&never, 0, until);
#endif
}
H(usleep) { rest(c, k_counter() + (uint32_t)X(0) * UINT64_C(1000)); RET(0); }
H(sleep) { rest(c, k_counter() + (uint32_t)X(0) * SECOND); RET(0); }
H(nanosleep) { rest(c, duration(X(0))); RET(0); }
H(clock_nanosleep) { rest(c, X(1) ? deadline((int)X(0), X(2)) : duration(X(2))); RET(0); }

/* ---- keys ---- */
H(pthread_key_create) {
    pthread_mutex_lock(&list_lock);
    unsigned k = n_keys < 256 ? n_keys++ : 0;
    pthread_mutex_unlock(&list_lock);
    if (!k) { RET(11); return; }
    key_end[k] = X(1);
    k_w32(X(0), k);
    RET(0);
}
H(pthread_key_delete) { key_end[X(0) & 255] = 0; RET(0); }
H(pthread_setspecific) { c->thread->keys[X(0) & 255] = X(1); RET(0); }
H(pthread_getspecific) { RET(c->thread->keys[X(0) & 255]); }
static void at_exit(Cpu *c, uint64_t fn, uint64_t arg) {
    struct KlExit *e = malloc(sizeof *e);
    *e = (struct KlExit){fn, arg, c->thread->at_exit};
    c->thread->at_exit = e;
    RET(0);
}
H(__cxa_thread_atexit_impl) { at_exit(c, X(0), X(1)); }
H(__cxa_thread_atexit) { at_exit(c, X(0), X(1)); }

/* ---- locks ----
 * Mutex: kind in bits 14-15 of word 0, as Android's static initialisers have it; then state (0 free, 1 taken,
 * 2 taken and waited for), owner, depth. */
static int lock(Cpu *c, uint64_t m, int try, uint64_t until) {
    uint32_t kind = k_r16(m) >> 14, me = c->thread->tid;
    if (kind && load(m + 8) == me) {
        if (kind == 2) return 35;
        k_w32(m + 12, k_r32(m + 12) + 1);
        return 0;
    }
    if (!swap_if(m + 4, 0, 1)) {
        if (try) return 16;
        while ((uint32_t)k_swp32(m + 4, 2) != 0) if (wait_on(c, m + 4, 2, until) == KL_TIMEOUT) return 110;
    }
    k_stl32(m + 8, me);
    return 0;
}
static int unlock(Cpu *c, uint64_t m) {
    if (k_r16(m) >> 14) {
        if (load(m + 8) != c->thread->tid) return 1;
        if (k_r32(m + 12)) { k_w32(m + 12, k_r32(m + 12) - 1); return 0; }
    }
    k_stl32(m + 8, 0);
    if ((uint32_t)k_swp32(m + 4, 0) == 2) kl_wake(m + 4, 1);
    return 0;
}
H(pthread_mutex_init) { memset(P(0), 0, 16); if (X(1)) k_w32(X(0), (k_r32(X(1)) & 3) << 14); RET(0); }
H(pthread_mutex_lock) { RET(lock(c, X(0), 0, 0)); }
H(pthread_mutex_trylock) { RET(lock(c, X(0), 1, 0)); }
H(pthread_mutex_timedlock) { RET(lock(c, X(0), 0, deadline(0, X(1)))); }
H(pthread_mutex_unlock) { RET(unlock(c, X(0))); }
OK(pthread_mutex_destroy)
H(pthread_mutexattr_init) { k_w32(X(0), 0); RET(0); }
H(pthread_mutexattr_settype) { k_w32(X(0), X(1)); RET(0); }
H(pthread_mutexattr_gettype) { k_w32(X(1), k_r32(X(0))); RET(0); }
OK(pthread_mutexattr_destroy) OK(pthread_mutexattr_setpshared) OK(pthread_mutexattr_setprotocol)

/* Condition: clock, then a counter that every signal moves on. */
H(pthread_cond_init) { memset(P(0), 0, 8); if (X(1)) k_w32(X(0), k_r32(X(1))); RET(0); }
static int cond_wait(Cpu *c, uint64_t v, uint64_t m, uint64_t until) {
    uint32_t now = load(v + 4);
    unlock(c, m);
    int r = wait_on(c, v + 4, now, until);
    lock(c, m, 0, 0);
    return r == KL_TIMEOUT ? 110 : 0;
}
H(pthread_cond_wait) { RET(cond_wait(c, X(0), X(1), 0)); }
H(pthread_cond_timedwait) { RET(cond_wait(c, X(0), X(1), deadline(k_r32(X(0)) & 2, X(2)))); }
H(pthread_cond_timedwait_monotonic_np) { RET(cond_wait(c, X(0), X(1), deadline(1, X(2)))); }
H(pthread_cond_timedwait_relative_np) { RET(cond_wait(c, X(0), X(1), duration(X(2)))); }
H(pthread_cond_clockwait) { RET(cond_wait(c, X(0), X(1), deadline((int)X(2), X(3)))); }
H(pthread_cond_signal) { k_add32(X(0) + 4, 1); kl_wake(X(0) + 4, 1); RET(0); }
H(pthread_cond_broadcast) { k_add32(X(0) + 4, 1); kl_wake(X(0) + 4, 1 << 30); RET(0); }
OK(pthread_cond_destroy)
H(pthread_condattr_init) { k_w32(X(0), 0); RET(0); }
H(pthread_condattr_setclock) { k_w32(X(0), X(1) ? 2 : 0); RET(0); }
OK(pthread_condattr_destroy) OK(pthread_condattr_setpshared)

/* Read-write lock: readers, or ~0 for a writer. */
#define WRITER UINT32_MAX
static int lock_rw(Cpu *c, uint64_t a, int write, int try) {
    for (;;) {
        uint32_t v = load(a + 4);
        if (write ? v == 0 : v != WRITER) { if (swap_if(a + 4, v, write ? WRITER : v + 1)) return 0; }
        else if (try) return 16;
        else wait_on(c, a + 4, v, 0);
    }
}
H(pthread_rwlock_init) { memset(P(0), 0, 8); RET(0); }
H(pthread_rwlock_rdlock) { RET(lock_rw(c, X(0), 0, 0)); }
H(pthread_rwlock_wrlock) { RET(lock_rw(c, X(0), 1, 0)); }
H(pthread_rwlock_tryrdlock) { RET(lock_rw(c, X(0), 0, 1)); }
H(pthread_rwlock_trywrlock) { RET(lock_rw(c, X(0), 1, 1)); }
H(pthread_rwlock_unlock) {
    uint64_t a = X(0) + 4;
    if (load(a) == WRITER) k_stl32(a, 0); else k_add32(a, UINT32_MAX);
    kl_wake(a, 1 << 30); /* waiters sleep on the exact value, so any change wakes them */
    RET(0);
}
OK(pthread_rwlock_destroy) OK(pthread_rwlockattr_init) OK(pthread_rwlockattr_destroy)

H(sem_init) { k_w32(X(0), X(2)); RET(0); }
OK(sem_destroy)
static void sem_take(Cpu *c, int try, uint64_t until) {
    uint64_t s = X(0);
    for (;;) {
        uint32_t v = load(s);
        if (v) { if (swap_if(s, v, v - 1)) { RET(0); return; } continue; }
        if (try) { c->err = 11; RET(-1); return; }
        if (wait_on(c, s, 0, until) == KL_TIMEOUT) { c->err = 110; RET(-1); return; }
    }
}
H(sem_wait) { sem_take(c, 0, 0); }
H(sem_trywait) { sem_take(c, 1, 0); }
H(sem_timedwait) { sem_take(c, 0, deadline(0, X(1))); }
H(sem_post) { k_add32(X(0), 1); kl_wake(X(0), 1); RET(0); }
H(sem_getvalue) { k_w32(X(1), load(X(0))); RET(0); }

H(pthread_once) {
    uint64_t flag = X(0), fn = X(1);
    for (uint32_t v; (v = load(flag)) != 2;) {
        if (v == 0 && swap_if(flag, 0, 1)) {
            kl_call(c, fn);
            k_stl32(flag, c->stop & 1 ? 0 : 2);
            kl_wake(flag, 1 << 30);
            if (c->stop & 1) return;
        } else if (v == 1) wait_on(c, flag, 1, 0);
    }
    RET(0);
}
/* Guards of function-level statics: byte 0 says done, word 1 says busy. */
H(__cxa_guard_acquire) {
    uint64_t g = X(0);
    for (;;) {
        if (k_lda8(g)) { RET(0); return; }
        if (swap_if(g + 4, 0, 1)) {
            if (!k_lda8(g)) { RET(1); return; }
            k_stl32(g + 4, 0);
            kl_wake(g + 4, 1 << 30);
        } else wait_on(c, g + 4, 1, 0);
    }
}
static void guard_end(uint64_t g, int done) { if (done) k_stl8(g, 1); k_stl32(g + 4, 0); kl_wake(g + 4, 1 << 30); }
H(__cxa_guard_release) { guard_end(X(0), 1); }
H(__cxa_guard_abort) { guard_end(X(0), 0); }

/* ---- signals ----
 * Garbage collectors stop other threads with signals. There are none in a browser, so a thread looks for them
 * after each call it makes, and whenever it sleeps. */
static uint64_t actions[64][2]; /* handler, flags */
static void update_stop(Cpu *c) { /* with the thread's lock held */
    KlThread *t = c->thread;
    if (t->signals & ~t->blocked) __atomic_fetch_or(&c->stop, 2, __ATOMIC_SEQ_CST);
    else __atomic_fetch_and(&c->stop, ~2u, __ATOMIC_SEQ_CST);
}
void kl_signals(Cpu *c) {
    KlThread *t = c->thread;
    for (;;) {
        pthread_mutex_lock(&t->lock);
        uint64_t ready = t->signals & ~t->blocked;
        int n = ready ? __builtin_ctzll(ready) : 0;
        t->signals &= ~(ready & -ready);
        uint64_t was = t->blocked;
        if (n) t->blocked |= UINT64_C(1) << n;
        update_stop(c);
        pthread_mutex_unlock(&t->lock);
        if (!ready) return;
        uint64_t handler = actions[n][0];
        if (handler > 1) {
            Cpu keep = *c;
            /* The handler gets a signal frame on the thread's own stack. The registers are in it, so a
             * garbage collector that scans the stack sees them. */
            uint64_t info = (c->sp - 128 - 4992) & ~UINT64_C(15), context = info + 128;
            memset((void *)(uintptr_t)info, 0, 4992);
            k_w32(info, (uint32_t)n);
            for (int i = 0; i < 31; i++) k_w64(context + 184 + (uint64_t)i * 8, keep.x[i]);
            k_w64(context + 184 + 248, keep.sp);
            k_w64(context + 184 + 256, keep.x[30]);
            c->sp = info - 64;
            X(0) = (uint64_t)n;
            X(1) = info;
            X(2) = context;
            kl_call(c, handler);
            if (c->stop & 1) kl_trap(c, 0, "a signal handler was left by an exception or longjmp");
            uint32_t stop = c->stop, err = c->err;
            *c = keep;
            c->stop = stop;
            c->err = err;
        }
        pthread_mutex_lock(&t->lock);
        t->blocked = was;
        update_stop(c);
        pthread_mutex_unlock(&t->lock);
    }
}
static int send(KlThread *t, int n) {
    if (n < 0 || n > 63) return 22;
    int found = 0;
    pthread_mutex_lock(&list_lock); /* keeps the thread from ending meanwhile */
    for (KlThread *p = threads; p; p = p->next) {
        if (p != t || p->done) continue;
        found = 1;
        if (!n || actions[n][0] <= 1) break;
        pthread_mutex_lock(&t->lock);
        t->signals |= UINT64_C(1) << n;
        if (t->cpu) update_stop(t->cpu);
        pthread_cond_signal(&t->wake);
        pthread_mutex_unlock(&t->lock);
        break;
    }
    pthread_mutex_unlock(&list_lock);
    return found ? 0 : 3;
}
H(pthread_kill) { RET(send(P(0), (int)X(1))); }
H(kill) { RET(send(c->thread, (int)X(1))); }
H(raise) { RET(send(c->thread, (int)X(0))); }
static int send_to(uint32_t tid, int n) {
    KlThread *t;
    pthread_mutex_lock(&list_lock);
    for (t = threads; t && t->tid != tid; t = t->next) {}
    pthread_mutex_unlock(&list_lock);
    return t ? send(t, n) : 3;
}
/* Android's struct sigaction: flags, handler, mask. */
H(sigaction) {
    int n = (int)X(0);
    if (n < 1 || n > 63) { c->err = 22; RET(-1); return; }
    uint64_t handler = actions[n][0], flags = actions[n][1];
    if (X(1)) { actions[n][1] = k_r32(X(1)); actions[n][0] = k_r64(X(1) + 8); }
    if (X(2)) { memset(P(2), 0, 32); k_w32(X(2), flags); k_w64(X(2) + 8, handler); }
    RET(0);
}
H(signal) { int n = (int)X(0) & 63; uint64_t old = actions[n][0]; actions[n][0] = X(1); RET(old); }
H(sigemptyset) { k_w64(X(0), 0); RET(0); }
H(sigfillset) { k_w64(X(0), ~UINT64_C(0)); RET(0); }
H(sigaddset) { k_w64(X(0), k_r64(X(0)) | UINT64_C(1) << ((X(1) - 1) & 63)); RET(0); }
H(sigdelset) { k_w64(X(0), k_r64(X(0)) & ~(UINT64_C(1) << ((X(1) - 1) & 63))); RET(0); }
H(sigismember) { RET(k_r64(X(0)) >> ((X(1) - 1) & 63) & 1); }
OK(sigaltstack)
static void set_mask(Cpu *c, uint64_t mask) {
    pthread_mutex_lock(&c->thread->lock);
    c->thread->blocked = mask;
    update_stop(c);
    pthread_mutex_unlock(&c->thread->lock);
}
H(pthread_sigmask) {
    uint64_t old = c->thread->blocked;
    if (X(1)) {
        uint64_t m = k_r64(X(1)) << 1; /* a sigset's bit 0 is signal 1 */
        set_mask(c, (int)X(0) == 0 ? old | m : (int)X(0) == 1 ? old & ~m : m);
    }
    if (X(2)) k_w64(X(2), old >> 1);
    RET(0);
}
H(sigprocmask) { kh_pthread_sigmask(c); }
H(sigsuspend) {
    static uint32_t never;
    uint64_t old = c->thread->blocked;
    set_mask(c, k_r64(X(0)) << 1);
#if KL_THREADS
    kl_wait(c, (uintptr_t)&never, 0, 0); /* only a signal ends this */
#endif
    kl_signals(c);
    set_mask(c, old);
    c->err = 4;
    RET(-1);
}

/* ---- the kernel ---- */
static int64_t futex(Cpu *c, uint64_t a, int op, uint32_t value, uint64_t time, uint64_t a2, uint32_t v3) {
    int clock = !(op & 256);
    switch (op & 127) {
        case 0: case 9: { /* wait */
            uint64_t until = !time ? 0 : (op & 127) ? deadline(clock, time) : duration(time);
            int r = kl_wait(c, a, value, until);
            if (r == KL_INTERRUPTED) kl_signals(c);
            return -r;
        }
        case 1: case 10: return kl_wake(a, (int)value);
        case 3: case 4: /* requeue: waking everyone is slower and just as right */
            if ((op & 127) == 4 && load(a) != v3) return -11;
            return kl_wake(a, 1 << 30);
        default: return -38;
    }
}
static int64_t kernel(Cpu *c, uint64_t n, const uint64_t *a) {
    static int seen;
    switch (n) {
        case 64: return (int64_t)fwrite((void *)(uintptr_t)a[1], 1, a[2], a[0] == 2 ? stderr : stdout);
        case 98: return futex(c, a[0], (int)a[1], (uint32_t)a[2], a[3], a[4], (uint32_t)a[5]);
        case 101: rest(c, duration(a[0])); return 0;
        case 113: { uint64_t t = a[0] ? k_counter() : kl_date(); k_w64(a[1], t / SECOND); k_w64(a[1] + 8, t % SECOND); return 0; }
        case 123: memset((void *)(uintptr_t)a[2], 0, a[1]); k_w8(a[2], (1u << cores()) - 1); return 8;
        case 124: return 0;
        case 130: return -send_to((uint32_t)a[0], (int)a[1]);
        case 131: return -send_to((uint32_t)a[1], (int)a[2]);
        case 93: case 94: exit((int)a[0]);
        case 172: case 173: return 1;
        case 178: return c->thread->tid;
        case 283: __atomic_thread_fence(__ATOMIC_SEQ_CST); return 0; /* membarrier */
        case 278: for (uint64_t i = 0; i < a[1]; i++) k_w8(a[0] + i, (uint64_t)rand() >> 4); return (int64_t)a[1]; /* getrandom */
        default:
            if (!seen++) fprintf(stderr, "Kalagas: the library asked the kernel for number %llu, which has no web version\n", (unsigned long long)n);
            return -38;
    }
}
void kl_svc(Cpu *c) { RET(kernel(c, X(8), c->x)); }
H(syscall) {
    uint64_t a[6];
    for (int i = 0; i < 6; i++) a[i] = X(i + 1);
    int64_t r = kernel(c, X(0), a);
    if (r < 0 && r > -4096) { c->err = (uint32_t)-r; r = -1; }
    RET(r);
}

/* ---- finding libraries and functions ---- */
#define EVERYTHING 0x100
static KL_LOCAL const char *dl_problem;
H(dlopen) {
    static const char *const system[] = {"libc.so", "libm.so", "libdl.so", "liblog.so", "libandroid.so", "libEGL.so", "libGLESv2.so", "libGLESv3.so", "libGLESv1_CM.so"};
    const char *name = P(0);
    if (!name) { RET(EVERYTHING); return; }
    if (strrchr(name, '/')) name = strrchr(name, '/') + 1;
    for (unsigned m = 0; m < kl_module_count; m++) if (!strcmp(kl_modules[m].name, name)) { RET(m + 1); return; }
    for (size_t i = 0; i < sizeof system / sizeof *system; i++) if (!strcmp(system[i], name)) { RET(EVERYTHING); return; }
    fprintf(stderr, "Kalagas: the library looked for %s, which is not here\n", name);
    dl_problem = "library not found";
    RET(0);
}
H(android_dlopen_ext) { kh_dlopen(c); }
static void look_up(Cpu *c, uint64_t handle, const char *name) {
    int m = handle && handle <= kl_module_count ? (int)handle - 1 : -1;
    uint64_t a = kl_find(m, name);
    if (!a && m < 0) a = kl_bridge_address(name);
    if (!a) dl_problem = "symbol not found";
    RET(a);
}
H(dlsym) { look_up(c, X(0), P(1)); }
H(dlvsym) { look_up(c, X(0), P(1)); }
OK(dlclose)
H(dlerror) { RET((uintptr_t)dl_problem); dl_problem = 0; }
H(dladdr) { /* file, base, symbol, its address */
    uint64_t a = X(0), out = X(1);
    int m = kl_module_of(a);
    if (m < 0) { RET(0); return; }
    const KlExport *e = kl_near(m, (uint32_t)(a - kl_img[m]));
    k_w64(out, (uintptr_t)kl_modules[m].name);
    k_w64(out + 8, kl_img[m]);
    k_w64(out + 16, e ? (uintptr_t)e->name : 0);
    k_w64(out + 24, e ? kl_img[m] + e->at : 0);
    RET(1);
}
H(dl_iterate_phdr) { /* how the C++ runtime finds unwind tables */
    uint64_t fn = X(0), data = X(1), sp = c->sp;
    RET(0);
    for (unsigned m = 0; m < kl_module_count; m++) {
        if (k_r32(kl_img[m]) != 0x464c457f) continue; /* no ELF header in memory */
        uint64_t info = c->sp = (sp - 80) & ~UINT64_C(15);
        memset((void *)(uintptr_t)info, 0, 64);
        k_w64(info, kl_img[m]);
        k_w64(info + 8, (uintptr_t)kl_modules[m].name);
        k_w64(info + 16, kl_img[m] + k_r64(kl_img[m] + 32));
        k_w16(info + 24, k_r16(kl_img[m] + 56));
        k_w64(info + 32, kl_module_count);
        X(0) = info;
        X(1) = 64;
        X(2) = data;
        kl_call(c, fn);
        if (c->stop & 1) return;
        if ((uint32_t)X(0)) break;
    }
    c->sp = sp;
}

#ifdef __EMSCRIPTEN_PTHREADS__
static void run_there(int c, int fn) { ((void (*)(Cpu *))fn)((Cpu *)c); }
int kl_on_main(Cpu *c, void (*fn)(Cpu *)) {
    if (emscripten_is_main_runtime_thread()) return 0;
    emscripten_sync_run_in_main_runtime_thread(EM_FUNC_SIG_VII, run_there, (int)c, (int)fn);
    return 1;
}
#endif
