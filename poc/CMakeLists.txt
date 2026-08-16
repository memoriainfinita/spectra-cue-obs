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
)

# FFmpeg from the prebuilt obs-deps already on CMAKE_PREFIX_PATH. OBS loads the
# same DLLs in-process, so nothing new ships. winmm is for the timer resolution
# the clock thread raises: a block is 21.3 ms and the default scheduler
# granularity is ~15.6 ms.
find_path(FFMPEG_INCLUDE_DIR libavformat/avformat.h REQUIRED)
find_library(AVFORMAT_LIBRARY avformat REQUIRED)
find_library(AVCODEC_LIBRARY avcodec REQUIRED)
find_library(AVUTIL_LIBRARY avutil REQUIRED)
find_library(SWRESAMPLE_LIBRARY swresample REQUIRED)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${FFMPEG_INCLUDE_DIR})
target_link_libraries(
  ${CMAKE_PROJECT_NAME}
  PRIVATE ${AVFORMAT_LIBRARY} ${AVCODEC_LIBRARY} ${AVUTIL_LIBRARY} ${SWRESAMPLE_LIBRARY} winmm
)

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})

# Standalone test for the sample-domain logic. No libobs, no FFmpeg: this is the
# part that carries the sample-accuracy claim, so it has to be runnable alone.
add_executable(poc-tests tests/test_loop_reader.cpp)
target_include_directories(poc-tests PRIVATE src)
set_target_properties(poc-tests PROPERTIES CXX_STANDARD 17)

# Decoding needs FFmpeg but still not libobs, so a decoder defect is visible
# without launching OBS at all.
add_executable(poc-decode-tests tests/test_decode_to_ram.cpp src/decode_to_ram.cpp)
target_include_directories(poc-decode-tests PRIVATE src ${FFMPEG_INCLUDE_DIR})
target_link_libraries(
  poc-decode-tests
  PRIVATE ${AVFORMAT_LIBRARY} ${AVCODEC_LIBRARY} ${AVUTIL_LIBRARY} ${SWRESAMPLE_LIBRARY}
)
set_target_properties(poc-decode-tests PROPERTIES CXX_STANDARD 17)
