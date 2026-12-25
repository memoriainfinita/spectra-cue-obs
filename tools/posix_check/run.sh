#!/bin/sh
# SPDX-License-Identifier: GPL-3.0
# Builds and runs the check of the POSIX host code, on macOS or Linux.
set -e
cd "$(dirname "$0")/../../host"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
extra=
[ "$(uname)" = Darwin ] && extra="src/serial_ports_mac.cpp -framework IOKit -framework CoreFoundation"
c++ -std=c++17 -Wall -Wextra -Werror -pthread -Iinclude -Isrc ../tools/posix_check/check.cpp \
    src/serial_device_posix.cpp src/child_guard_posix.cpp $extra -o "$out/check"
"$out/check"
