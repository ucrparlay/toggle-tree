// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <utility>
#if defined(TOGGLE_TREE_USE_PARLAY)
    #include <parlay/parallel.h>
#else
    #include "scheduler.h"
#endif

namespace toggle {

#if defined(TOGGLE_TREE_USE_PARLAY)
    using parlay::num_workers;
    using parlay::worker_id;
    using parlay::parallel_for;
    using parlay::parallel_do;
    template <bool Conservative, class F>
    inline void parallel_for(uint64_t start, uint64_t end, F&& f, uint64_t granularity) {
        parlay::parallel_for(start, end, std::forward<F>(f), long(granularity), Conservative);
    }
    template <bool Conservative, class LF, class RF>
    inline void parallel_do(LF&& lf, RF&& rf) {
        parlay::parallel_do(std::forward<LF>(lf), std::forward<RF>(rf), Conservative);
    }
#else
    inline uint64_t num_workers() noexcept { return internal::get_scheduler().num_threads; }
    inline uint64_t worker_id() noexcept { return internal::Scheduler::thread_id; }
    template <bool Conservative = false, class F>
    inline void parallel_for(uint64_t start, uint64_t end, F&& f, uint64_t granularity) noexcept {
        internal::get_scheduler().parallel_for<Conservative>(start, end, f, granularity, 1);
    }
    template <bool Conservative = false, class LF, class RF>
    inline void parallel_do(LF&& lf, RF&& rf) noexcept {
        internal::Scheduler::parallel_do<Conservative>(std::forward<LF>(lf), std::forward<RF>(rf));
    }
#endif

} // namespace toggle
