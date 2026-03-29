# Project Resources

## Repository Roots

- [CHANGELOG.md](/Users/mac/Documents/Guitar%20Split%20AI/CHANGELOG.md)
  release notes and notable checkpoints
- [CONTEXT_SUMMARY.md](/Users/mac/Documents/Guitar%20Split%20AI/CONTEXT_SUMMARY.md)
  short handoff summary
- [PROJECT_CONTEXT.md](/Users/mac/Documents/Guitar%20Split%20AI/PROJECT_CONTEXT.md)
  fuller handoff / resume document
- [README.md](/Users/mac/Documents/Guitar%20Split%20AI/README.md)
  setup, build, and baseline project overview
- [CMakeLists.txt](/Users/mac/Documents/Guitar%20Split%20AI/CMakeLists.txt)
  standalone build definition and vendored SoundTouch integration

## App Source

- [plugin/Source](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source)
  JUCE standalone app source

Important app files:

- [plugin/Source/PluginEditor.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginEditor.cpp)
- [plugin/Source/PluginEditor.h](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginEditor.h)
- [plugin/Source/PluginProcessor.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginProcessor.cpp)
- [plugin/Source/PluginProcessor.h](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/PluginProcessor.h)
- [plugin/Source/BackendBridge.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/BackendBridge.cpp)
- [plugin/Source/WaveformOverview.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/WaveformOverview.cpp)
- [plugin/Source/StemLaneView.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/StemLaneView.cpp)
- [plugin/Source/RealtimeTimeStretchAudioSource.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/RealtimeTimeStretchAudioSource.cpp)
- [plugin/Source/Theme.cpp](/Users/mac/Documents/Guitar%20Split%20AI/plugin/Source/Theme.cpp)

## Python Backend

- [python/guitar_stem_split](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split)
  offline separation backend package

Important backend files:

- [python/guitar_stem_split/cli.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/cli.py)
- [python/guitar_stem_split/pipeline.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/pipeline.py)
- [python/guitar_stem_split/history.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/history.py)
- [python/guitar_stem_split/config.py](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/config.py)
- [python/guitar_stem_split/models](/Users/mac/Documents/Guitar%20Split%20AI/python/guitar_stem_split/models)

## Models

- [models/demucs](/Users/mac/Documents/Guitar%20Split%20AI/models/demucs)
  HTDemucs cache/bundle location
- [models/bandsplit](/Users/mac/Documents/Guitar%20Split%20AI/models/bandsplit)
  local lead/rhythm checkpoint location
- [models/siren](/Users/mac/Documents/Guitar%20Split%20AI/models/siren)
  additional model asset area currently present in repo

## Vendored Third-Party Code

- [third_party/soundtouch](/Users/mac/Documents/Guitar%20Split%20AI/third_party/soundtouch)
  trimmed vendored `SoundTouch 2.4.0`

Supporting notes:

- [third_party/soundtouch/VENDORED.md](/Users/mac/Documents/Guitar%20Split%20AI/third_party/soundtouch/VENDORED.md)
- [third_party/soundtouch/COPYING.TXT](/Users/mac/Documents/Guitar%20Split%20AI/third_party/soundtouch/COPYING.TXT)

## Build and Runtime Assets

- [runtime](/Users/mac/Documents/Guitar%20Split%20AI/runtime)
  bundled Python runtime and site-packages
- [plugin_build](/Users/mac/Documents/Guitar%20Split%20AI/plugin_build)
  current local build output
- [plugin_build/GuitarStemSplit_artefacts/Standalone/Guitar Stem Split.app](/Users/mac/Documents/Guitar%20Split%20AI/plugin_build/GuitarStemSplit_artefacts/Standalone/Guitar%20Stem%20Split.app)
  latest standalone app artifact

## Scripts

- [scripts/build_standalone.sh](/Users/mac/Documents/Guitar%20Split%20AI/scripts/build_standalone.sh)
- [scripts/build_macos.sh](/Users/mac/Documents/Guitar%20Split%20AI/scripts/build_macos.sh)
- [scripts/package_runtime.sh](/Users/mac/Documents/Guitar%20Split%20AI/scripts/package_runtime.sh)
- [scripts/run_tests.sh](/Users/mac/Documents/Guitar%20Split%20AI/scripts/run_tests.sh)
- [scripts/restore_standalone_baseline.sh](/Users/mac/Documents/Guitar%20Split%20AI/scripts/restore_standalone_baseline.sh)

## Tests and Tools

- [tests](/Users/mac/Documents/Guitar%20Split%20AI/tests)
  Python regression tests
- [tools/gss_preview_smoke.cpp](/Users/mac/Documents/Guitar%20Split%20AI/tools/gss_preview_smoke.cpp)
  preview playback smoke
- [tools/gss_realtime_stretch_smoke.cpp](/Users/mac/Documents/Guitar%20Split%20AI/tools/gss_realtime_stretch_smoke.cpp)
  realtime stretch smoke

## Historical / Generated Areas

- [artifacts](/Users/mac/Documents/Guitar%20Split%20AI/artifacts)
  local repro and experiment output
- [releases](/Users/mac/Documents/Guitar%20Split%20AI/releases)
  saved standalone release/baseline payloads
