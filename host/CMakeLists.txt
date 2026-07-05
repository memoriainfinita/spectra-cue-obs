# SPDX-License-Identifier: GPL-3.0
cmake_minimum_required(VERSION 3.28)
project(spectra-host LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../core)

# Reuse the existing spectra-core STATIC library target (core/CMakeLists.txt)
# instead of re-listing its sources, so the two can never drift. Its PUBLIC
# include dirs (core/include, core/third_party) propagate to anything linking it.
add_subdirectory(${CORE_DIR} ${CMAKE_BINARY_DIR}/core-build)

# Test target: no OBS, no Qt. Links spectra-core + host logic sources.
add_executable(spectra-host-tests
    ${CORE_DIR}/third_party/catch2/catch_amalgamated.cpp
    src/channel_pool.cpp
    src/app_settings.cpp
    src/audio_params.cpp
    src/audio_cue.cpp
    tests/test_scaffold.cpp
    tests/test_channel_pool.cpp
    tests/test_app_settings.cpp
    tests/test_audio_params.cpp
    tests/test_audio_cue.cpp
)
target_link_libraries(spectra-host-tests PRIVATE spectra-core)
target_include_directories(spectra-host-tests PRIVATE include tests)
