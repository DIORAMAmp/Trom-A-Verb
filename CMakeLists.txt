cmake_minimum_required(VERSION 3.22)
# Plugin version "X.YY": the plugin's version number (shown in the host's plugin info) and the
# name of the release zips. From v0.13 the plugin name and ID no longer change with it: each
# new version installs over the previous one, and projects keep working.
set(TROM_VERSION "1.00")
string(REPLACE "." ";" _vparts "${TROM_VERSION}")
list(GET _vparts 0 _vmaj)
list(GET _vparts 1 _vmin)
project(TromAVerb VERSION ${_vmaj}.${_vmin}.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "" FORCE)
endif()

# JUCE: use ./JUCE if present, otherwise fetch it
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt)
  add_subdirectory(JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

set(TROM_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp)

# GUI artwork (gui/): panel with every switch down / up and each Output's area, the DI Level
# slider handle, knob dot strips, TeX Gyre Heros Cn Bold (GUST Font License: free to embed)
juce_add_binary_data(TromArt HEADER_NAME TromArt.h NAMESPACE TromArt SOURCES
  gui/Nothing_selected_all_switches_down.png
  gui/Preamp_Out.png
  gui/Preamp_Out_nothing_selected_greyed.png
  gui/Speaker_Out_Nothing_selected.png
  gui/Speaker_Out_Everything_selected.png
  gui/DI_Out.png
  gui/DI_Out_Slider_overlay.png
  gui/black_dot_big_knob_strip.png
  gui/black_dot_small_knob_strip.png
  gui/TeXGyreHerosCn_Bold.otf
  gui/TeXGyreHeros_Regular.otf)
set_target_properties(TromArt PROPERTIES POSITION_INDEPENDENT_CODE ON)
# One plugin from v0.11: its Output menu's Preamp Out replaces the Trom-A-Verb Preamp plugin
# (TROM_PREAMP_ONLY=1 still builds a preamp-only variant from the same sources; it is no longer released)

# product = display name in the host and the bundle/file name: "Trom-A-Verb" / "Trom-A-Verb.vst3".
# AVX2 + FMA build (from v0.10): needs an Intel processor from 2013 (Haswell) or later, or an AMD
# Ryzen; any Windows 11 PC qualifies. About 12-15 % less CPU on the tube circuits (measured
# with GCC; check the DSP tests' CPU line for MSVC). Fused multiply-adds change results at
# rounding level only (about -185 dB). Turn off with -DTROM_AVX2=OFF for older processors.
# (macOS: unchanged. The arm64 slice fuses multiply-adds anyway; the Intel slice stays baseline.)
option(TROM_AVX2 "Build for AVX2 / FMA processors" ON)
set(TROM_SIMD_FLAGS "")
if(TROM_AVX2 AND NOT APPLE)
  if(MSVC)
    set(TROM_SIMD_FLAGS /arch:AVX2 /fp:contract)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
    set(TROM_SIMD_FLAGS -mavx2 -mfma)
  endif()
endif()

function(trom_plugin target product code preamp)
  string(REPLACE "." "-" _file "${product}")
  juce_add_plugin(${target}
    PLUGIN_NAME "${product}"
    COMPANY_NAME "DIORAMAmp"
    PLUGIN_MANUFACTURER_CODE Dora
    PLUGIN_CODE ${code}
    FORMATS VST3
    PRODUCT_NAME "${_file}"
    VST3_CATEGORIES Fx Distortion
    IS_SYNTH FALSE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)
  target_sources(${target} PRIVATE ${TROM_SOURCES})
  target_compile_definitions(${target} PUBLIC
    TROM_PREAMP_ONLY=${preamp} TROM_VERSION_STRING="${TROM_VERSION}"
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    )
  target_link_libraries(${target} PRIVATE TromArt juce::juce_audio_processors juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
  if(MSVC)
    target_compile_options(${target} PRIVATE /O2 ${TROM_SIMD_FLAGS})
  else()
    target_compile_options(${target} PRIVATE -O3 ${TROM_SIMD_FLAGS})
  endif()
endfunction()

# Fixed 4-character plugin code. Up to v0.13 each version had its own (T001 ... T013); the code is now
# frozen at v0.13's, so projects made with v0.13 open with v1.00 and every later version.
# The version (TROM_VERSION) is shown at the bottom left of the panel.
trom_plugin(TromAVerb        "Trom-A-Verb"        T013 0)

# offline test/benchmark tool (no JUCE)
option(TROM_BUILD_TESTS "Build DSP tests" ON)
if(TROM_BUILD_TESTS)
  add_executable(trom_tests tests/tests.cpp)
  target_compile_options(trom_tests PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-O3> ${TROM_SIMD_FLAGS})
endif()

# VST3 hosting smoke test (loads the built plugins); off by default
option(TROM_BUILD_HOST_TEST "Build VST3 host smoke test" OFF)
if(TROM_BUILD_HOST_TEST)
  juce_add_console_app(trom_host PRODUCT_NAME "trom_host")
  target_sources(trom_host PRIVATE tests/host.cpp)
  target_compile_definitions(trom_host PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(trom_host PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
endif()
if(TROM_BUILD_HOST_TEST)
  foreach(pre 0)
    foreach(t snapshot presets)
      set(_tn trom_${t})
      set(_pn "Trom-A-Verb")
      if(pre AND t STREQUAL "presets")
        continue()        # the preset/MIDI test uses full-amp controls (Speaker Load)
      endif()
      if(pre)
        set(_tn trom_${t}_preamp)
        set(_pn "Trom-A-Verb Preamp v${TROM_VERSION}")
      endif()
      juce_add_console_app(${_tn} PRODUCT_NAME "${_tn}")
      target_sources(${_tn} PRIVATE tests/${t}.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
      target_compile_definitions(${_tn} PRIVATE TROM_PREAMP_ONLY=${pre} TROM_VERSION_STRING="${TROM_VERSION}" JucePlugin_Name="${_pn}" JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
      target_link_libraries(${_tn} PRIVATE TromArt juce::juce_audio_processors juce::juce_dsp juce::juce_recommended_config_flags)
    endforeach()
  endforeach()
endif()
