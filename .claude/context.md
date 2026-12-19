# Session Context

## Current Work
Pac-Midi (plugins/pacmidi) is done and merged: PR #10 -> `main` (33ee08b, 2026-12-19). The
`pacmidi` branch is deleted (local + fork). Everything now lives on `main`; no feature branch
in flight.

## Recent Changes
Merged into main: plugins/pacmidi/ (PacMidi.cpp, PacMidiMap.h, CMakeLists.txt), tests/pacmidi_tests.cpp,
DESIGN.md, plugins/pacmidi/custom-resources/ (Built-in/3.7.3 + Custom/3.7.3 copies of
PadModeHelper.lua, README.md), THIRD-PARTY-NOTICES.txt (NI attribution), PROGRESS.md.

## Stable Features
Bank Select + PC over DIN (client "Maschine Plus") and USB ("USB MAS+" fallback, host-port
device preferred). Min Gap 100 ms default, Change Only On default. State uses
lab::vst::writeState (magic PMID). Debug build option PACMIDI_DEBUG_LOG logs to the SD card.
Keyboard-mode PC-number overlay verified working on a real Maschine+ (plugins/pacmidi/custom-resources/).

## Open Issues
#1 enhancement - Show which device a channel addresses
#2 enhancement - Pac-Man-themed splash screen and panel (Lua)
#3 bug - Debug-build hang during fast live play (blocking file I/O in process())
#4 bug - Bank Select->PC gap measures ~200ms, not the coded 2ms
#5 question - Verify MiniFreak bank 4 (CC#0 = 3)
#6 question - Verify USB output on the M+ USB host port
#8 enhancement - Read patch names from the MiniFreak, VE-500, G11
#9 question - Confirm the copyright header's owner
(#7 closed, verified this session.)

## Build
docker build -t maschine-plus-sdk docker   (SDK .sh installer must be in docker/, gitignored)
docker run --rm -v "$PWD":/src maschine-plus-sdk     -> build/docker/VST3/Release/PacMidi.vst3
Debug: cmake --preset maschine-plus -B build/docker-debug ... -DPACMIDI_DEBUG_LOG=ON (in container)
Install: tar the bundle over ssh root@maschine-plus.local into
"/run/media/mmcblk0p1/Native Instruments/VST"; the user runs it with ! (password prompt).

## Key Patterns
SSH to the device needs the user's own interactive password entry — a tool call cannot supply
it, so any device exploration/install command must be handed to the user to run and its output
read back from a redirected file, not pasted into chat.
The on-device menu for Lua/skin overlays is **Settings > SYSTEM > ADVANCED > Scripts**; the SDK
docs call the same feature "Custom Resources" — don't confuse the two names.
PanelPage.lua (NI's own panel example) is the reference for reading a plug-in's parameters into
a Custom Resources panel: NI.DATA.ParameterCache. Reload the project after installing a plug-in:
a loaded instance keeps the old binary.

## Next Steps
1. Pick up #3 or #4 (debug-build hang / ~200ms gap) when device time allows — both need the
   real hardware to test, not just code reading.
2. #1 and #2 (per-channel device names; Pac-Man panel) are both unstarted features; #2 has its
   mechanism already sketched out from the #7 research (PanelPage.lua's ParameterCache).
3. #5, #6, #8, #9 remain open verification/admin items with no code change proposed yet.
