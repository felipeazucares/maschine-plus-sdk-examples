# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

lab_add_plugin(PacMidi VERSION 0.3.0 PacMidi.cpp)
target_link_libraries(PacMidi PRIVATE asound)
