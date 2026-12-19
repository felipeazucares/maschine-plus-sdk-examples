# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

cmake_minimum_required(VERSION 3.25)
project(MaschinePlusSdkExample VERSION 1.0.0 LANGUAGES CXX)

option(LAB_BUILD_TOOLS "Build the offline render host (tools/vst3render)" ON)
option(LAB_BUILD_TESTS "Build the tests of the common code" ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(TargetLauncher)
include(Vst3Sdk)
include(AddPlugin)

add_subdirectory(common)
add_subdirectory(plugins/zacken)
add_subdirectory(plugins/spur)
# Pac-Midi talks to ALSA, which only Linux has.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_subdirectory(plugins/pacmidi)
endif()

if(LAB_BUILD_TOOLS)
    add_subdirectory(tools/vst3render)
endif()
if(LAB_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
