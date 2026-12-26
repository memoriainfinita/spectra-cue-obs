#!/bin/sh
# SPDX-License-Identifier: GPL-3.0
# Builds and runs the check of the MIDI output on macOS.
set -e
cd "$(dirname "$0")/../../host"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

c++ -std=c++17 -g -fsanitize=thread -D__MACOSX_CORE__ -include src/mac_prefix.h \
    -Iinclude -Isrc -I../core/include -I../core/third_party -isystem third_party/rtmidi \
    ../tools/midi_check/check.cpp src/real_midi_sender.cpp src/midi_port_match.cpp src/midi_setup_mac.cpp \
    third_party/rtmidi/RtMidi.cpp \
    -framework CoreMIDI -framework CoreAudio -framework CoreFoundation -o "$out/check"
"$out/check"
