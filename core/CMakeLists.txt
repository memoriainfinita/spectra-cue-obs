cmake_minimum_required(VERSION 3.28)
project(spectra-core VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Library sources are appended by later tasks.
set(SPECTRA_CORE_SOURCES "")

# Header-only until the first .cpp lands; INTERFACE would force a later edit,
# so use STATIC with a placeholder translation unit from task 2 onward.
add_library(spectra-core INTERFACE)
target_include_directories(spectra-core INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)
target_compile_features(spectra-core INTERFACE cxx_std_17)

enable_testing()
add_executable(spectra-core-tests
  third_party/catch2/catch_amalgamated.cpp
  tests/test_scaffold.cpp
)
target_link_libraries(spectra-core-tests PRIVATE spectra-core)
target_include_directories(spectra-core-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
add_test(NAME spectra-core-tests COMMAND spectra-core-tests)
