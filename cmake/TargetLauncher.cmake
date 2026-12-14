# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

# Makes the programs of a cross build runnable on the build machine: the validator and
# moduleinfotool, which run as build steps, and the tests.
#
# A program built with the Maschine+ SDK asks for the dynamic loader at the path it has on the
# device, which a desktop distribution does not have, so the program does not start by itself.
# The SDK's sysroot holds that loader and the device's libraries. Both the device and an x86-64
# build machine run x86-64 code, so the sysroot's loader can start the program there, and it
# then runs against the same glibc and libstdc++ as on the device.
#
# CMake puts CMAKE_CROSSCOMPILING_EMULATOR in front of every build step and test that names an
# executable target. On another kind of build machine the variable stays empty, and
# LAB_RUN_TARGET_TOOLS turns those steps off. Set the variable yourself to use a real emulator.

if(CMAKE_CROSSCOMPILING AND NOT CMAKE_CROSSCOMPILING_EMULATOR
   AND CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "x86_64" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64"
   AND EXISTS "${CMAKE_SYSROOT}/lib/ld-linux-x86-64.so.2")
    set(CMAKE_CROSSCOMPILING_EMULATOR
        "${CMAKE_SYSROOT}/lib/ld-linux-x86-64.so.2"
        --library-path "${CMAKE_SYSROOT}/lib:${CMAKE_SYSROOT}/usr/lib")
endif()

if(CMAKE_CROSSCOMPILING AND NOT CMAKE_CROSSCOMPILING_EMULATOR)
    set(lab_can_run OFF)
else()
    set(lab_can_run ON)
endif()
option(LAB_RUN_TARGET_TOOLS
    "Run the built validator and moduleinfotool on each plug-in as a build step" ${lab_can_run})
if(NOT LAB_RUN_TARGET_TOOLS)
    message(STATUS "The plug-ins are not validated and get no moduleinfo.json: "
                   "the build machine cannot run the programs it builds")
endif()
