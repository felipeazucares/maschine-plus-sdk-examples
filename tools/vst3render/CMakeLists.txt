# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

# sdk_hosting leaves out the module loader, the plug-in provider and the memory stream.
add_executable(vst3render
    vst3render.cpp
    ${vst3sdk_SOURCE_DIR}/public.sdk/source/common/memorystream.cpp
    ${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting/module_linux.cpp
    ${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting/plugprovider.cpp)
target_compile_features(vst3render PRIVATE cxx_std_20)
target_link_libraries(vst3render PRIVATE sdk_hosting ${CMAKE_DL_LIBS})
