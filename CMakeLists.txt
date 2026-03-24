cmake_minimum_required(VERSION 3.22)
project(GuitarStemSplit VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment target")

option(GSS_FETCH_JUCE "Download JUCE with FetchContent when JUCE_DIR is not set." ON)
option(GSS_BUILD_STANDALONE "Build the macOS standalone app target." ON)
option(GSS_BUILD_PLUGIN_FORMATS "Build AU/VST3 plugin targets in addition to the standalone app." OFF)

include(FetchContent)

if(DEFINED JUCE_DIR)
  add_subdirectory(${JUCE_DIR} JUCE)
elseif(GSS_FETCH_JUCE)
  FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
  )
  FetchContent_MakeAvailable(juce)
else()
  message(FATAL_ERROR "Set JUCE_DIR or enable GSS_FETCH_JUCE.")
endif()

set(GSS_PLUGIN_NAME "Guitar Stem Split")
set(GSS_BACKEND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/python" CACHE PATH "Python backend directory to bundle")
set(GSS_MODELS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/models" CACHE PATH "Model directory to bundle")
set(GSS_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/runtime" CACHE PATH "Python runtime directory to bundle")

set(GSS_PLUGIN_FORMATS)
if(GSS_BUILD_STANDALONE)
  list(APPEND GSS_PLUGIN_FORMATS Standalone)
endif()
if(GSS_BUILD_PLUGIN_FORMATS)
  list(APPEND GSS_PLUGIN_FORMATS AU VST3)
endif()
if(NOT GSS_PLUGIN_FORMATS)
  message(FATAL_ERROR "Enable GSS_BUILD_STANDALONE and/or GSS_BUILD_PLUGIN_FORMATS.")
endif()

juce_add_plugin(GuitarStemSplit
  COMPANY_NAME "OpenAI"
  PRODUCT_NAME "${GSS_PLUGIN_NAME}"
  PLUGIN_MANUFACTURER_CODE Open
  PLUGIN_CODE Gss1
  FORMATS ${GSS_PLUGIN_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
)

target_sources(GuitarStemSplit
  PRIVATE
    plugin/Source/BackendBridge.cpp
    plugin/Source/BackendBridge.h
    plugin/Source/PluginEditor.cpp
    plugin/Source/PluginEditor.h
    plugin/Source/PluginProcessor.cpp
    plugin/Source/PluginProcessor.h
    plugin/Source/Theme.cpp
    plugin/Source/Theme.h
)

target_compile_definitions(GuitarStemSplit
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    GSS_BUNDLED_PYTHON_RELATIVE="runtime/bin/python3"
    GSS_BUNDLED_SITE_PACKAGES_RELATIVE="runtime/lib/python3.9/site-packages"
    GSS_BUNDLED_BACKEND_RELATIVE="backend/python"
    GSS_BUNDLED_MODELS_RELATIVE="backend/models"
)

target_link_libraries(GuitarStemSplit
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

function(gss_copy_directory_if_exists target source_dir destination_subdir)
  if(NOT EXISTS "${source_dir}")
    return()
  endif()
  add_custom_command(
    TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:${target}>/Contents/Resources/${destination_subdir}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${source_dir}" "$<TARGET_BUNDLE_DIR:${target}>/Contents/Resources/${destination_subdir}"
    VERBATIM
  )
endfunction()

foreach(wrapperTarget IN ITEMS GuitarStemSplit_AU GuitarStemSplit_VST3 GuitarStemSplit_Standalone)
  if(TARGET ${wrapperTarget})
    gss_copy_directory_if_exists(${wrapperTarget} "${GSS_BACKEND_DIR}" "backend/python")
    gss_copy_directory_if_exists(${wrapperTarget} "${GSS_MODELS_DIR}" "backend/models")
    gss_copy_directory_if_exists(${wrapperTarget} "${GSS_RUNTIME_DIR}" "runtime")
  endif()
endforeach()
