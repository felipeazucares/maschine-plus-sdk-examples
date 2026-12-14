# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

# A Linux build machine with the Maschine+ SDK, for building on Linux, Windows and macOS.
#
# Put the SDK installer for the machine's processor next to this file, then, from the
# repository's top directory:
#
#     docker build -t maschine-plus-sdk docker
#     docker run --rm -v "$PWD":/src maschine-plus-sdk
#
# The image installs the installer that matches its own processor: x86_64 on an x86-64
# machine, aarch64 on an ARM64 one, such as a Mac with Apple silicon. On ARM64 it adds QEMU,
# which runs the x86-64 validator and tests that the build produces.

FROM ubuntu:22.04

# The processor comes from the image itself (uname -m), not from TARGETARCH, which only the
# BuildKit builder sets.
RUN apt-get update \
 && apt-get install -y --no-install-recommends ca-certificates file git python3 python3-numpy xz-utils \
    $([ "$(uname -m)" = x86_64 ] || echo qemu-user) \
 && rm -rf /var/lib/apt/lists/*

COPY NativeOS-MAS-glibc-*-ni-sdk-image-*-toolchain-*.sh /tmp/sdk/
RUN host=$(uname -m) \
 && installer=$(ls /tmp/sdk/NativeOS-MAS-glibc-$host-ni-sdk-image-*-toolchain-*.sh 2>/dev/null | tail -n 1) \
 && if [ -z "$installer" ]; then echo "No SDK installer for $host next to the Dockerfile" >&2; exit 1; fi \
 && sh "$installer" -y -d /opt/maschine-plus-sdk \
 && rm -rf /tmp/sdk

# The VST3 SDK, at the tag that cmake/Vst3Sdk.cmake names and with the submodules that the build uses. The
# entry script builds with this copy, so that git never writes into /src: with Docker Desktop on Windows, /src is a
# folder of Windows shared into the virtual machine, where cloning fails with "Stale file handle". Change the tag
# together with GIT_TAG in cmake/Vst3Sdk.cmake.
ARG VST3SDK_TAG=v3.8.1_build_84
RUN git -c advice.detachedHead=false clone --quiet --depth 1 --branch "$VST3SDK_TAG" https://github.com/steinbergmedia/vst3sdk.git /opt/vst3sdk \
 && git -C /opt/vst3sdk submodule --quiet update --init --depth 1 base cmake pluginterfaces public.sdk \
 && echo "$VST3SDK_TAG" > /opt/vst3sdk.tag

COPY entrypoint.sh /usr/local/bin/maschine-plus-build
WORKDIR /src
ENTRYPOINT ["/usr/local/bin/maschine-plus-build"]
