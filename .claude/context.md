# Session Context

## Current Work
Pac-Midi (plugins/pacmidi). `remove-name-edit` (build 0.4.7) drops the Name Edit knob, with a PR
to `main`; not yet reported as checked on the device.

## Recent Changes
Merged: #16 (debug log off the audio thread), #17 (First Patch, per-channel Numbering, pad
labels), #18 (splash, custom-resources/install.sh).
plugins/pacmidi/splash/ (the user's original) and .DS_Store files: untracked, do not commit.

## Stable Features
Bank Select + PC over DIN/USB, Min Gap, Change Only, Patches/Bank, device names, per-channel
settings, Keyboard-mode patch numbers.

## Open Issues
#6 USB host port - #8 patch names - #9 copyright owner. No priority labels.

## Build
docker run --rm -v "$PWD":/src maschine-plus-sdk   (each configure bumps BUILD_NUMBER)
Unit test: c++ -std=c++20 -Iplugins/pacmidi tests/pacmidi_tests.cpp -o <scratch>/t
Debug variant: cmake ... -B build/docker-dbg -DPACMIDI_DEBUG_LOG=ON inside the container.
Install: tar -C build/docker/VST3/Release -cf - PacMidi.vst3 | ssh root@maschine-plus.local
  'tar -o -C "/run/media/mmcblk0p1/Native Instruments/VST" -xf - && sync', then RESCAN.

## Key Patterns
SSH needs the user's password: hand them the commands. Parameter IDs: append only.
Maschine hides read-only parameters (decided at plug-in load, not live); pages are 8 knobs in registration order.
Overlay: sh plugins/pacmidi/custom-resources/install.sh, then Scripts RELOAD.
PRs go to the fork felipeazucares/maschine-plus-sdk-examples, never NI's repo.

## Next Steps
1. User checks 0.4.7 on the device; merge the PR when asked.
2. #6, #9; then #8.
