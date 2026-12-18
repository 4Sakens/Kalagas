// What big games lean on. Built as ARM64 and lifted, and built directly; both must print the same.
#include <atomic>
#include <condition_variable>
#include <csetjmp>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <dlfcn.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <unistd.h>

extern "C" int core_add(int);
extern "C" long core_sum();
extern "C" int core_version;
static char *text;
static void say(const char *f, ...) { va_list a; va_start(a, f); text += vsprintf(text, f, a); va_end(a); }

// ---- exceptions ----
static int alive;
struct Noisy { int n; Noisy(int n) : n(n) { alive++; } ~Noisy() { alive--; say("~%d ", n); } };
struct Base { virtual ~Base() {} virtual int id() { return 1; } };
struct Derived : Base { int id() override { return 2; } };
__attribute__((noinline)) static int deep(int n) { Noisy x(n); if (n == 0) throw Derived(); return deep(n - 1) + x.n; }
__attribute__((noinline)) static double in_floats(double a) { double b = a * 3.5; try { deep(1); } catch (Base &) { b += a; } return b; }
__attribute__((noinline)) static int recursive(int n) { // the same function has many frames; only one may catch
    try { if (n == 0) throw n; return recursive(n - 1) + 1; } catch (int v) { if (n < 3) throw v + 1; return v * 1000; }
}
static void quiet() noexcept {}
static void exceptions() {
    try { deep(3); } catch (Base &b) { say("caught %d alive %d\n", b.id(), alive); }
    try { try { throw std::runtime_error("inner"); } catch (std::exception &e) { say("%s ", e.what()); throw; } }
    catch (std::runtime_error &e) { say("again %s\n", e.what()); }
    say("recursive %d\n", recursive(6));
    say("floats %.3f\n", in_floats(2.25));
    try { std::vector<int> v(3); v.at(9) = 1; } catch (std::out_of_range &) { say("range\n"); }
    try { std::stoi("pear"); } catch (std::invalid_argument &) { say("stoi\n"); }
    try { std::function<void()> f; f(); } catch (std::bad_function_call &) { say("function\n"); }
    try { core_add(-1); } catch (...) { say("from the other library\n"); }
    long n = 0;
    for (int i = 0; i < 3000; i++) try { if (i % 3) throw i; n += 1; } catch (int v) { n += v; }
    say("many %ld\n", n);
    quiet();
}
// ---- setjmp ----
static jmp_buf there;
__attribute__((noinline)) static void jump(int n) { if (n) jump(n - 1); else longjmp(there, 42); }
static void jumps() {
    volatile int tries = 0;
    int v = setjmp(there);
    tries = tries + 1;
    if (tries < 4) jump(tries);
    say("setjmp %d tries %d\n", v, (int)tries);
    if (setjmp(there) == 0) longjmp(there, 0);
    else say("same function\n");
}
// ---- threads ----
static void threads() {
    std::mutex m;
    std::recursive_mutex rm;
    long count = 0;
    std::atomic<long> atomic{0};
    std::vector<std::thread> all;
    for (int t = 0; t < 4; t++) all.emplace_back([&, t] {
        for (int i = 0; i < 20000; i++) {
            atomic.fetch_add(t);
            std::lock_guard<std::mutex> l(m);
            count++;
        }
        std::lock_guard<std::recursive_mutex> a(rm), b(rm);
        count += 0;
        for (int i = 0; i < 50; i++) core_add(i);
    });
    for (auto &t : all) t.join();
    say("count %ld atomic %ld core %ld\n", count, atomic.load(), core_sum());

    std::deque<int> queue;
    std::condition_variable cv;
    bool end = false;
    long sum = 0;
    std::thread consumer([&] {
        for (;;) {
            std::unique_lock<std::mutex> l(m);
            cv.wait(l, [&] { return end || !queue.empty(); });
            if (queue.empty()) return;
            sum += queue.front();
            queue.pop_front();
        }
    });
    for (int i = 1; i <= 2000; i++) { { std::lock_guard<std::mutex> l(m); queue.push_back(i); } cv.notify_one(); }
    { std::lock_guard<std::mutex> l(m); end = true; }
    cv.notify_all();
    consumer.join();
    say("queue %ld\n", sum);

    auto bad = std::async(std::launch::async, []() -> int { throw std::runtime_error("in a thread"); });
    try { bad.get(); } catch (std::exception &e) { say("future: %s\n", e.what()); }
    { std::unique_lock<std::mutex> l(m); say("timeout %d\n", cv.wait_for(l, std::chrono::milliseconds(20)) == std::cv_status::timeout); }
    static std::once_flag once;
    int ran = 0;
    try { std::call_once(once, [&] { ran++; throw 1; }); } catch (int) {}
    std::call_once(once, [&] { ran++; });
    std::call_once(once, [&] { ran++; });
    say("once %d\n", ran);

    static __thread int mine = 5;
    static pthread_key_t key;
    static std::atomic<int> freed{0};
    pthread_key_create(&key, [](void *p) { freed += (int)(long)p; });
    pthread_t t[3];
    for (long i = 0; i < 3; i++) pthread_create(&t[i], 0, [](void *p) -> void * { mine += (int)(long)p; pthread_setspecific(key, (void *)((long)p + 1)); Noisy *none = 0; (void)none; pthread_exit((void *)(long)mine); }, (void *)i);
    long results = 0;
    for (auto &x : t) { void *r; pthread_join(x, &r); results = results * 10 + (long)r; }
    say("exit %ld freed %d mine %d\n", results, freed.load(), mine);

    pthread_rwlock_t rw;
    pthread_rwlock_init(&rw, 0);
    long value = 0, torn = 0;
    std::vector<std::thread> rws;
    for (int i = 0; i < 4; i++) rws.emplace_back([&, i] {
        for (int k = 0; k < 2000; k++)
            if (i == 0) { pthread_rwlock_wrlock(&rw); value++; value++; pthread_rwlock_unlock(&rw); }
            else { pthread_rwlock_rdlock(&rw); if (value & 1) __atomic_add_fetch(&torn, 1, __ATOMIC_SEQ_CST); pthread_rwlock_unlock(&rw); }
    });
    for (auto &x : rws) x.join();
    say("rw %ld torn %ld\n", value, torn);
}
// ---- stopping the world, as garbage collectors do ----
#ifdef __aarch64__
struct Action { int flags; void (*handler)(int, siginfo_t *, void *); unsigned long mask; void *restorer; }; // Android's layout
extern "C" int android_sigaction(int, const Action *, Action *) __asm__("sigaction");
#define SET android_sigaction
#define MASK mask
#define ACTION(h) Action a = {SA_SIGINFO, h, 0, 0}
#else
#define ACTION(h) struct sigaction a = {}; a.sa_flags = SA_SIGINFO | SA_RESTART; a.sa_sigaction = h
#define SET sigaction
#define MASK sa_mask
#endif
static sem_t stopped;
static std::atomic<int> world{0}, resumed{0};
static void restart(int, siginfo_t *, void *) {}
static void stop(int, siginfo_t *, void *) {
    int now = world;
    sigset_t wait;
    sigfillset(&wait);
    sigdelset(&wait, SIGXCPU);
    sem_post(&stopped);
    while (world == now) sigsuspend(&wait);
    resumed++;
}
static void collector() {
    sem_init(&stopped, 0, 0);
    { ACTION(stop); sigaddset((sigset_t *)&a.MASK, SIGXCPU); SET(SIGPWR, &a, 0); }
    { ACTION(restart); SET(SIGXCPU, &a, 0); }
    std::atomic<bool> end{false};
    long work[3] = {0, 0, 0};
    std::mutex m;
    std::condition_variable cv;
    std::vector<std::thread> t;
    t.emplace_back([&] { while (!end) { work[0]++; std::string s(100, 'x'); if (s.size() != 100) work[0] = -1; } }); // busy
    t.emplace_back([&] { std::unique_lock<std::mutex> l(m); cv.wait(l, [&] { return end.load(); }); work[1]++; });      // asleep
    t.emplace_back([&] { while (!end) { usleep(1000); work[2]++; } });                                                 // napping
    int moved = 0;
    for (int round = 0; round < 10; round++) {
        usleep(3000);
        for (auto &x : t) pthread_kill(x.native_handle(), SIGPWR);
        for (size_t i = 0; i < t.size(); i++) while (sem_wait(&stopped)) {}
        long before = __atomic_load_n(&work[0], __ATOMIC_SEQ_CST);
        usleep(2000);
        moved += before != __atomic_load_n(&work[0], __ATOMIC_SEQ_CST);
        world++;
        for (auto &x : t) pthread_kill(x.native_handle(), SIGXCPU);
        while (resumed < (round + 1) * 3) usleep(100);
    }
    { std::lock_guard<std::mutex> l(m); end = true; }
    cv.notify_all();
    for (auto &x : t) x.join();
    say("collector: moved while stopped %d, worked %d %ld %d\n", moved, work[0] > 0, work[1], work[2] > 0);
}

extern "C" __attribute__((visibility("default"))) void run(char *out) {
    text = out;
    exceptions();
    jumps();
#ifndef NO_THREADS
    if (getenv("ONE_THREAD")) return;
    threads();
    collector();
#endif
    void *lib = dlopen(
#ifdef __aarch64__
        "/data/app/lib/arm64/libcore.so"
#else
        0
#endif
        , RTLD_NOW);
    auto f = (long (*)())dlsym(lib, "core_sum");
    say("dlsym %d version %d missing %d\n", f && f() == core_sum(), core_version, dlsym(lib, "nope") == 0);
}
