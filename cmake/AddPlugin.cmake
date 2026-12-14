# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

# lab_add_plugin(<target> VERSION <x.y.z> <source>...)
#
# Adds a VST3 plug-in that uses the common libraries. The result is the bundle
# <build dir>/VST3/<config>/<target>.vst3.
#
# Unless LAB_RUN_TARGET_TOOLS is OFF, two programs of the SDK run on the bundle after each build.
# moduleinfotool writes Contents/Resources/moduleinfo.json, from which a host can list the
# plug-in's classes without loading it. The validator then runs its tests, and a failed test
# fails the build.
#
# The source code gets the version as the string macro LAB_PLUGIN_VERSION.
function(lab_add_plugin target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "VERSION" "")
    if(NOT arg_VERSION)
        message(FATAL_ERROR "lab_add_plugin(${target}): VERSION is missing")
    endif()

    smtg_add_vst3plugin(${target} ${arg_UNPARSED_ARGUMENTS})
    target_link_libraries(${target} PRIVATE lab_dsp lab_vst)
    target_compile_definitions(${target} PRIVATE LAB_PLUGIN_VERSION="${arg_VERSION}")
    target_compile_options(${target} PRIVATE
        -Wall -Wextra
        # Lets the compiler inline sqrt, exp and the like: nothing here reads errno after them.
        -fno-math-errno)

    if(LAB_RUN_TARGET_TOOLS)
        get_target_property(bundle ${target} SMTG_PLUGIN_PACKAGE_PATH)
        add_dependencies(${target} moduleinfotool validator)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND moduleinfotool -create -version ${arg_VERSION} -path "${bundle}"
                    -output "${bundle}/Contents/Resources/moduleinfo.json"
            COMMAND validator "${bundle}"
            VERBATIM)
    endif()
endfunction()
