#include <toggle/toggle.h>

template <class F>
void parfor(uint64_t start, uint64_t end, F&& f, uint64_t granularity) noexcept {
    if (end - start <= granularity) { for (uint64_t i = start; i < end; i++) { f(i); } return; }
    uint64_t mid = start + (end - start) / 2;
    toggle::parallel_do(
        [start, mid, granularity, &f]() { parfor(start, mid, f, granularity); },
        [mid,   end, granularity, &f]() { parfor(mid,   end, f, granularity); }
    );
}

int main(int argc, char** argv) {
    const uint64_t n = (argc >= 2) ? std::atoll(argv[1]) : 1000000000;
    const uint32_t num_rounds = (argc >= 3) ? std::atoi(argv[2]) : 5;
    const uint64_t P = toggle::num_workers();
    if (n == 0 || num_rounds == 0) { std::cout << "Error: requires n >= 1 and rounds >= 1\n"; return 1; }

    std::cout << "==================================================================\n";
    std::cout << "Threads: " << P << "  n: " << n << "  Rounds: " << num_rounds << "\n";
    toggle::Timer t; double ttt = 0;

    for (uint32_t round = 0; round <= num_rounds; round++) {
        t.start();
        parfor(0, n, [&](uint64_t i) {
            uint32_t y = uint32_t(i) * 1000000007u;
            asm volatile("" : "+r"(y));
        }, 1);
        double tt = t.stop();
        if (round == 0) { std::cout << "    Warmup: " << tt << "\n"; }
        else { ttt += tt; std::cout << "    Round " << round << " time = " << tt << " sec\n"; }
        if (round == num_rounds) {
            std::cout << "Running time = " << ttt / num_rounds << " sec\n";
        }
    }
    return 0;
}
