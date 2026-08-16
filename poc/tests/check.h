// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdio>
#include <cstdlib>

// Assertions that survive the build type.
//
// <cassert> is compiled out by NDEBUG, which RelWithDebInfo defines. The first
// version of these tests used assert() and printed seven "ok" lines while
// checking nothing at all -- a decoder returning zero samples passed. Caught
// only because one test printed the value it had just claimed was non-empty.
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

#define CHECK_EQ(got, want)                                                       \
    do {                                                                          \
        const auto _g = (got);                                                    \
        const auto _w = (want);                                                   \
        if (!(_g == _w)) {                                                        \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s (got %lld, want %lld)\n",  \
                         __FILE__, __LINE__, #got, #want,                         \
                         static_cast<long long>(_g), static_cast<long long>(_w)); \
            std::exit(1);                                                         \
        }                                                                         \
    } while (0)
