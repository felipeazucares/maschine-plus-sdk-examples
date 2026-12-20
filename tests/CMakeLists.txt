# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

add_executable(common_tests
    common_tests.cpp
    ${vst3sdk_SOURCE_DIR}/public.sdk/source/common/memorystream.cpp)
target_link_libraries(common_tests PRIVATE lab_dsp lab_vst)
add_test(NAME common_tests COMMAND common_tests)

# Pac-Midi's note-to-MIDI mapping: no ALSA, so it builds on every host.
add_executable(pacmidi_tests pacmidi_tests.cpp)
target_include_directories(pacmidi_tests PRIVATE ${PROJECT_SOURCE_DIR}/plugins/pacmidi)
target_compile_features(pacmidi_tests PRIVATE cxx_std_20)
find_package(Threads REQUIRED)
target_link_libraries(pacmidi_tests PRIVATE Threads::Threads)
add_test(NAME pacmidi_tests COMMAND pacmidi_tests)
