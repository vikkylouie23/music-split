cmake_minimum_required(VERSION 3.22)
project(GuitarStemSplit VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment target")

option(GSS_FETCH_JUCE "Download JUCE with FetchContent when JUCE_DIR is not set." ON)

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
set(GSS_BACKEND_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Music-Source-Separation-Training" CACHE PATH "Third-party backend inference repo to bundle")
set(GSS_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/runtime" CACHE PATH "Python runtime directory to bundle")

juce_add_binary_data(GssUiResources
  SOURCES
  assets/fonts/InterRegular.ttf
  assets/fonts/InterMedium.ttf
  assets/fonts/InterSemiBold.ttf
  assets/fonts/InterBold.ttf
  assets/icons/icon_play.svg
  assets/icons/icon_pause.svg
  assets/icons/icon_stop.svg
  assets/icons/icon_loop.svg
  assets/icons/icon_return.svg
  assets/icons/icon_search.svg
  assets/icons/icon_more.svg
)

add_library(gss_soundtouch STATIC
  third_party/soundtouch/source/SoundTouch/AAFilter.cpp
  third_party/soundtouch/source/SoundTouch/cpu_detect_x86.cpp
  third_party/soundtouch/source/SoundTouch/FIFOSampleBuffer.cpp
  third_party/soundtouch/source/SoundTouch/FIRFilter.cpp
  third_party/soundtouch/source/SoundTouch/InterpolateCubic.cpp
  third_party/soundtouch/source/SoundTouch/InterpolateLinear.cpp
  third_party/soundtouch/source/SoundTouch/InterpolateShannon.cpp
  third_party/soundtouch/source/SoundTouch/PeakFinder.cpp
  third_party/soundtouch/source/SoundTouch/RateTransposer.cpp
  third_party/soundtouch/source/SoundTouch/SoundTouch.cpp
  third_party/soundtouch/source/SoundTouch/TDStretch.cpp
)

target_include_directories(gss_soundtouch
  PUBLIC
    third_party/soundtouch/include
)

target_compile_definitions(gss_soundtouch
  PRIVATE
    SOUNDTOUCH_FLOAT_SAMPLES=1
)

juce_add_plugin(GuitarStemSplit
  COMPANY_NAME "OpenAI"
  PRODUCT_NAME "${GSS_PLUGIN_NAME}"
  PLUGIN_MANUFACTURER_CODE Open
  PLUGIN_CODE Gss1
  FORMATS Standalone VST3 AU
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
    plugin/Source/Icons.cpp
    plugin/Source/Icons.h
    plugin/Source/PluginEditor.cpp
    plugin/Source/PluginEditor.h
    plugin/Source/MacWindowStyling.h
    plugin/Source/MacWindowStyling.mm
    plugin/Source/MetronomeAudioSource.cpp
    plugin/Source/MetronomeAudioSource.h
    plugin/Source/PluginProcessor.cpp
    plugin/Source/PluginProcessor.h
    plugin/Source/RealtimeTimeStretchAudioSource.cpp
    plugin/Source/RealtimeTimeStretchAudioSource.h
    plugin/Source/SplitConfigurationDialog.cpp
    plugin/Source/SplitConfigurationDialog.h
    plugin/Source/UrlImportDialog.cpp
    plugin/Source/UrlImportDialog.h
    plugin/Source/Theme.cpp
    plugin/Source/Theme.h
    plugin/Source/StemLaneView.cpp
    plugin/Source/StemLaneView.h
    plugin/Source/Strings.cpp
    plugin/Source/Strings.h
    plugin/Source/TrackDatabase.cpp
    plugin/Source/TrackDatabase.h
    plugin/Source/WaveformOverview.cpp
    plugin/Source/WaveformOverview.h
)

target_compile_definitions(GuitarStemSplit
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    GSS_BUNDLED_PYTHON_RELATIVE="runtime/bin/python3"
    GSS_BUNDLED_SITE_PACKAGES_RELATIVE="runtime/lib"
    GSS_BUNDLED_BACKEND_RELATIVE="backend/python"
    GSS_BUNDLED_MODELS_RELATIVE="backend/models"
)

target_link_libraries(GuitarStemSplit
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
    gss_soundtouch
    GssUiResources
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

# Keep all three bundles self-contained. A Python-only change must also
# trigger the POST_BUILD sync, even when the shared C++ library is current.
file(GLOB_RECURSE GSS_BACKEND_INPUTS CONFIGURE_DEPENDS
  "${GSS_BACKEND_DIR}/*.py" "${GSS_MODELS_DIR}/*.json" "${GSS_MODELS_DIR}/*.th"
  "${GSS_MODELS_DIR}/*.ckpt" "${GSS_MODELS_DIR}/*.yaml" "${GSS_BACKEND_THIRD_PARTY_DIR}/*.py")
function(gss_bundle_directory target source_dir destination_subdir)
  if(NOT IS_DIRECTORY "${source_dir}")
    message(FATAL_ERROR "Missing bundle resource directory: ${source_dir}")
  endif()
  set(dest "$<TARGET_BUNDLE_DIR:${target}>/Contents/Resources/${destination_subdir}")
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${dest}"
    COMMAND /usr/bin/rsync -a --delete --delete-excluded --exclude=.git --exclude=__pycache__
            --exclude=*.pyc --exclude=.DS_Store "${source_dir}/" "${dest}/"
    VERBATIM)
endfunction()

foreach(format Standalone VST3 AU)
  set(target GuitarStemSplit_${format})
  set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${GSS_BACKEND_INPUTS}")
  gss_bundle_directory(${target} "${GSS_BACKEND_DIR}" "backend/python")
  gss_bundle_directory(${target} "${GSS_MODELS_DIR}" "backend/models")
  gss_bundle_directory(${target} "${GSS_BACKEND_THIRD_PARTY_DIR}" "backend/third_party/Music-Source-Separation-Training")
  gss_bundle_directory(${target} "${GSS_RUNTIME_DIR}" "runtime")
  # The linker signs the binary before our resources are added. Seal the
  # completed local bundle, including the embedded interpreter, for testing.
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND /usr/bin/codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:${target}>"
    COMMAND /usr/bin/codesign --verify --deep --strict "$<TARGET_BUNDLE_DIR:${target}>"
    VERBATIM)
endforeach()

add_executable(gss_preview_smoke
  tools/gss_preview_smoke.cpp
  plugin/Source/Icons.cpp
  plugin/Source/Icons.h
  plugin/Source/PluginEditor.cpp
  plugin/Source/PluginEditor.h
  plugin/Source/MacWindowStyling.h
  plugin/Source/MacWindowStyling.mm
  plugin/Source/MetronomeAudioSource.cpp
  plugin/Source/MetronomeAudioSource.h
  plugin/Source/PluginProcessor.cpp
  plugin/Source/PluginProcessor.h
  plugin/Source/RealtimeTimeStretchAudioSource.cpp
  plugin/Source/RealtimeTimeStretchAudioSource.h
  plugin/Source/SplitConfigurationDialog.cpp
  plugin/Source/SplitConfigurationDialog.h
  plugin/Source/UrlImportDialog.cpp
  plugin/Source/UrlImportDialog.h
  plugin/Source/BackendBridge.cpp
  plugin/Source/BackendBridge.h
  plugin/Source/Theme.cpp
  plugin/Source/Theme.h
  plugin/Source/StemLaneView.cpp
  plugin/Source/StemLaneView.h
  plugin/Source/Strings.cpp
  plugin/Source/Strings.h
  plugin/Source/TrackDatabase.cpp
  plugin/Source/TrackDatabase.h
  plugin/Source/WaveformOverview.cpp
  plugin/Source/WaveformOverview.h
)

target_compile_definitions(gss_preview_smoke
  PRIVATE
    JucePlugin_Build_Standalone=1
    JucePlugin_Name="Guitar Stem Split"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    GSS_BUNDLED_PYTHON_RELATIVE="runtime/bin/python3"
    GSS_BUNDLED_SITE_PACKAGES_RELATIVE="runtime/lib"
    GSS_BUNDLED_BACKEND_RELATIVE="backend/python"
    GSS_BUNDLED_MODELS_RELATIVE="backend/models"
)

target_link_libraries(gss_preview_smoke
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
    gss_soundtouch
    GssUiResources
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

add_executable(gss_realtime_stretch_smoke
  tools/gss_realtime_stretch_smoke.cpp
  plugin/Source/RealtimeTimeStretchAudioSource.cpp
  plugin/Source/RealtimeTimeStretchAudioSource.h
)

target_link_libraries(gss_realtime_stretch_smoke
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
    gss_soundtouch
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

add_executable(gss_metronome_smoke
  tools/gss_metronome_smoke.cpp
  plugin/Source/MetronomeAudioSource.cpp
  plugin/Source/MetronomeAudioSource.h
)

target_link_libraries(gss_metronome_smoke
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

add_executable(gss_editor_preview_diagnose
  tools/gss_editor_preview_diagnose.cpp
  plugin/Source/Icons.cpp
  plugin/Source/Icons.h
  plugin/Source/PluginEditor.cpp
  plugin/Source/PluginEditor.h
  plugin/Source/MacWindowStyling.h
  plugin/Source/MacWindowStyling.mm
  plugin/Source/MetronomeAudioSource.cpp
  plugin/Source/MetronomeAudioSource.h
  plugin/Source/PluginProcessor.cpp
  plugin/Source/PluginProcessor.h
  plugin/Source/RealtimeTimeStretchAudioSource.cpp
  plugin/Source/RealtimeTimeStretchAudioSource.h
  plugin/Source/SplitConfigurationDialog.cpp
  plugin/Source/SplitConfigurationDialog.h
  plugin/Source/UrlImportDialog.cpp
  plugin/Source/UrlImportDialog.h
  plugin/Source/BackendBridge.cpp
  plugin/Source/BackendBridge.h
  plugin/Source/Theme.cpp
  plugin/Source/Theme.h
  plugin/Source/StemLaneView.cpp
  plugin/Source/StemLaneView.h
  plugin/Source/Strings.cpp
  plugin/Source/Strings.h
  plugin/Source/TrackDatabase.cpp
  plugin/Source/TrackDatabase.h
  plugin/Source/WaveformOverview.cpp
  plugin/Source/WaveformOverview.h
)

target_compile_definitions(gss_editor_preview_diagnose
  PRIVATE
    JucePlugin_Build_Standalone=1
    JucePlugin_Name="Guitar Stem Split"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    GSS_BUNDLED_PYTHON_RELATIVE="runtime/bin/python3"
    GSS_BUNDLED_SITE_PACKAGES_RELATIVE="runtime/lib"
    GSS_BUNDLED_BACKEND_RELATIVE="backend/python"
    GSS_BUNDLED_MODELS_RELATIVE="backend/models"
)

target_link_libraries(gss_editor_preview_diagnose
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
    gss_soundtouch
    GssUiResources
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

add_executable(gss_ui_snapshot
  tools/gss_ui_snapshot.cpp
  plugin/Source/Icons.cpp
  plugin/Source/Icons.h
  plugin/Source/PluginEditor.cpp
  plugin/Source/PluginEditor.h
  plugin/Source/MacWindowStyling.h
  plugin/Source/MacWindowStyling.mm
  plugin/Source/MetronomeAudioSource.cpp
  plugin/Source/MetronomeAudioSource.h
  plugin/Source/PluginProcessor.cpp
  plugin/Source/PluginProcessor.h
  plugin/Source/RealtimeTimeStretchAudioSource.cpp
  plugin/Source/RealtimeTimeStretchAudioSource.h
  plugin/Source/SplitConfigurationDialog.cpp
  plugin/Source/SplitConfigurationDialog.h
  plugin/Source/UrlImportDialog.cpp
  plugin/Source/UrlImportDialog.h
  plugin/Source/BackendBridge.cpp
  plugin/Source/BackendBridge.h
  plugin/Source/Theme.cpp
  plugin/Source/Theme.h
  plugin/Source/StemLaneView.cpp
  plugin/Source/StemLaneView.h
  plugin/Source/Strings.cpp
  plugin/Source/Strings.h
  plugin/Source/TrackDatabase.cpp
  plugin/Source/TrackDatabase.h
  plugin/Source/WaveformOverview.cpp
  plugin/Source/WaveformOverview.h
)

target_compile_definitions(gss_ui_snapshot
  PRIVATE
    JucePlugin_Build_Standalone=1
    JucePlugin_Name="Guitar Stem Split"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    GSS_BUNDLED_PYTHON_RELATIVE="runtime/bin/python3"
    GSS_BUNDLED_SITE_PACKAGES_RELATIVE="runtime/lib"
    GSS_BUNDLED_BACKEND_RELATIVE="backend/python"
    GSS_BUNDLED_MODELS_RELATIVE="backend/models"
)

target_link_libraries(gss_ui_snapshot
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_dsp
    gss_soundtouch
    GssUiResources
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)
