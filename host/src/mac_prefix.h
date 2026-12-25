// SPDX-License-Identifier: GPL-3.0
// Included ahead of every C++ file of the plugin on macOS (host/CMakeLists.txt).
// Qt 6.8's qyieldcpu.h calls __yield() without the header that declares it, and
// current Clang makes that an error. Only arm64 has that header.
#pragma once
#if defined(__aarch64__)
#include <arm_acle.h>
#endif
