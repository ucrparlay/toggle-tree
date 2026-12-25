// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>
#include "macros.h"
#if defined(__linux__)
    #include <sys/mman.h>
#endif

#if defined(__clang__)
    #define TOGGLE_COLD_CC [[clang::preserve_most]]
#else
    #define TOGGLE_COLD_CC
#endif

namespace toggle { namespace internal {

struct Job {
    std::atomic<bool> done;
    Job(): done(false) { }
    virtual void execute() = 0;
};

template <class F>
struct JobImpl : Job {
    static constexpr bool inlined = sizeof(std::remove_reference_t<F>) <= 40 && std::is_nothrow_move_constructible_v<F>;
    using Stored = std::conditional_t<inlined, F, F&>;
    Stored f;
    JobImpl(F&& _f) : f(static_cast<Stored&&>(_f)) { }
    void execute() override { f(); done.store(true, std::memory_order_release); }
};

template <class ST = uint8_t, class DT = uint16_t, DT Capacity = 256>
struct alignas(4096) Deque {
    static_assert(std::is_integral_v<ST> && std::is_unsigned_v<ST>);
    static_assert(std::is_integral_v<DT> && std::is_unsigned_v<DT>);
    static_assert(std::numeric_limits<DT>::digits == 2 * std::numeric_limits<ST>::digits);
    static_assert(Capacity >= 3 && Capacity <= (DT(1) << std::numeric_limits<ST>::digits));
    static_assert(std::atomic<ST>::is_always_lock_free && std::atomic<DT>::is_always_lock_free);

    struct Half { std::atomic<ST> head, tail; };
    union Pos { std::atomic<DT> word; Half half; };

    alignas(4096) Pos pos{0};
    alignas(4096) std::array<std::atomic<Job*>, Capacity> deq;

    Deque() { for (std::atomic<Job*>& x : deq) x.store(nullptr, std::memory_order_relaxed); }
    ~Deque() { }

    static void* operator new[](size_t bytes, std::align_val_t) noexcept {
        #if defined(__linux__)
            void* p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (p == MAP_FAILED) std::abort();
            madvise(p, bytes, MADV_NOHUGEPAGE);
            return p;
        #else
            return ::operator new[](bytes, std::align_val_t{4096});
        #endif
    }
    static void operator delete[](void* p, size_t bytes, std::align_val_t) noexcept {
        #if defined(__linux__)
            munmap(p, bytes);
        #else
            return ::operator delete[](p, bytes, std::align_val_t{4096});
        #endif
    }

    static constexpr int offset = std::numeric_limits<ST>::digits;
    static constexpr DT l = (DT(1) << std::numeric_limits<ST>::digits);
    static constexpr ST physic(ST logic) noexcept { if constexpr (Capacity == (DT(1) << std::numeric_limits<ST>::digits)) { return logic; } else { return logic % Capacity; }}
    static constexpr ST head(DT p) noexcept { return physic(ST(p)); }
    static constexpr ST tail(DT p) noexcept { return physic(ST(p >> offset)); }
    static constexpr ST length(DT p) noexcept { return ST(p >> offset) - ST(p); }

    std::pair<bool, bool> push_bottom(Job* job) noexcept {
        #ifdef TOGGLE_TREE_STD_FALLBACK
            DT p = pos.word.load(std::memory_order_relaxed);
            ST pos_length = length(p);
            if (pos_length == Capacity - 1) return {false, false};
            ST target = (pos_length == 0) ? tail(p) : tail(p - l);
            if (deq[target].load(std::memory_order_relaxed) != nullptr) { return {false, false}; }
            deq[target].store(job, std::memory_order_relaxed);
            pos.word.fetch_add((pos_length == 0) ? 2*l : l, std::memory_order_release);
            return {true, pos_length <= 1};
        #else
            ST pos_head = pos.half.head.load(std::memory_order_relaxed);
            ST pos_tail = pos.half.tail.load(std::memory_order_relaxed);
            ST pos_length = pos_tail - pos_head;
            if (pos_length == Capacity - 1) return {false, false};
            ST target = (pos_length == 0) ? physic(pos_tail) : physic(pos_tail - 1);
            if (deq[target].load(std::memory_order_relaxed) != nullptr) { return {false, false}; }
            deq[target].store(job, std::memory_order_relaxed);
            ST advance = (pos_length == 0) ? 2 : 1;
            pos_tail += advance;
            pos.half.tail.store(pos_tail, std::memory_order_release);
            return {true, pos_length <= 1};
        #endif
    }

    bool pop_bottom() noexcept {
        #ifdef TOGGLE_TREE_STD_FALLBACK
            DT p = pos.word.load(std::memory_order_relaxed);
            if (length(p) <= 1) return false;
            p = pos.word.fetch_sub(l, std::memory_order_relaxed);
            if (length(p) == 1) return false;
            deq[tail(p - 2*l)].store(nullptr, std::memory_order_relaxed);
            return true;
        #else
            ST pos_head = pos.half.head.load(std::memory_order_relaxed);
            ST pos_tail = pos.half.tail.load(std::memory_order_relaxed);
            if (ST(pos_tail - pos_head) <= 1) return false;
            pos_tail -= 1;
            #if defined(__x86_64__) && defined(__SSE4A__)
                pos.half.tail.exchange(pos_tail, std::memory_order_seq_cst);
                pos_head = pos.half.head.load(std::memory_order_relaxed);
            #elif defined(__x86_64__)
                pos.half.tail.store(pos_tail, std::memory_order_release);
                asm volatile("lock orq $0, (%%rsp)" ::: "memory", "cc");
                pos_head = pos.half.head.load(std::memory_order_relaxed);
            #else
                pos.half.tail.store(pos_tail, std::memory_order_seq_cst);
                pos_head = pos.half.head.load(std::memory_order_seq_cst);
            #endif
            if (ST(pos_tail - pos_head) == 0) return false;
            deq[physic(pos_tail - 1)].store(nullptr, std::memory_order_relaxed);
            return true;
        #endif
    }

    std::pair<Job*, bool> pop_top() noexcept {
        #ifdef TOGGLE_TREE_STD_FALLBACK
            DT p = pos.word.load(std::memory_order_relaxed);
            if (length(p) <= 1) return {nullptr, true};
            DT next = DT(((p >> offset) << offset) | ST(ST(p) + 1));
            if (!pos.word.compare_exchange_strong(p, next, std::memory_order_acquire, std::memory_order_relaxed)) return {nullptr, length(p) <= 1};
            Job* job = deq[head(p)].load(std::memory_order_relaxed);
            deq[head(p)].store(nullptr, std::memory_order_relaxed);
            return {job, length(p) == 2};
        #else
            DT p = pos.word.load(std::memory_order_relaxed);
            while (true) {
                if (length(p) <= 1) return {nullptr, true};
                ST old_head = ST(p);
                DT next = DT(((p >> offset) << offset) | ST(ST(p) + 1));
                bool success = pos.word.compare_exchange_strong(p, next, std::memory_order_acquire, std::memory_order_relaxed);
                if (success) break;
                if (ST(p) != old_head) return {nullptr, length(p) <= 1};
            }
            Job* job = deq[head(p)].load(std::memory_order_relaxed);
            deq[head(p)].store(nullptr, std::memory_order_relaxed);
            return {job, length(p) == 2};
        #endif
    }
};

struct Scheduler;
extern inline Scheduler& get_scheduler() noexcept;

struct alignas (4096) Scheduler {
    using DQ = internal::Deque<uint32_t, uint64_t, 1024>;
    uint8_t padding[2048];
    DQ* deques;
    std::vector<std::thread> spawned_threads;
    alignas (128) std::atomic<uint32_t> wait_flag;
    alignas (128) std::atomic<uint64_t> num_awake;
    alignas (128) std::atomic<uint64_t> num_exits;
    alignas (128) std::atomic<bool> finished_flag;
    alignas (128) uint64_t num_threads;
    inline static thread_local uint64_t thread_id = 0;
    inline static thread_local uint64_t dice = UINT64_MAX;
    inline static constinit thread_local DQ* my_deque = nullptr;

    [[gnu::noinline]] uint64_t roll_dice() {
        dice ^= dice << 13; dice ^= dice >> 7; dice ^= dice << 17;
        uint64_t victim = dice % (num_threads - 1);
        return victim + (victim >= thread_id);
    }
    [[gnu::always_inline]] static void go_pause() {
        #if !defined(TOGGLE_TREE_STD_FALLBACK) && defined(__x86_64__)
            __builtin_ia32_pause();
        #endif
        #if !defined(TOGGLE_TREE_STD_FALLBACK) && defined(__aarch64__)
            for (int k = 0; k < 8; k++) { asm volatile("isb"); }
        #endif
    }
    [[gnu::noinline]] void go_nap() { std::this_thread::sleep_for(std::chrono::microseconds(10)); }
    [[gnu::noinline]] void go_sleep() {
        auto epoch = wait_flag.load(std::memory_order_relaxed);
        num_awake.fetch_sub(1, std::memory_order_release);
        std::atomic_wait_explicit(&wait_flag, epoch, std::memory_order_relaxed);
        num_awake.fetch_add(1, std::memory_order_relaxed);
    }
    [[gnu::noinline]] void may_wake_others() {
        if (num_awake.load(std::memory_order_acquire) != num_threads) {
            wait_flag.fetch_add(1, std::memory_order_relaxed);
            std::atomic_notify_all(&wait_flag);
        };
    }
    [[gnu::noinline]] void steal_while_waiting_for(std::atomic<bool>& flag) noexcept {
        for (uint64_t i = 0; !flag.load(std::memory_order_acquire); i++) {
            auto [job, empty] = deques[roll_dice()].pop_top();
            if (!empty) { may_wake_others(); };
            if (job != nullptr) { job->execute(); i = 0; }
            else { go_pause(); }
            if (i == 2560) { i = 0; go_nap(); }
        }
    }
    [[gnu::noinline]] TOGGLE_COLD_CC static void init_cold() noexcept { get_scheduler(); }
    [[gnu::noinline]] TOGGLE_COLD_CC static void wake_cold() noexcept { get_scheduler().may_wake_others(); }
    [[gnu::noinline]] TOGGLE_COLD_CC static void steal_cold(std::atomic<bool>& flag) noexcept { get_scheduler().steal_while_waiting_for(flag); }

    Scheduler(): finished_flag(false) {
        auto env_p = std::getenv("TOGGLE_NUM_WORKERS");
        num_threads = env_p ? uint64_t(std::stoi(env_p)) : uint64_t(std::thread::hardware_concurrency());
        deques = new DQ[num_threads];;
        wait_flag = 0; num_awake = num_threads; num_exits = 0;
        thread_id = 0; dice = UINT64_MAX; my_deque = &deques[0];
        for (uint64_t tid = 1; tid < num_threads; tid++) {
            spawned_threads.emplace_back([&, tid]() {
                thread_id = tid; dice = tid; my_deque = &deques[tid];
                auto start_time = std::chrono::steady_clock::now(); bool had_job = false;
                for (uint64_t i = 0; !finished_flag.load(std::memory_order_relaxed); i++) {
                    auto [job, empty] = deques[roll_dice()].pop_top();
                    if (!empty) { may_wake_others(); };
                    if (job != nullptr) { job->execute(); i = 0; had_job = true; }
                    else { go_pause(); }
                    if (i == 2560) {
                        i = 0;
                        auto now = std::chrono::steady_clock::now();
                        if (had_job) { start_time = now; had_job = false; }
                        if (now - start_time > std::chrono::seconds{3}) {
                            go_sleep();
                            start_time = std::chrono::steady_clock::now();
                        }
                        else go_nap();
                    }
                }
                num_exits.fetch_add(1, std::memory_order_relaxed);
            });
        }
    }
    ~Scheduler() {
        finished_flag.store(true, std::memory_order_relaxed);
        while (num_exits.load(std::memory_order_relaxed) != num_threads - 1) { may_wake_others(); }
        for (uint64_t i = 1; i < num_threads; i++) spawned_threads[i - 1].join();
        delete[] deques;
    }

    template <bool Conservative = false, class LF, class RF>
    static void parallel_do(LF&& lf, RF&& rf) noexcept {
        if (my_deque == nullptr) [[unlikely]] { init_cold(); }
        JobImpl<RF> right_job(std::forward<RF>(rf));
        auto [in_deque, first] = my_deque->push_bottom(&right_job);
        if (first) { wake_cold(); }
        lf();
        if (!in_deque || my_deque->pop_bottom()) { right_job.f(); }
        else if constexpr (Conservative) { while (!right_job.done.load(std::memory_order_acquire)) { go_pause(); } }
        else { steal_cold(right_job.done); }
    }

    template <bool Conservative = false, class F>
    static void parallel_for(uint64_t start, uint64_t end, F&& f, uint64_t granularity, uint64_t is_outer) noexcept {
        if (end - start <= granularity) { for (uint64_t i = start; i < end; i++) { f(i); } return; }
        uint64_t mid = start + (end - start) / 2 + is_outer * (end - start) / 16;
        parallel_do<Conservative>(
            [start, mid, &f, granularity]() { parallel_for<Conservative>(start, mid, f, granularity, 0); },
            [mid,   end, &f, granularity]() { parallel_for<Conservative>(mid,   end, f, granularity, 0); }
        );
    }
};

extern inline Scheduler& internal_get_scheduler() noexcept { static Scheduler scheduler; return scheduler; }
extern inline Scheduler& get_scheduler() noexcept { static thread_local Scheduler* const scheduler = &internal_get_scheduler(); return *scheduler; }

}} // namespace internal & toggle
