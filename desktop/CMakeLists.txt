cmake_minimum_required(VERSION 3.25)

# A universal macOS bundle contains both supported desktop instruction sets.
# A caller may select either slice explicitly for a development build.
if(CMAKE_HOST_APPLE AND NOT DEFINED CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Virion macOS architectures")
endif()
if(CMAKE_HOST_APPLE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest supported macOS version")
endif()

set(_virion_plugin_manifest "${CMAKE_CURRENT_LIST_DIR}/../mpc/Virion/plugin.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_virion_plugin_manifest}")
file(READ "${_virion_plugin_manifest}" _virion_plugin_metadata)
string(JSON _virion_version GET "${_virion_plugin_metadata}" version)
project(VirionDesktop VERSION ${_virion_version} LANGUAGES C CXX)

if(CMAKE_SIZEOF_VOID_P LESS 8)
    message(FATAL_ERROR "Virion VST3 requires x86-64 or ARM64; select x64 or ARM64 in your toolchain")
endif()
find_package(Threads REQUIRED)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build configuration" FORCE)
endif()
if(APPLE)
    enable_language(OBJCXX)
endif()

set(VST3_SDK_DIR "" CACHE PATH "Steinberg VST3 SDK 3.8.1 source checkout")
set(VIRION_CONTENT_DIR "" CACHE PATH "Optional Virion runtime content to copy into the VST3 bundle")
set(VIRION_TI2_WAVE_SPECTRA "" CACHE FILEPATH "Optional private TI2 packed spectra to decode into the VST3 bundle")
if(NOT EXISTS "${VST3_SDK_DIR}/public.sdk/source/vst/vstaudioeffect.cpp"
   OR NOT EXISTS "${VST3_SDK_DIR}/pluginterfaces/vst/ivstaudioprocessor.h"
   OR NOT EXISTS "${VST3_SDK_DIR}/cmake/modules/SMTG_AddVST3Library.cmake")
    message(FATAL_ERROR "Set VST3_SDK_DIR to a complete VST3 SDK 3.8.1 checkout with its submodules")
endif()

find_package(DSPLab CONFIG QUIET)
if(NOT DSPLab_FOUND)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" -c "from dsp_lab.cpp import cmake_dir; print(cmake_dir())"
        OUTPUT_VARIABLE _virion_dsp_lab_cmake
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _virion_dsp_lab_result
    )
    if(NOT _virion_dsp_lab_result EQUAL 0)
        message(FATAL_ERROR "Install ../requirements-dsp-lab.txt in Python3_EXECUTABLE or set DSPLab_DIR")
    endif()
    find_package(DSPLab CONFIG REQUIRED PATHS "${_virion_dsp_lab_cmake}" NO_DEFAULT_PATH)
endif()

# The normal build produces a local bundle without changing the host plugin folders.
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF)
option(VIRION_DESKTOP_EDITOR "Build the cross-platform Virion graphical editor" ON)
if(VIRION_DESKTOP_EDITOR AND NOT EXISTS "${VST3_SDK_DIR}/vstgui4/vstgui/lib/vstguibase.h")
    message(FATAL_ERROR "Virion's editor requires the VSTGUI submodule; update the VST3 SDK submodules recursively")
endif()
set(SMTG_ENABLE_VSTGUI_SUPPORT ${VIRION_DESKTOP_EDITOR})
set(SMTG_CREATE_PLUGIN_LINK OFF)
# Run the validator from CTest after copying resources and signing the bundle.
set(SMTG_RUN_VST_VALIDATOR OFF)

# The SDK probes xcodebuild even for Ninja/Make. With Apple Command Line
# Tools selected, use the installed package version for that toolchain check.
if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode" AND NOT DEFINED ENV{XCODE_VERSION})
    execute_process(COMMAND /usr/bin/xcode-select -p
        OUTPUT_VARIABLE _virion_developer_dir OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(_virion_developer_dir MATCHES "/CommandLineTools$")
        execute_process(COMMAND /usr/sbin/pkgutil --pkg-info com.apple.pkg.CLTools_Executables
            OUTPUT_VARIABLE _virion_clt_info ERROR_QUIET)
        if(_virion_clt_info MATCHES "version: ([0-9]+\\.[0-9]+)")
            set(XCODE_VERSION "${CMAKE_MATCH_1}")
            set(ENV{XCODE_VERSION} "${XCODE_VERSION}")
            set(_virion_restore_xcode_env TRUE)
        endif()
    endif()
endif()
add_subdirectory("${VST3_SDK_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/vst3sdk" EXCLUDE_FROM_ALL)
if(_virion_restore_xcode_env)
    unset(ENV{XCODE_VERSION})
endif()
set(public_sdk_SOURCE_DIR "${VST3_SDK_DIR}/public.sdk")

smtg_add_vst3plugin(Virion
    VirionVST3.cpp
    DesktopContent.hpp
    DesktopParameters.hpp
    MpcSoundParameters.inc
    DesktopPaths.hpp
    DesktopBrowser.hpp
    EditorBrowser.hpp
    DesktopPlots.hpp
    EditorPlot.hpp
    SourcePlotKernels.inc
    DesktopSoundActions.hpp
    DesktopEdits.hpp
    SoftControlRouting.inc
    EditorSoftControls.hpp
)
target_compile_features(Virion PRIVATE cxx_std_17)
target_compile_definitions(Virion PRIVATE VIRION_VST3_VERSION="${PROJECT_VERSION}")
target_include_directories(Virion PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../include")
target_link_libraries(Virion PRIVATE sdk DSPLab::runtime Threads::Threads ${CMAKE_DL_LIBS})
if(VIRION_DESKTOP_EDITOR)
    target_link_libraries(Virion PRIVATE vstgui_support)
    target_compile_definitions(Virion PRIVATE VIRION_DESKTOP_EDITOR=1)
    smtg_target_add_plugin_resources(Virion RESOURCES
        "${CMAKE_CURRENT_LIST_DIR}/virion.uidesc"
        "${CMAKE_CURRENT_LIST_DIR}/../mpc-skin/assets/virion-ui-logo.png")
endif()
if(WIN32)
    target_compile_definitions(Virion PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(Virion PRIVATE shell32 ole32)
endif()
if(MSVC)
    # The complete maintained native graph and parameter schema exceed the
    # default COFF section count. Preserve explicit floating-point grouping.
    target_compile_options(Virion PRIVATE /bigobj /utf-8 /permissive- /fp:precise /constexpr:steps1000000)
endif()
option(VIRION_BUILD_NATIVE_CONTROL_FIXTURES "Build Virion native-control preset fixtures" OFF)
if(VIRION_BUILD_NATIVE_CONTROL_FIXTURES)
    add_executable(VirionNativeDistortionFixtures
        tests/native_distortion_fixtures.cpp
        "${VST3_SDK_DIR}/public.sdk/source/common/memorystream.cpp"
    )
    target_compile_features(VirionNativeDistortionFixtures PRIVATE cxx_std_17)
    target_include_directories(VirionNativeDistortionFixtures PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../include")
    target_link_libraries(VirionNativeDistortionFixtures PRIVATE sdk DSPLab::runtime)
    if(APPLE)
        target_link_libraries(VirionNativeDistortionFixtures PRIVATE "-framework CoreFoundation")
    endif()
endif()
smtg_target_configure_version_file(Virion)
if(APPLE)
    smtg_target_set_bundle(Virion BUNDLE_IDENTIFIER "com.freqheads.virion" COMPANY_NAME "FreqHeads")
    set_target_properties(Virion PROPERTIES
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.freqheads.virion"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )
endif()

if(VIRION_TI2_WAVE_SPECTRA)
    # The decoder runs on the build host. Avoid executing target tools on
    # cross-compilation hosts that cannot run the requested target ISA.
    if(CMAKE_CROSSCOMPILING)
        message(FATAL_ERROR "Generate ti2-waves.t2w with a native build before cross-compiling Virion")
    endif()
    if(NOT EXISTS "${VIRION_TI2_WAVE_SPECTRA}" OR IS_DIRECTORY "${VIRION_TI2_WAVE_SPECTRA}")
        message(FATAL_ERROR "VIRION_TI2_WAVE_SPECTRA must be a packed spectra file")
    endif()
    set(_virion_wave_oscillators "${VIRION_CONTENT_DIR}/ti2-oscillators.tables")
    if(NOT VIRION_CONTENT_DIR OR NOT EXISTS "${_virion_wave_oscillators}"
       OR IS_DIRECTORY "${_virion_wave_oscillators}")
        message(FATAL_ERROR "TI2 packed spectra require ti2-oscillators.tables in VIRION_CONTENT_DIR")
    endif()
    add_executable(virion_decode_ti2_wave_bank EXCLUDE_FROM_ALL ../research/decode_ti2_wave_bank.cpp)
    target_compile_features(virion_decode_ti2_wave_bank PRIVATE cxx_std_17)
    target_include_directories(virion_decode_ti2_wave_bank PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../include")
    target_link_libraries(virion_decode_ti2_wave_bank PRIVATE DSPLab::runtime)
    set(_virion_generated_waves "${CMAKE_CURRENT_BINARY_DIR}/generated/ti2-waves.t2w")
    set(_virion_wave_input_manifest "${CMAKE_CURRENT_BINARY_DIR}/virion-wave-input.txt")
    file(CONFIGURE OUTPUT "${_virion_wave_input_manifest}"
        CONTENT "${VIRION_TI2_WAVE_SPECTRA}\n${_virion_wave_oscillators}\n")
    add_custom_command(OUTPUT "${_virion_generated_waves}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
        COMMAND "${CMAKE_COMMAND}" -E rm -f "${_virion_generated_waves}.tmp"
        COMMAND virion_decode_ti2_wave_bank "${VIRION_TI2_WAVE_SPECTRA}" "${_virion_generated_waves}.tmp"
            --oscillator-tables "${_virion_wave_oscillators}"
        COMMAND "${CMAKE_COMMAND}" -E rename "${_virion_generated_waves}.tmp" "${_virion_generated_waves}"
        DEPENDS virion_decode_ti2_wave_bank "${VIRION_TI2_WAVE_SPECTRA}" "${_virion_wave_oscillators}"
            "${_virion_wave_input_manifest}"
        VERBATIM
    )
    add_custom_target(virion_ti2_wave_content DEPENDS "${_virion_generated_waves}")
    add_dependencies(Virion virion_ti2_wave_content)
endif()

get_target_property(_virion_bundle Virion SMTG_PLUGIN_PACKAGE_PATH)
get_target_property(_virion_resources_dir Virion SMTG_PLUGIN_PACKAGE_RESOURCES)
set(_virion_resources "${_virion_bundle}/${_virion_resources_dir}")

configure_file("${VST3_SDK_DIR}/LICENSE.txt" "${CMAKE_CURRENT_BINARY_DIR}/Steinberg-VST3-SDK-LICENSE.txt" COPYONLY)
if(VIRION_DESKTOP_EDITOR)
    configure_file("${VST3_SDK_DIR}/vstgui4/LICENSE" "${CMAKE_CURRENT_BINARY_DIR}/Steinberg-VSTGUI-LICENSE.txt" COPYONLY)
    configure_file("${VST3_SDK_DIR}/vstgui4/vstgui/thirdparty/miniz/LICENSE" "${CMAKE_CURRENT_BINARY_DIR}/VSTGUI-miniz-LICENSE.txt" COPYONLY)
    configure_file("${VST3_SDK_DIR}/vstgui4/vstgui/thirdparty/rapidjson/license.txt" "${CMAKE_CURRENT_BINARY_DIR}/VSTGUI-rapidjson-LICENSE.txt" COPYONLY)
    smtg_target_add_plugin_resources(Virion RESOURCES
        "${CMAKE_CURRENT_BINARY_DIR}/Steinberg-VSTGUI-LICENSE.txt"
        "${CMAKE_CURRENT_BINARY_DIR}/VSTGUI-miniz-LICENSE.txt"
        "${CMAKE_CURRENT_BINARY_DIR}/VSTGUI-rapidjson-LICENSE.txt"
        OUTPUT_SUBDIRECTORY Licenses)
endif()
smtg_target_add_plugin_resources(Virion
    RESOURCES
        "${CMAKE_CURRENT_BINARY_DIR}/Steinberg-VST3-SDK-LICENSE.txt"
        "${CMAKE_CURRENT_LIST_DIR}/licenses/DSP-Lab-LICENSE.txt"
    OUTPUT_SUBDIRECTORY Licenses
)

# Copy only known runtime resources from an explicitly selected directory.
# The default bundle uses the engine's authored factory programs.
set(_virion_content_manifest "")
set(_virion_content_copy_commands "")
if(VIRION_CONTENT_DIR)
    if(NOT IS_DIRECTORY "${VIRION_CONTENT_DIR}")
        message(FATAL_ERROR "VIRION_CONTENT_DIR must be a directory")
    endif()
    get_target_property(_virion_output_dir Virion SMTG_PLUGIN_BINARY_DIR)
    file(REAL_PATH "${_virion_output_dir}" _virion_output_dir)
    set(_virion_content_allowlist
        classic-waveforms.vcw
        ti-wavetables.vwt
        ti2-arpeggiator.patterns
        ti2-effect-presets.tables
        ti2-envelope.tables
        ti2-filter.tables
        ti2-oscillators.tables
        ti2-waves.t2w
        ti2-analog-boost-word.bin
        ti2-distortion-common.bin
        ti2-distortion-rate.bin
        ti2-distortion-legacy-rate.bin
        ti2-distortion-legacy-common.bin
        ti2-distortion-primary.bin
        ti2-distortion-spice.bin
        ti2-character.bin
        ti2-analog-boost.bin
        ti2-phaser.bin
        ti2-equalizer.bin
        Presets/EDM-Soundbank-1.mid
        Presets/EDM-Soundbank-2.mid
        Presets/Init.syx
    )
    foreach(_virion_resource IN LISTS _virion_content_allowlist)
        set(_virion_source "${VIRION_CONTENT_DIR}/${_virion_resource}")
        if(_virion_resource STREQUAL "ti2-waves.t2w" AND VIRION_TI2_WAVE_SPECTRA)
            set(_virion_source "${_virion_generated_waves}")
        elseif(EXISTS "${_virion_source}" AND NOT IS_DIRECTORY "${_virion_source}")
            file(REAL_PATH "${_virion_source}" _virion_source_real)
            cmake_path(IS_PREFIX _virion_output_dir "${_virion_source_real}" NORMALIZE _virion_source_is_output)
            if(_virion_source_is_output)
                message(FATAL_ERROR "Supply Virion content outside this build's VST3 output folder")
            endif()
        else()
            continue()
        endif()
        get_filename_component(_virion_subdirectory "${_virion_resource}" DIRECTORY)
        list(APPEND _virion_content_copy_commands
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                "${_virion_resources}/Content/${_virion_subdirectory}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${_virion_source}" "${_virion_resources}/Content/${_virion_resource}"
        )
        string(APPEND _virion_content_manifest "${_virion_source}\n")
        set_property(TARGET Virion APPEND PROPERTY LINK_DEPENDS "${_virion_source}")
    endforeach()
endif()

# A changed allowlist selection relinks and replaces the generated Content
# directory so files from earlier builds cannot carry forward unintentionally.
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/virion-content-manifest.txt"
    CONTENT "${_virion_content_manifest}"
)
set_property(TARGET Virion APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/virion-content-manifest.txt")
add_custom_command(TARGET Virion POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${_virion_resources}/Content"
    ${_virion_content_copy_commands}
    VERBATIM
)
if(APPLE)
    add_custom_command(TARGET Virion POST_BUILD
        COMMAND /usr/bin/codesign --force --sign - "${_virion_bundle}"
        VERBATIM
    )
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_dependencies(Virion validator)
    add_test(NAME VirionVST3Validator COMMAND validator "${_virion_bundle}")
    add_executable(VirionDesktopParametersTest tests/parameters_test.cpp)
    target_compile_features(VirionDesktopParametersTest PRIVATE cxx_std_17)
    target_include_directories(VirionDesktopParametersTest PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../include")
    target_link_libraries(VirionDesktopParametersTest PRIVATE DSPLab::runtime)
    if(MSVC)
        target_compile_options(VirionDesktopParametersTest PRIVATE /bigobj /utf-8 /fp:precise /constexpr:steps1000000)
    endif()
    add_test(NAME VirionDesktopParameters COMMAND VirionDesktopParametersTest)
    add_executable(VirionDesktopContentTest tests/content_test.cpp)
    target_compile_features(VirionDesktopContentTest PRIVATE cxx_std_17)
    target_include_directories(VirionDesktopContentTest PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../include")
    target_link_libraries(VirionDesktopContentTest PRIVATE DSPLab::runtime Threads::Threads ${CMAKE_DL_LIBS})
    if(WIN32)
        target_compile_definitions(VirionDesktopContentTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(VirionDesktopContentTest PRIVATE shell32 ole32)
    endif()
    if(MSVC)
        target_compile_options(VirionDesktopContentTest PRIVATE /bigobj /utf-8 /fp:precise /constexpr:steps1000000)
    endif()
    add_test(NAME VirionDesktopContent
        COMMAND "${Python3_EXECUTABLE}" -m dsp_lab run -- $<TARGET_FILE:VirionDesktopContentTest> "{audio_dir}")
    add_executable(VirionDesktopBrowserTest tests/browser_test.cpp)
    target_compile_features(VirionDesktopBrowserTest PRIVATE cxx_std_17)
    target_include_directories(VirionDesktopBrowserTest PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../include")
    target_link_libraries(VirionDesktopBrowserTest PRIVATE DSPLab::runtime Threads::Threads ${CMAKE_DL_LIBS})
    if(MSVC)
        target_compile_options(VirionDesktopBrowserTest PRIVATE /bigobj /utf-8 /fp:precise /constexpr:steps1000000)
    endif()
    add_test(NAME VirionDesktopBrowser COMMAND VirionDesktopBrowserTest)
    add_executable(VirionEditorSoundTest tests/editor_sound_test.cpp)
    target_compile_features(VirionEditorSoundTest PRIVATE cxx_std_17)
    target_include_directories(VirionEditorSoundTest PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../include")
    target_link_libraries(VirionEditorSoundTest PRIVATE DSPLab::runtime Threads::Threads ${CMAKE_DL_LIBS})
    if(MSVC)
        target_compile_options(VirionEditorSoundTest PRIVATE /bigobj /utf-8 /fp:precise /constexpr:steps1000000)
    endif()
    add_test(NAME VirionEditorSound COMMAND VirionEditorSoundTest)
    if(VIRION_DESKTOP_EDITOR)
        add_executable(VirionEditorBrowserTest tests/editor_browser_test.cpp)
        target_compile_features(VirionEditorBrowserTest PRIVATE cxx_std_17)
        target_include_directories(VirionEditorBrowserTest PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../include" "${VST3_SDK_DIR}/vstgui4")
        target_link_libraries(VirionEditorBrowserTest PRIVATE vstgui vstgui_uidescription DSPLab::runtime Threads::Threads ${CMAKE_DL_LIBS})
        if(WIN32)
            target_compile_definitions(VirionEditorBrowserTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
            target_link_libraries(VirionEditorBrowserTest PRIVATE shell32 ole32)
        endif()
        if(MSVC)
            target_compile_options(VirionEditorBrowserTest PRIVATE /bigobj /utf-8 /fp:precise /constexpr:steps1000000)
        endif()
        add_test(NAME VirionEditorBrowser COMMAND VirionEditorBrowserTest)
    endif()
    add_test(NAME VirionDesktopParameterSchema
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate_parameters.py" --check)
    add_test(NAME VirionDesktopEditorSchema
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate_editor.py" --check)
    add_test(NAME VirionDesktopSoftRouting
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate_soft_controls.py" --check)
    add_test(NAME VirionDesktopPlotKernels
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate_plots.py" --check)
endif()
