# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

# Debug builds: lists the ALSA clients and ports to pacmidi.log on the SD card.
option(PACMIDI_DEBUG_LOG "Pac-Midi writes the ALSA clients and ports to a log on the SD card" OFF)

lab_add_plugin(PacMidi VERSION 0.3.0 PacMidi.cpp)
target_link_libraries(PacMidi PRIVATE asound)
if(PACMIDI_DEBUG_LOG)
    target_compile_definitions(PacMidi PRIVATE PACMIDI_DEBUG_LOG)
endif()
