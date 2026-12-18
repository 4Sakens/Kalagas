#pragma once
#include "kl_rt.h"
#include <pthread.h>
typedef struct KlThread {
    Cpu *cpu;
    pthread_t host;
    pthread_mutex_t lock; /* guards: woken, signals, and sleeping on `wake` */
    pthread_cond_t wake;
    struct KlThread *next_waiting, *next;
    uint64_t waits_at;
    int woken;
    uint32_t tid, done, detached;
    uint64_t signals, blocked; /* bit n: signal n */
    uint64_t start, arg, result, stack, stack_size;
    uint64_t keys[256], *tls;
    struct KlExit { uint64_t fn, arg; struct KlExit *next; } *at_exit;
} KlThread;
enum { KL_OK = 0, KL_INTERRUPTED = 4, KL_CHANGED = 11, KL_TIMEOUT = 110 };
/* Sleep while the 32-bit value at an address stays the same. `until`: nanoseconds on k_counter's clock, 0 for no limit. */
int kl_wait(Cpu *c, uint64_t address, uint32_t value, uint64_t until);
int kl_wake(uint64_t address, int count);
uint64_t kl_tls_block(Cpu *c, unsigned module);
