cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" OFF)
option(ENABLE_QT "Use Qt functionality" OFF)

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

if(ENABLE_FRONTEND_API)
  find_package(obs-frontend-api REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
endif()

if(ENABLE_QT)
  find_package(Qt6 COMPONENTS Widgets Core Network)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets Qt6::Network)
  target_compile_options(
    ${CMAKE_PROJECT_NAME}
    PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
  )
  set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
  )
endif()

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE src/plugin-main.cpp src/browser-panel.hpp src/decode_to_ram.cpp src/poc_audio_source.cpp
          src/wasapi_output.cpp src/loopback_probe.cpp src/round6.cpp
)

# FFmpeg from the prebuilt obs-deps already on CMAKE_PREFIX_PATH. OBS loads the
# same DLLs in-process, so nothing new ships. winmm is kept because the clock
# thread calls timeBeginPeriod; libobs already raises the process timer to 1 ms
# in its own DllMain (platform-windows.c:785), so the call is refcounted
# insurance and not the reason the resolution is high. ole32 is COM for the
# device enumerator, avrt is MMCSS.
find_path(FFMPEG_INCLUDE_DIR libavformat/avformat.h REQUIRED)
find_library(AVFORMAT_LIBRARY avformat REQUIRED)
find_library(AVCODEC_LIBRARY avcodec REQUIRED)
find_library(AVUTIL_LIBRARY avutil REQUIRED)
find_library(SWRESAMPLE_LIBRARY swresample REQUIRED)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${FFMPEG_INCLUDE_DIR})
target_link_libraries(
  ${CMAKE_PROJECT_NAME}
  PRIVATE ${AVFORMAT_LIBRARY} ${AVCODEC_LIBRARY} ${AVUTIL_LIBRARY} ${SWRESAMPLE_LIBRARY} winmm ole32
          avrt
)

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})

# Standalone test for the sample-domain logic. No libobs, no FFmpeg: this is the
# part that carries the sample-accuracy claim, so it has to be runnable alone.
add_executable(poc-tests tests/test_loop_reader.cpp)
target_include_directories(poc-tests PRIVATE src)
set_target_properties(poc-tests PROPERTIES CXX_STANDARD 17)

# The device path's sample conversion, alone. One executable per domain, like
# the two above: the header forward-declares its COM interfaces, so this builds
# without windows.h and a quantisation defect is visible without a device.
add_executable(poc-wasapi-tests tests/test_wasapi_format.cpp)
target_include_directories(poc-wasapi-tests PRIVATE src tests)
set_target_properties(poc-wasapi-tests PROPERTIES CXX_STANDARD 17)

add_executable(poc-loopback-tests tests/test_loopback_probe.cpp)
target_include_directories(poc-loopback-tests PRIVATE src tests)
set_target_properties(poc-loopback-tests PROPERTIES CXX_STANDARD 17)

add_executable(poc-producer-tests tests/test_producer.cpp)
target_include_directories(poc-producer-tests PRIVATE src tests)
set_target_properties(poc-producer-tests PROPERTIES CXX_STANDARD 17)

add_executable(poc-transport-tests tests/test_transport.cpp)
target_include_directories(poc-transport-tests PRIVATE src tests)
set_target_properties(poc-transport-tests PROPERTIES CXX_STANDARD 17)

# The two bus mixers of round 6, testable without libobs. F1 is a copy of the
# product's mixer, so what these pin down is the two behaviours the measurement
# is about: a short ring displaces a member, a full one drops its oldest samples.
add_executable(poc-push-mixer-tests tests/test_push_mixer.cpp)
target_include_directories(poc-push-mixer-tests PRIVATE src tests)
set_target_properties(poc-push-mixer-tests PROPERTIES CXX_STANDARD 17)

add_executable(poc-pull-mixer-tests tests/test_pull_mixer.cpp)
target_include_directories(poc-pull-mixer-tests PRIVATE src tests)
set_target_properties(poc-pull-mixer-tests PROPERTIES CXX_STANDARD 17)

# The device path outside OBS, so what an endpoint accepts can be answered
# without a scene collection, a monitoring chain or a plugin load.
add_executable(
  wasapi-manual
  tests/wasapi_manual.cpp src/wasapi_output.cpp src/loopback_probe.cpp src/decode_to_ram.cpp
)
target_include_directories(wasapi-manual PRIVATE src ${FFMPEG_INCLUDE_DIR})
target_link_libraries(
  wasapi-manual
  PRIVATE ${AVFORMAT_LIBRARY} ${AVCODEC_LIBRARY} ${AVUTIL_LIBRARY} ${SWRESAMPLE_LIBRARY} ole32
          avrt
)
set_target_properties(wasapi-manual PROPERTIES CXX_STANDARD 17)

# Decoding needs FFmpeg but still not libobs, so a decoder defect is visible
# without launching OBS at all.
add_executable(poc-decode-tests tests/test_decode_to_ram.cpp src/decode_to_ram.cpp)
target_include_directories(poc-decode-tests PRIVATE src ${FFMPEG_INCLUDE_DIR})
target_link_libraries(
  poc-decode-tests
  PRIVATE ${AVFORMAT_LIBRARY} ${AVCODEC_LIBRARY} ${AVUTIL_LIBRARY} ${SWRESAMPLE_LIBRARY}
)
set_target_properties(poc-decode-tests PROPERTIES CXX_STANDARD 17)
