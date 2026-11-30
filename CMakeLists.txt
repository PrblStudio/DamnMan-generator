# DamnMan Generator — 電鰻發電機
# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.22)
project(DamnManGenerator VERSION 1.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # static CRT: no VC++ redistributable needed
endif()

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG        9.0.6          # pinned: the same JUCE that built v1.1.0, so builds don't change by surprise
  GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

set(DAMNMAN_FORMATS VST3 Standalone)
if(APPLE)
  list(APPEND DAMNMAN_FORMATS AU)
endif()

# Optional: path to the Steinberg ASIO SDK (GPLv3) for ASIO support on Windows
set(ASIO_SDK_DIR "" CACHE PATH "Path to the ASIO SDK root (folder containing 'common')")

juce_add_plugin(DamnMan
  PRODUCT_NAME "DamnMan Generator"
  COMPANY_NAME "PrblStudio"
  COMPANY_WEBSITE "https://github.com/PrblStudio/damnman-generator"
  BUNDLE_ID com.prblstudio.damnmangenerator
  PLUGIN_MANUFACTURER_CODE Prbl
  PLUGIN_CODE Dmng
  FORMATS ${DAMNMAN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  VST3_CATEGORIES Fx "Pitch Shift"
  AU_MAIN_TYPE kAudioUnitType_Effect
  NEEDS_WEBVIEW2 TRUE
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "DamnMan Generator needs the microphone to tune your voice in real time."
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
  COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(DamnManData SOURCES ui/index.html)

target_sources(DamnMan PRIVATE
  src/PluginProcessor.cpp
  src/PluginEditor.cpp
  src/StandaloneApp.cpp)

target_compile_definitions(DamnMan PUBLIC
  JUCE_WEB_BROWSER=1
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
  JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
  JUCE_STANDALONE_FILTER_WINDOW_USE_KIOSK_MODE=0)

if(WIN32 AND ASIO_SDK_DIR AND EXISTS "${ASIO_SDK_DIR}/common/iasiodrv.h")
  message(STATUS "ASIO support: ON (${ASIO_SDK_DIR})")
  target_compile_definitions(DamnMan PUBLIC JUCE_ASIO=1)
  target_include_directories(DamnMan PUBLIC "${ASIO_SDK_DIR}/common")
else()
  message(STATUS "ASIO support: OFF")
endif()

target_link_libraries(DamnMan
  PRIVATE
    DamnManData
    juce::juce_audio_utils
    juce::juce_gui_extra
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
