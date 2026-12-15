# ROCK-MATE by RECORDMIXDIE — VST3 instrument (drum machine), JUCE 8.0.8 with CMake, C++17.
#
# Layout (docs/SHELL_NOTES.md): engine/ (the lead's contract EngineAPI.h, the engine's parameter table RmParams.cpp,
# ENGINE_SOURCE.txt = which engine), dsp/ (the engine's sources), engine-stub/ (the shell owner's stub engine, kept so
# the route can always be re-assembled with it), plugin/ (the shell), editor/ (the panel), resources/ (fonts and
# licences), tests/, tools/, scripts/, .github/workflows/, docs/.
#
# JUCE is not stored in the repository: RM_JUCE_DIR, default vendor/JUCE here, else ../vendor/JUCE (docs/BUILDING.md).
cmake_minimum_required(VERSION 3.22)

# macOS: Universal (Apple silicon + Intel), macOS 11.0 and later. Must be set before project().
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")

project(ROCKMATE VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(RM_BUILD_TESTS "Build the tests" ON)
option(RM_LTO "Link-time optimisation (juce_recommended_lto_flags)" ON)

# ---- which engine ----------------------------------------------------------------------------------------------------
# engine/EngineAPI.h is the lead's contract (never edited here). Every .cpp in dsp/ plus engine/RmParams.cpp is compiled.
# engine/ENGINE_SOURCE.txt records the kind: STUB (engine-stub/), REFERENCE or OPTIMISED (scripts/assemble_from_workspace.sh).
set(RM_ENGINE_API_DIR "${CMAKE_CURRENT_SOURCE_DIR}/engine")
set(RM_DSP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dsp")
if(NOT EXISTS "${RM_ENGINE_API_DIR}/EngineAPI.h")
    message(FATAL_ERROR "engine/EngineAPI.h not found")
endif()
if(NOT EXISTS "${RM_ENGINE_API_DIR}/RmParams.cpp")
    message(FATAL_ERROR "engine/RmParams.cpp not found (run scripts/assemble_from_workspace.sh)")
endif()
file(GLOB RM_DSP_CPP CONFIGURE_DEPENDS "${RM_DSP_DIR}/*.cpp")
if(NOT RM_DSP_CPP)
    message(FATAL_ERROR "No engine sources (*.cpp) in dsp/ (run scripts/assemble_from_workspace.sh)")
endif()
set(RM_ENGINE_SOURCES ${RM_DSP_CPP} "${RM_ENGINE_API_DIR}/RmParams.cpp")
set(RM_ENGINE_INCLUDES "${RM_ENGINE_API_DIR}" "${RM_DSP_DIR}")
set(RM_ENGINE_KIND "UNKNOWN")
if(EXISTS "${RM_ENGINE_API_DIR}/ENGINE_SOURCE.txt")
    file(STRINGS "${RM_ENGINE_API_DIR}/ENGINE_SOURCE.txt" rm_kind_line REGEX "^kind: *[A-Z]+" LIMIT_COUNT 1)
    string(REGEX REPLACE "^kind: *([A-Z]+).*" "\\1" RM_ENGINE_KIND "${rm_kind_line}")
endif()
message(STATUS "ROCK-MATE engine: ${RM_ENGINE_KIND} (${RM_DSP_DIR})")

if(CMAKE_CROSSCOMPILING)
    set(RM_VST3_AUTO_MANIFEST FALSE)
else()
    set(RM_VST3_AUTO_MANIFEST TRUE)
endif()

set(RM_JUCE_DIR "" CACHE PATH "JUCE 8.0.8 checkout")
if(NOT RM_JUCE_DIR)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/JUCE/CMakeLists.txt")
        set(RM_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/JUCE")
    else()
        set(RM_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../vendor/JUCE")
    endif()
endif()
get_filename_component(RM_JUCE_DIR "${RM_JUCE_DIR}" ABSOLUTE)
if(NOT EXISTS "${RM_JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "JUCE not found at ${RM_JUCE_DIR}. Clone tag 8.0.8 into vendor/JUCE or set RM_JUCE_DIR.")
endif()
add_subdirectory("${RM_JUCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)

# ---- identity (master BR01-BR03; docs/RELEASE.md section 1). The two four-character codes must never change after a
# ---- release: hosts store the VST3 class ID derived from them. Rmdx is the RECORDMIXDIE catalogue's (as JIVA); Rkmt is
# ---- this product's own. An INSTRUMENT: MIDI in, a main stereo out (the mono AMP signal on both channels) and four
# ---- stereo direct outs, no audio input.
juce_add_plugin(RockMate
    PRODUCT_NAME                "ROCK-MATE"
    COMPANY_NAME                "RECORDMIXDIE"
    BUNDLE_ID                   "com.recordmixdie.rockmate"
    PLUGIN_MANUFACTURER_CODE    Rmdx
    PLUGIN_CODE                 Rkmt
    VERSION                     "${PROJECT_VERSION}"
    FORMATS                     VST3
    VST3_CATEGORIES             Instrument Drum
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_AUTO_MANIFEST          ${RM_VST3_AUTO_MANIFEST}
    COPY_PLUGIN_AFTER_BUILD     FALSE)

# ---- the editor ------------------------------------------------------------------------------------------------------
set(RM_EDITOR_SOURCES)
set(RM_EDITOR_LIBS)
set(RM_EDITOR_BUNDLE_RESOURCES)
include("${CMAKE_CURRENT_SOURCE_DIR}/editor/editor.cmake")

# Plain C++17 (no JUCE): the shell's core, shared by the plugin and the headless tests.
set(RM_CORE_SOURCES
    plugin/ParamSpec.cpp
    plugin/Patterns.cpp
    plugin/MidiMap.cpp
    plugin/StateCodec.cpp
    plugin/PresetModel.cpp)
set(RM_SHELL_SOURCES
    plugin/PluginProcessor.cpp
    plugin/PresetStore.cpp)

set(RM_JUCE_COMMON_DEFINITIONS
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)
if(UNIX AND NOT APPLE)
    # The Linux team machine lacks some X11 extension headers; JUCE's optional uses of them are off there (no effect on macOS).
    list(APPEND RM_JUCE_COMMON_DEFINITIONS JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    set(RM_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
    set(RM_ENGINE_WARNINGS -Wall -Wextra -Wpedantic -Wshadow)
    set(RM_ENGINE_FP_OPTIONS -ffp-contract=off)   # both slices of the Universal binary round alike (as JIVA)
    set(RM_ENGINE_COMPILE_OPTIONS "-O2" CACHE STRING "Compile options for the engine's sources")
else()
    set(RM_WARNINGS /W4)
    set(RM_ENGINE_WARNINGS /W3)
    set(RM_ENGINE_FP_OPTIONS /fp:precise)
    set(RM_ENGINE_COMPILE_OPTIONS "" CACHE STRING "Compile options for the engine's sources")
endif()
set_source_files_properties(${RM_CORE_SOURCES} ${RM_SHELL_SOURCES} ${RM_EDITOR_SOURCES} tests/wrapper_tests.cpp
    PROPERTIES COMPILE_OPTIONS "${RM_WARNINGS}")
set_source_files_properties(${RM_ENGINE_SOURCES} PROPERTIES
    COMPILE_OPTIONS "${RM_ENGINE_WARNINGS};${RM_ENGINE_COMPILE_OPTIONS};${RM_ENGINE_FP_OPTIONS}")
set_source_files_properties(plugin/PluginProcessor.cpp PROPERTIES COMPILE_DEFINITIONS
    "RM_ENGINE_KIND=\"${RM_ENGINE_KIND}\";RM_VERSION_STRING=\"${PROJECT_VERSION}\"")

function(rm_configure target)
    target_include_directories(${target} PRIVATE ${RM_ENGINE_INCLUDES}
        "${CMAKE_CURRENT_SOURCE_DIR}/plugin" "${CMAKE_CURRENT_SOURCE_DIR}/editor")
    if(target STREQUAL "rm_wrapper_tests")
        target_compile_definitions(${target} PRIVATE ${RM_JUCE_COMMON_DEFINITIONS} JUCE_MODAL_LOOPS_PERMITTED=1)
    else()
        target_compile_definitions(${target} PRIVATE ${RM_JUCE_COMMON_DEFINITIONS} JUCE_MODAL_LOOPS_PERMITTED=0)
    endif()
    target_link_libraries(${target}
        PRIVATE ${RM_EDITOR_LIBS} juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra
        PUBLIC juce::juce_recommended_config_flags)
    if(RM_LTO)
        target_link_libraries(${target} PUBLIC juce::juce_recommended_lto_flags)
    endif()
endfunction()

target_sources(RockMate PRIVATE ${RM_ENGINE_SOURCES} ${RM_CORE_SOURCES} ${RM_SHELL_SOURCES} ${RM_EDITOR_SOURCES})
rm_configure(RockMate)
# A host sees exactly the contract's parameters: no 2080 "MIDI CC" parameters (notes arrive as VST3 events either way).
target_compile_definitions(RockMate_VST3 PRIVATE JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0)

# ---- bundle resources: ENGINE.txt, EDITOR.txt and the font licences (SIL OFL) go straight into Contents/Resources ------
set(RM_BUNDLE_RESOURCES_DIR "${CMAKE_CURRENT_BINARY_DIR}/bundle_resources/Resources")
file(MAKE_DIRECTORY "${RM_BUNDLE_RESOURCES_DIR}")
file(WRITE "${RM_BUNDLE_RESOURCES_DIR}/ENGINE.txt" "${RM_ENGINE_KIND}\n")
file(WRITE "${RM_BUNDLE_RESOURCES_DIR}/EDITOR.txt" "FULL\n")
set(RM_BUNDLE_RESOURCE_FILES "${RM_BUNDLE_RESOURCES_DIR}/ENGINE.txt" "${RM_BUNDLE_RESOURCES_DIR}/EDITOR.txt")
foreach(res IN LISTS RM_EDITOR_BUNDLE_RESOURCES)
    get_filename_component(res_name "${res}" NAME)
    configure_file("${res}" "${RM_BUNDLE_RESOURCES_DIR}/${res_name}" COPYONLY)
    list(APPEND RM_BUNDLE_RESOURCE_FILES "${RM_BUNDLE_RESOURCES_DIR}/${res_name}")
endforeach()
if(APPLE)
    foreach(res IN LISTS RM_BUNDLE_RESOURCE_FILES)
        target_sources(RockMate_VST3 PRIVATE "${res}")
        set_source_files_properties("${res}" PROPERTIES HEADER_FILE_ONLY TRUE MACOSX_PACKAGE_LOCATION Resources)
    endforeach()
else()
    add_custom_command(TARGET RockMate_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} "-DRM_RESOURCES_DIR=$<TARGET_FILE_DIR:RockMate_VST3>/../Resources"
                "-DRM_RESOURCE_FILES=${RM_BUNDLE_RESOURCE_FILES}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/stage_bundle_resources.cmake"
        VERBATIM)
endif()

# Cross-build only (a macOS target built by a Linux Clang, which has no Apple compiler runtime): the two functions behind
# @available / __builtin_available, which JUCE uses to decide whether newer AppKit calls may be made. A native Mac build
# never compiles this file (docs/RELEASE.md, "Cross-build route").
if(CMAKE_CROSSCOMPILING AND APPLE)
    target_sources(RockMate PRIVATE cmake/compat/macos_availability_shim.c)
endif()

# ---- tests -----------------------------------------------------------------------------------------------------------
if(RM_BUILD_TESTS)
    enable_testing()
    # 1. the shell's core, no JUCE: parameter view, patterns, MIDI map, state and preset text, preset order, MIDI file.
    add_executable(rm_shell_tests tests/shell_tests.cpp ${RM_CORE_SOURCES} "${RM_ENGINE_API_DIR}/RmParams.cpp")
    target_include_directories(rm_shell_tests PRIVATE ${RM_ENGINE_INCLUDES} "${CMAKE_CURRENT_SOURCE_DIR}/plugin")
    set_source_files_properties(tests/shell_tests.cpp PROPERTIES COMPILE_OPTIONS "${RM_WARNINGS}")
    add_test(NAME rm_shell_tests COMMAND rm_shell_tests)

    # 2. the real AudioProcessor and editor without a host; --snapshots <dir> paints the editor's states to PNG.
    juce_add_console_app(rm_wrapper_tests PRODUCT_NAME "rm_wrapper_tests")
    target_sources(rm_wrapper_tests PRIVATE tests/wrapper_tests.cpp
                   ${RM_ENGINE_SOURCES} ${RM_CORE_SOURCES} ${RM_SHELL_SOURCES} ${RM_EDITOR_SOURCES})
    rm_configure(rm_wrapper_tests)
    add_test(NAME rm_wrapper_tests COMMAND rm_wrapper_tests)

    # 3. CPU measurement of the engine alone (information only; the workflow runs it on the Intel runner).
    add_executable(rm_cpu_bench tests/cpu_bench.cpp ${RM_ENGINE_SOURCES})
    target_include_directories(rm_cpu_bench PRIVATE ${RM_ENGINE_INCLUDES})
endif()
