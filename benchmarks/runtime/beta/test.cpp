#include <toggle/toggle.h>
#include <cmath>

template <class F>
void parfor(uint64_t start, uint64_t end, F&& f, uint64_t granularity) noexcept {
    if (end - start <= granularity) { for (uint64_t i = start; i < end; i++) { f(i); } return; }
    uint64_t mid = start + (end - start) / 2;
    toggle::parallel_do(
        [start, mid, granularity, &f]() { parfor(start, mid, f, granularity); },
        [mid,   end, granularity, &f]() { parfor(mid,   end, f, granularity); }
    );
}

constexpr uint64_t LEAF_WORK = 1000;

inline void multiply(uint64_t g) noexcept {
    uint32_t x = 1;
    for (uint64_t i = 0; i < g; i++) { x *= 1000000007u; asm volatile("" : "+r"(x)); }
}

int main(int argc, char** argv) {
    const uint64_t k = (argc >= 2) ? std::atoll(argv[1]) : 10000;
    const uint32_t num_rounds = (argc >= 3) ? std::atoi(argv[2]) : 5;
    const uint64_t P = toggle::num_workers();
    if (k == 0 || num_rounds == 0 || P < 2) { std::cout << "Error: requires k >= 1, rounds >= 1 and at least 2 workers\n"; return 1; }

    std::cout << "==================================================================\n";
    std::cout << "Threads: " << P << "  Syncs: " << k << "  Rounds: " << num_rounds << "\n";
    toggle::Timer t; double ttt = 0;

    for (uint32_t round = 0; round <= num_rounds; round++) {
        t.start();
        for (uint64_t i = 0; i < k; i++) {
            parfor(0, P, [&](uint64_t) { multiply(LEAF_WORK); }, 1);
        }
        double tt = t.stop();
        if (round == 0) { std::cout << "    Warmup: " << tt << "\n"; }
        else { ttt += tt; std::cout << "    Round " << round << " time = " << tt << " sec\n"; }
        if (round == num_rounds) {
            std::cout << "Running time = " << ttt / num_rounds << " sec\n";
        }
    }
    return 0;
}
