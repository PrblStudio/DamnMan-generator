# Sardine Choir — 沙丁魚合唱團
# SPDX-License-Identifier: AGPL-3.0-only
# A separate product from DamnMan Generator: configure this folder on its own (cmake -S choir -B build-choir).
cmake_minimum_required(VERSION 3.22)
project(SardineChoir VERSION 0.5.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # static CRT: no VC++ redistributable needed
  add_compile_options(/utf-8)
endif()

add_executable(choir_engine_test tests/engine_test.cpp)
add_executable(choir_render tests/render.cpp)
add_executable(choir_mixer_test tests/mixer_test.cpp)
enable_testing()
add_test(NAME ai_mixer COMMAND choir_mixer_test)
foreach(rate 44100 48000 96000 192000)
  add_test(NAME engine_${rate} COMMAND choir_engine_test ${rate})
endforeach()

option(CHOIR_PLUGIN "Build the plug-in (needs JUCE)" ON)
if(NOT CHOIR_PLUGIN)
  return()
endif()

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG        9.0.6          # same version as DamnMan Generator
  GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

set(CHOIR_FORMATS VST3)
if(APPLE)
  list(APPEND CHOIR_FORMATS AU)
endif()

juce_add_plugin(SardineChoir
  PRODUCT_NAME "Sardine Choir"
  COMPANY_NAME "PrblStudio"
  BUNDLE_ID com.prblstudio.sardinechoir
  PLUGIN_MANUFACTURER_CODE Prbl
  PLUGIN_CODE Sard              # do not change: projects find the plug-in by this code
  FORMATS ${CHOIR_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  VST3_CATEGORIES Fx "Pitch Shift"
  AU_MAIN_TYPE kAudioUnitType_Effect
  COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(SardineChoir PRIVATE src/PluginProcessor.cpp src/AiStudio.cpp src/PluginEditor.cpp)
target_compile_definitions(SardineChoir PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(SardineChoir
  PRIVATE juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
