#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

# Loads the SDK environment and runs the given command in it. Without a command it configures,
# builds and tests the project in /src with the preset maschine-plus, in build/docker: a build
# folder of its own, because CMake ties a build folder to the paths of the machine that made it.
set -e
. /opt/maschine-plus-sdk/environment-setup-*

# The container runs as root, and /src belongs to the user outside it, so git refuses the
# repositories in /src (the VST3 SDK that FetchContent clones there too) as owned by someone
# else. This marks every directory as safe, for whichever git runs.
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0='*'

if [ $# -gt 0 ]; then
    exec "$@"
fi

# A folder that Docker doesn't share with its virtual machine is empty in the container
if [ ! -f CMakePresets.json ]; then
    echo "/src has no CMakePresets.json: share the project's folder with Docker's virtual machine" >&2
    exit 1
fi

# On ARM64 the x86-64 programs that the build runs (the validator, moduleinfotool, the tests)
# run in QEMU, which takes the dynamic loader and the libraries from the SDK's sysroot. The SDK
# compiles for the device's processor (Goldmont), whose instructions QEMU's default processor
# lacks: -cpu max has them.
emulator=
if [ "$(uname -m)" != x86_64 ]; then
    emulator="-DCMAKE_CROSSCOMPILING_EMULATOR=qemu-x86_64;-cpu;max;-L;$OECORE_TARGET_SYSROOT"
fi
# The VST3 SDK: the copy in the image when it has the tag that cmake/Vst3Sdk.cmake asks for. Otherwise, after a
# change of GIT_TAG and before the image is built again, FetchContent clones it into the build folder.
wanted=$(sed -n 's/^[[:space:]]*GIT_TAG[[:space:]]\{1,\}\([^[:space:]]*\).*/\1/p' cmake/Vst3Sdk.cmake)
have=$(cat /opt/vst3sdk.tag 2>/dev/null || true)
if [ -n "$wanted" ] && [ "$wanted" = "$have" ]; then
    vst3sdk=-DFETCHCONTENT_SOURCE_DIR_VST3SDK=/opt/vst3sdk
else
    echo "The image has the VST3 SDK ${have:-(none)}, the project asks for $wanted: cloning it into the build" \
         "folder. Build the image again to use the image's copy." >&2
    vst3sdk=-UFETCHCONTENT_SOURCE_DIR_VST3SDK
fi
cmake --preset maschine-plus -B build/docker ${emulator:+"$emulator"} "$vst3sdk"
cmake --build build/docker
ctest --test-dir build/docker --output-on-failure
