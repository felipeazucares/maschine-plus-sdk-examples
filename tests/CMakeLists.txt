# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

add_executable(common_tests
    common_tests.cpp
    ${vst3sdk_SOURCE_DIR}/public.sdk/source/common/memorystream.cpp)
target_link_libraries(common_tests PRIVATE lab_dsp lab_vst)
add_test(NAME common_tests COMMAND common_tests)
