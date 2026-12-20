# Session Context

## Current Work
Pac-Midi (plugins/pacmidi), build 0.4.7. PRs #16-#20 merged into `main`. Nothing in flight.
Not yet reported: whether 0.4.7 (no Name Edit knob) works on the device.

## Recent Changes
Debug log off the audio thread; First Patch and per-channel Numbering; patch numbers on the
pads; splash screen; Name Edit added then removed; user guide (plugins/pacmidi/README.md);
DESIGN.md brought up to date.

## Stable Features
Bank Select + PC over DIN/USB, Min Gap, Change Only, Patches/Bank, device names, per-channel
settings, pad patch numbers and splash (both reported working on the device).

## Open Issues
#6 Verify USB output on the M+ USB host port (question)
#8 Read patch names from the MiniFreak, VE-500, G11 (enhancement)
#9 Confirm the copyright header's owner (question). No priority labels.

## Build
docker run --rm -v "$PWD":/src maschine-plus-sdk   (each configure bumps BUILD_NUMBER)
Unit test: c++ -std=c++20 -Iplugins/pacmidi tests/pacmidi_tests.cpp -o <scratch>/t
Debug variant: cmake ... -B build/docker-dbg -DPACMIDI_DEBUG_LOG=ON inside the container.
Plug-in install: see plugins/pacmidi/README.md, then Custom VSTs -> RESCAN.
Overlay and splash: sh plugins/pacmidi/custom-resources/install.sh, then Scripts RELOAD.

## Key Patterns
SSH needs the user's password: copy the command to their clipboard (pbcopy); they paste it,
then paste the password. Parameter IDs: append only. Maschine decides which read-only
knobs are hidden at plug-in load, not live; pages are 8 knobs in registration order.
PRs go to the fork felipeazucares/maschine-plus-sdk-examples, never NI's repo.
plugins/pacmidi/splash/ (user's originals) and .DS_Store: untracked, do not commit.

## Next Steps
1. User checks 0.4.7 on the device.
2. #9 (owner decision), #6 (hardware test), then #8.
