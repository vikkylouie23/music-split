# SoundTouch Vendor Notes

This directory contains a trimmed vendored copy of SoundTouch `2.4.0`.

Source:
- https://codeberg.org/soundtouch/soundtouch

Upstream commit used for import:
- `d994965fbbcf0f6ceeed0e72516968130c2912f0`

Retained:
- `COPYING.TXT`
- `readme.md`
- `include/` headers required by the realtime wrapper
- `source/SoundTouch/` core source files and private headers required by `gss_soundtouch`

Removed:
- upstream VCS metadata
- examples, wrappers, and command-line tools
- build-system files not used by this repo
- unused SoundTouch sources not compiled by `gss_soundtouch`
