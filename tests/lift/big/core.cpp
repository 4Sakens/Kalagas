// The second library: looked up by name, throws across the border, and keeps its own thread-local data.
#include <atomic>
#include <stdexcept>
#include <vector>
static thread_local int calls = 100;
static thread_local std::vector<int> seen;
std::atomic<long> core_total{0};
extern "C" __attribute__((visibility("default"))) int core_version = 7;
extern "C" __attribute__((visibility("default"))) int core_add(int v) {
    if (v < 0) throw std::out_of_range("negative");
    seen.push_back(v);
    core_total += v;
    return ++calls + (int)seen.size();
}
extern "C" __attribute__((visibility("default"))) long core_sum() { return core_total; }
