cmake_minimum_required(VERSION 3.28)
project(spectra-core VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(spectra-core STATIC
  src/cue_number.cpp
  src/timeline.cpp
  src/curve.cpp
  src/show.cpp
  src/engine.cpp
  src/sequence.cpp
  src/commands.cpp
  src/show_io.cpp
  src/engine_thread.cpp
)
target_include_directories(spectra-core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)
target_compile_features(spectra-core PUBLIC cxx_std_17)

enable_testing()
add_executable(spectra-core-tests
  third_party/catch2/catch_amalgamated.cpp
  tests/test_scaffold.cpp
  tests/test_cue_number.cpp
  tests/test_timeline.cpp
  tests/test_events.cpp
  tests/test_cue_type.cpp
  tests/test_cue.cpp
  tests/test_engine_instances.cpp
  tests/test_go.cpp
  tests/test_sequencer.cpp
  tests/test_groups.cpp
  tests/test_remove_descendants.cpp
  tests/test_plural_commands.cpp
  tests/test_fades.cpp
  tests/test_transport.cpp
  tests/test_seek.cpp
  tests/test_robustness.cpp
  tests/test_live_edit.cpp
  tests/test_undo.cpp
  tests/test_show_json.cpp
  tests/test_load_show.cpp
  tests/test_show_files.cpp
  tests/test_engine_thread.cpp
  tests/test_marshaling.cpp
  tests/test_instance_update.cpp
  tests/test_dirty.cpp
  tests/test_bus_commands.cpp
  tests/test_show_v2.cpp
  tests/test_modified.cpp
  tests/test_action_buttons.cpp
  tests/test_list_commands.cpp
  tests/test_set_commands.cpp
  tests/test_choke.cpp
  tests/test_corner_pin.cpp
  tests/test_osc_destination.cpp
  tests/test_midi_destination.cpp
  tests/test_http_destination.cpp
  tests/test_feedback.cpp
  tests/test_trigger.cpp
)
target_link_libraries(spectra-core-tests PRIVATE spectra-core)
target_include_directories(spectra-core-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
add_test(NAME spectra-core-tests COMMAND spectra-core-tests)
