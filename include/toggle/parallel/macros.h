// SPDX-License-Identifier: MIT
#pragma once

#define TOGGLE_TREE

#ifndef TOGGLE_TREE_STD_FALLBACK
    #if !(defined(__x86_64__) || defined(__aarch64__)) || !(defined(__GNUC__) || defined(__clang__)) || !defined(__BYTE_ORDER__) || !(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
        #define TOGGLE_TREE_STD_FALLBACK
    #endif
#endif
