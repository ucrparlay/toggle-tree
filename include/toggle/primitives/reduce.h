// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <type_traits>
#include <utility>
#include "../parallel/parallel.h"

namespace toggle {

template <auto Combine, auto Identity, class F>
std::remove_cv_t<decltype(Identity)> reduce(uint64_t start, uint64_t end, F&& f, uint64_t granularity = 1024) noexcept {
    using T = std::remove_cv_t<decltype(Identity)>;
    if (end - start <= granularity) {
        T aggregate = Identity;
        for (uint64_t i = start; i < end; i++) aggregate = Combine(aggregate, f(i));
        return aggregate;
    }
    uint64_t mid = start + (end - start) / 2;
    T left, right;
    toggle::parallel_do(
        [start, mid, granularity, &left,  &f]() { left  = reduce<Combine, Identity>(start, mid, f, granularity); },
        [mid,   end, granularity, &right, &f]() { right = reduce<Combine, Identity>(mid,   end, f, granularity); }
    );
    return Combine(left, right);
}

} // namespace toggle
