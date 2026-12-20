# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

# Debug builds: lists the ALSA clients and ports to pacmidi.log on the SD card.
option(PACMIDI_DEBUG_LOG "Pac-Midi writes the ALSA clients and ports to a log on the SD card" OFF)

# Each configure, which every Docker build runs, takes the next build number, so that the Version
# knob tells one build from another.
set(build_file "${CMAKE_CURRENT_SOURCE_DIR}/BUILD_NUMBER")
file(READ "${build_file}" build)
string(STRIP "${build}" build)
math(EXPR build "${build} + 1")
file(WRITE "${build_file}" "${build}\n")
lab_add_plugin(PacMidi VERSION 0.4.${build} PacMidi.cpp)
target_link_libraries(PacMidi PRIVATE asound)
if(PACMIDI_DEBUG_LOG)
    target_compile_definitions(PacMidi PRIVATE PACMIDI_DEBUG_LOG)
    find_package(Threads REQUIRED)
    target_link_libraries(PacMidi PRIVATE Threads::Threads)
endif()
