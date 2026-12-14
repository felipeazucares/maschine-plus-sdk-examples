# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH

# Fetches the Steinberg VST3 SDK and adds its targets (sdk, sdk_hosting, validator).
#
# To build from a checkout of your own instead, for example without network access, configure
# with -DFETCHCONTENT_SOURCE_DIR_VST3SDK=<path>. The checkout needs the submodules listed below.

include(FetchContent)

# Maschine+ shows a plug-in's parameters on its knobs and displays and never opens an editor, so
# the SDK's GUI library and its examples stay out of the build.
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
# The SDK otherwise links each built plug-in into ~/.vst3 of the build machine.
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
# The SDK starts the validator and moduleinfotool by their file paths, which fails in a cross
# build. lab_add_plugin runs both instead, through the launcher of TargetLauncher.cmake.
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
set(SMTG_CREATE_MODULE_INFO OFF CACHE BOOL "" FORCE)

FetchContent_Declare(vst3sdk
    GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
    GIT_TAG v3.8.1_build_84
    GIT_SHALLOW TRUE
    # Without vstgui4, doc and tutorials, which are most of the download.
    GIT_SUBMODULES base cmake pluginterfaces public.sdk
    GIT_SUBMODULES_RECURSE FALSE)
FetchContent_MakeAvailable(vst3sdk)

smtg_enable_vst3_sdk()

# Two functions of the SDK read the environment variable CROSS_COMPILE, which a Yocto SDK sets
# to the prefix of its tools (x86_64-poky-linux-), and neither copes with it. The definitions
# below replace them. Check both when GIT_TAG changes.

# The SDK passes $ENV{CROSS_COMPILE} to strip as if it were a file, and the build fails.
function(smtg_target_strip_symbols target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_STRIP} --strip-debug --strip-unneeded $<TARGET_FILE:${target}>)
endfunction()

# The name of the folder for the binary inside a bundle, e.g. x86_64-linux. The SDK takes it
# from CROSS_COMPILE or from the build machine. The target of the build is what a host looks for.
function(smtg_get_linux_architecture_name)
    set(LINUX_ARCHITECTURE_NAME ${CMAKE_SYSTEM_PROCESSOR}-linux PARENT_SCOPE)
endfunction()
