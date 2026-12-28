# SPDX-License-Identifier: GPL-3.0
cmake_minimum_required(VERSION 3.28)
project(spectra-host VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../core)

# Reuse the existing spectra-core STATIC library target (core/CMakeLists.txt)
# instead of re-listing its sources, so the two can never drift. Its PUBLIC
# include dirs (core/include, core/third_party) propagate to anything linking it.
add_subdirectory(${CORE_DIR} ${CMAKE_BINARY_DIR}/core-build)

# FFmpeg from the prebuilt obs-deps: OBS loads the same DLLs in-process, so the
# plugin and the tests must decode with the same libraries the product plays with.
# Not REQUIRED here: the test target has always configured without obs-deps, and
# making it mandatory would break `cmake -S host -B host/build` on a machine that
# only runs the offline suite. Without it, the FFmpeg-backed pieces drop out and
# everything above the decode boundary still builds and runs.
find_path(FFMPEG_INCLUDE_DIR libavformat/avformat.h)
find_library(AVFORMAT_LIBRARY avformat)
find_library(AVCODEC_LIBRARY avcodec)
find_library(AVUTIL_LIBRARY avutil)
find_library(SWRESAMPLE_LIBRARY swresample)
if(FFMPEG_INCLUDE_DIR AND AVFORMAT_LIBRARY AND AVCODEC_LIBRARY AND AVUTIL_LIBRARY AND SWRESAMPLE_LIBRARY)
    set(SPECTRA_HAVE_FFMPEG ON)
    set(SPECTRA_FFMPEG_LIBS ${AVFORMAT_LIBRARY} ${AVCODEC_LIBRARY} ${AVUTIL_LIBRARY} ${SWRESAMPLE_LIBRARY})
else()
    set(SPECTRA_HAVE_FFMPEG OFF)
    message(STATUS "spectra: FFmpeg not found; the decode tests are excluded")
endif()

# Test target: no OBS, no Qt. Links spectra-core + host logic sources.
add_executable(spectra-host-tests
    ${CORE_DIR}/third_party/catch2/catch_amalgamated.cpp
    src/channel_pool.cpp
    src/app_settings.cpp
    src/plugin_manifest.cpp
    src/plugin_registry.cpp
    src/capability_registry.cpp
    src/plugin_event_queue.cpp
    src/client_presence.cpp
    src/store_capability.cpp
    src/obs_capability.cpp
    src/midi_port_match.cpp
    src/midi_capability.cpp
    src/http_capability.cpp
    src/fs_capability.cpp
    src/udp_capability.cpp
    src/tcp_capability.cpp
    src/serial_capability.cpp
    src/process_capability.cpp
    src/lan_addresses.cpp
    src/audio_params.cpp
    src/audio_reader.cpp
    src/prefetch_pool.cpp
    src/cue_voice.cpp
    src/audio_routing.cpp
    src/audio_clock.cpp
    src/audio_playback.cpp
    src/audio_faults.cpp
    src/audio_cue.cpp
    src/media_playback.cpp
    src/envelope.cpp
    src/geometry_params.cpp
    src/corner_pin.cpp
    src/video_cue.cpp
    src/image_cue.cpp
    src/control_cue.cpp
    src/obs_cue.cpp
    src/osc_message.cpp
    src/osc_cue.cpp
    src/http_request.cpp
    src/http_cue.cpp
    src/midi_message.cpp
    src/midi_cue.cpp
    src/midi_parse.cpp
    src/declarations.cpp
    src/declare_capability.cpp
    src/trigger_dispatch.cpp
    src/feedback.cpp
    src/bus_manager.cpp
    src/bridge_http.cpp
    src/bridge_routes.cpp
    src/bridge_commands.cpp
    src/bridge_events.cpp
    src/bridge_snapshot.cpp
    src/media_import.cpp
    src/event_logger.cpp
    tests/test_scaffold.cpp
    tests/test_sample_index.cpp
    tests/test_file_stamp.cpp
    tests/test_fake_audio_source.cpp
    tests/test_audio_reader.cpp
    tests/test_prefetch_pool.cpp
    tests/test_cue_voice.cpp
    tests/test_audio_routing.cpp
    tests/test_audio_clock.cpp
    tests/test_audio_clock_rt.cpp
    tests/test_audio_clock_retire.cpp
    tests/test_audio_clock_grid.cpp
    tests/test_audio_playback.cpp
    tests/test_audio_cue_factory.cpp
    tests/test_member_gain.cpp
    tests/test_audio_faults.cpp
    tests/test_channel_pool.cpp
    tests/test_app_settings.cpp
    tests/test_lan_addresses.cpp
    tests/test_audio_params.cpp
    tests/test_audio_cue.cpp
    tests/test_fade_ramp.cpp
    tests/test_media_playback.cpp
    tests/test_derivation_tap.cpp
    tests/test_envelope.cpp
    tests/test_fadeout.cpp
    tests/test_geometry_params.cpp
    tests/test_corner_pin.cpp
    tests/test_video_cue.cpp
    tests/test_image_cue.cpp
    tests/test_control_cue.cpp
    tests/test_bus_manager.cpp
    tests/test_bundled_show.cpp
    tests/test_bridge_http.cpp
    tests/test_bridge_routes.cpp
    tests/test_bridge_commands.cpp
    tests/test_bridge_events.cpp
    tests/test_bridge_snapshot.cpp
    tests/test_media_import.cpp
    tests/test_event_logger.cpp
    tests/test_obs_cue.cpp
    tests/test_osc_message.cpp
    tests/test_osc_cue.cpp
    tests/test_http_request.cpp
    tests/test_http_cue.cpp
    tests/test_midi_message.cpp
    tests/test_midi_cue.cpp
    tests/test_midi_port_match.cpp
    tests/test_midi_parse.cpp
    tests/test_declarations.cpp
    tests/test_declare_capability.cpp
    tests/test_trigger_dispatch.cpp
    tests/test_feedback_runtime.cpp
    tests/test_plugin_manifest.cpp
    tests/test_plugin_registry.cpp
    tests/test_capability_registry.cpp
    tests/test_plugin_event_queue.cpp
    tests/test_fs_capability.cpp
    tests/test_udp_capability.cpp
    tests/test_tcp_capability.cpp
    tests/test_serial_capability.cpp
    tests/test_process_capability.cpp
    tests/test_client_presence.cpp
    tests/test_store_capability.cpp
    tests/test_obs_capability.cpp
    tests/test_midi_capability.cpp
    tests/test_http_capability.cpp
    tests/test_example_shows.cpp
)
target_link_libraries(spectra-host-tests PRIVATE spectra-core)
# src too, unconditionally: a few tests reach for a header that lives beside the
# implementation (member_gain.h, c1_tap.h before it). Inside the FFmpeg guard
# below, as it was, the target stops compiling at all on a machine without
# obs-deps -- which is exactly what the note at the top of this file promises
# still works.
target_include_directories(spectra-host-tests PRIVATE include tests src)
target_compile_definitions(spectra-host-tests PRIVATE
    SPECTRA_HOST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    SPECTRA_EXAMPLE_SHOWS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../examples/shows")

# Everything that needs a real decoder lives inside this guard, so a machine
# without obs-deps still builds and runs everything above the decode boundary.
if(SPECTRA_HAVE_FFMPEG)
    target_sources(spectra-host-tests PRIVATE
        src/ffmpeg_audio_source.cpp
        src/peaks_service.cpp
        tests/wav_fixtures.cpp
        tests/test_ffmpeg_audio_source.cpp
        tests/test_peaks_service.cpp)
    target_include_directories(spectra-host-tests PRIVATE ${FFMPEG_INCLUDE_DIR})
    target_link_libraries(spectra-host-tests PRIVATE ${SPECTRA_FFMPEG_LIBS})
    target_compile_definitions(spectra-host-tests PRIVATE SPECTRA_HAVE_FFMPEG=1)
endif()

# Generator for the committed example shows (examples/shows). Core only: no OBS,
# no Qt. Run by hand after changing the show content or the file format, then
# commit its output.
add_executable(spectra-make-example-shows tools/make_example_shows.cpp)
target_link_libraries(spectra-make-example-shows PRIVATE spectra-core)
target_include_directories(spectra-make-example-shows PRIVATE include)
if(MSVC)
    # The Spanish names are UTF-8 in the source and have to reach the file as such.
    target_compile_options(spectra-make-example-shows PRIVATE /utf-8)
endif()

# Plugin target: links libobs + Qt. Built via the obs-plugintemplate flow,
# not required for the test target above.
option(BUILD_SPECTRA_PLUGIN "Build the OBS plugin target" OFF)
if(BUILD_SPECTRA_PLUGIN)
    find_package(libobs REQUIRED)
    find_package(obs-frontend-api REQUIRED)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Core Gui Network)
    if(APPLE AND TARGET WrapOpenGL::WrapOpenGL)
        # Qt 6.8 asks everything that uses it to link AGL, which the macOS 26 SDK
        # dropped. Nothing here calls it.
        get_target_property(_gl_libs WrapOpenGL::WrapOpenGL INTERFACE_LINK_LIBRARIES)
        list(FILTER _gl_libs EXCLUDE REGEX "AGL")
        set_target_properties(WrapOpenGL::WrapOpenGL PROPERTIES INTERFACE_LINK_LIBRARIES "${_gl_libs}")
    endif()

    # PLUGIN_NAME / PLUGIN_VERSION for obs_log and the locale, generated from the
    # obs-plugintemplate plugin-support.c.in (extern const char*, not macros).
    configure_file(src/plugin-support.c.in
        ${CMAKE_CURRENT_BINARY_DIR}/plugin-support.c @ONLY)

    add_library(spectra-cue-obs MODULE
        src/plugin_main.cpp
        src/bridge_server.cpp
        src/bridge_server.h                         # Q_OBJECT: needs AUTOMOC
        src/browser-panel.hpp                       # Q_OBJECT: needs AUTOMOC
        ${CMAKE_CURRENT_BINARY_DIR}/plugin-support.c
        src/real_obs_backend.cpp
        src/real_osc_sender.cpp
        src/real_trigger_input.cpp
        src/real_midi_sender.cpp
        src/real_http_sender.cpp
        src/real_udp_socket.cpp
        src/real_udp_socket.h            # Q_OBJECT: needs AUTOMOC
        src/real_tcp_connection.cpp
        src/real_tcp_connection.h        # Q_OBJECT: needs AUTOMOC
        src/real_child_process.cpp
        src/real_child_process.h         # Q_OBJECT: needs AUTOMOC
        src/child_guard.h
        $<IF:$<BOOL:${WIN32}>,src/child_guard_win.cpp,src/child_guard_posix.cpp>
        src/real_serial_port.cpp
        src/real_serial_port.h           # Q_OBJECT: needs AUTOMOC
        src/serial_device.h
        $<IF:$<BOOL:${WIN32}>,src/serial_device_win.cpp,src/serial_device_posix.cpp>
        $<$<BOOL:${APPLE}>:src/serial_ports_mac.cpp>
        $<$<BOOL:${APPLE}>:src/midi_setup_mac.cpp>
        $<$<BOOL:${WIN32}>:src/midi_setup_win.cpp>
        third_party/rtmidi/RtMidi.cpp
        src/channel_pool.cpp
        src/audio_params.cpp
        src/audio_cue.cpp
        src/media_playback.cpp
        src/envelope.cpp
        src/geometry_params.cpp
        src/corner_pin.cpp
        src/video_cue.cpp
        src/image_cue.cpp
        src/control_cue.cpp
        src/obs_cue.cpp
        src/osc_message.cpp
        src/osc_cue.cpp
        src/http_request.cpp
        src/http_cue.cpp
        src/midi_message.cpp
        src/midi_cue.cpp
        src/midi_parse.cpp
        src/declarations.cpp
        src/declare_capability.cpp
        src/trigger_dispatch.cpp
        src/feedback.cpp
        src/bus_manager.cpp
        src/app_settings.cpp
        src/plugin_manifest.cpp
        src/plugin_registry.cpp
        src/capability_registry.cpp
        src/plugin_event_queue.cpp
        src/client_presence.cpp
        src/store_capability.cpp
        src/obs_capability.cpp
        src/midi_port_match.cpp
        src/midi_capability.cpp
        src/http_capability.cpp
        src/fs_capability.cpp
        src/udp_capability.cpp
        src/tcp_capability.cpp
        src/serial_capability.cpp
        src/process_capability.cpp
        src/lan_addresses.cpp
        src/bridge_http.cpp
        src/bridge_routes.cpp
        src/bridge_commands.cpp
        src/bridge_events.cpp
        src/bridge_snapshot.cpp
        src/media_import.cpp
        src/event_logger.cpp
        src/ffmpeg_audio_source.cpp
        src/audio_reader.cpp
        src/prefetch_pool.cpp
        src/cue_voice.cpp
        src/audio_routing.cpp
        src/audio_clock.cpp
        src/audio_playback.cpp
        src/audio_faults.cpp
        src/peaks_service.cpp
        src/obs_source_sink.cpp
    )
    # The plugin decodes cue audio itself, so FFmpeg is a real requirement here
    # even though the offline suite can do without it.
    if(NOT SPECTRA_HAVE_FFMPEG)
        message(FATAL_ERROR "spectra: the plugin needs avformat, avcodec, avutil and swresample from obs-deps; pass CMAKE_PREFIX_PATH")
    endif()

    # spectra-core comes from the add_subdirectory at the top of this file.
    target_include_directories(spectra-cue-obs PRIVATE include src ${FFMPEG_INCLUDE_DIR})
    target_link_libraries(spectra-cue-obs PRIVATE spectra-core OBS::libobs OBS::obs-frontend-api Qt6::Widgets Qt6::Core Qt6::Gui Qt6::Network ${SPECTRA_FFMPEG_LIBS})
    target_include_directories(spectra-cue-obs PRIVATE third_party/rtmidi)
    if(WIN32)
        target_compile_definitions(spectra-cue-obs PRIVATE __WINDOWS_MM__)
        target_link_libraries(spectra-cue-obs PRIVATE setupapi winmm cfgmgr32)
        # The name of the pdb instead of its path on the machine that built it.
        target_link_options(spectra-cue-obs PRIVATE "/PDBALTPATH:%_PDB%")
    elseif(APPLE)
        target_compile_definitions(spectra-cue-obs PRIVATE __MACOSX_CORE__)
        target_compile_options(spectra-cue-obs PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/src/mac_prefix.h\">")
        target_link_libraries(spectra-cue-obs PRIVATE
            "-framework CoreMIDI" "-framework CoreAudio" "-framework CoreFoundation" "-framework IOKit")
        # OBS loads <name>.plugin and reads its data from Contents/Resources.
        set_target_properties(spectra-cue-obs PROPERTIES
            BUNDLE TRUE
            BUNDLE_EXTENSION plugin
            MACOSX_BUNDLE_GUI_IDENTIFIER io.github.memoriainfinita.spectra-cue-obs
            MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
            MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
            XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER io.github.memoriainfinita.spectra-cue-obs
            # Qt, FFmpeg and libobs are the ones inside OBS. Without this the
            # binary carries the paths of poc/.deps and can load a second Qt.
            BUILD_WITH_INSTALL_RPATH TRUE
            INSTALL_RPATH "@executable_path/../Frameworks")
        add_custom_command(TARGET spectra-cue-obs POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                ${CMAKE_CURRENT_SOURCE_DIR}/data
                $<TARGET_BUNDLE_CONTENT_DIR:spectra-cue-obs>/Resources)
    endif()
    set_target_properties(spectra-cue-obs PROPERTIES AUTOMOC ON)
endif()
