# Session Context

## Current Work
Pac-Midi plug-in (plugins/pacmidi), branch `pacmidi`, PR #10 open (pacmidi -> main) on the
user's fork (felipeazucares/maschine-plus-sdk-examples). NEVER push to NI: origin's push URL
is disabled. Confirmed working in real use on a Maschine+ this session. Now investigating #7:
showing patch/PC info on the device's displays instead of note names.

## Recent Changes
DESIGN.md (new, committed 4c2590b): parameters, MIDI mapping, timing/repeat, output routing,
state format, build/test, known limitations, feature requests. PROGRESS.md updated with this
session's verification, PR #10, and issues #1-9 (not yet committed).

## Stable Features
Bank Select + PC over DIN (client "Maschine Plus") and USB ("USB MAS+" fallback, host-port
device preferred). Min Gap 100 ms default, Change Only On default. State uses
lab::vst::writeState (magic PMID). Debug build option PACMIDI_DEBUG_LOG logs to the SD card.

## Open Issues
#1 enhancement - Show which device a channel addresses
#2 enhancement - Pac-Man-themed splash screen and panel (Lua)
#3 bug - Debug-build hang during fast live play (blocking file I/O in process())
#4 bug - Bank Select->PC gap measures ~200ms, not the coded 2ms
#5 question - Verify MiniFreak bank 4 (CC#0 = 3)
#6 question - Verify USB output on the M+ USB host port
#7 question - Lua Custom Resources showing PC instead of note names (research in progress,
   see PROGRESS.md Open section and the comment on #7)
#8 enhancement - Read patch names from the MiniFreak, VE-500, G11
#9 question - Confirm the copyright header's owner

## Build
docker build -t maschine-plus-sdk docker   (SDK .sh installer must be in docker/, gitignored)
docker run --rm -v "$PWD":/src maschine-plus-sdk     -> build/docker/VST3/Release/PacMidi.vst3
Debug: cmake --preset maschine-plus -B build/docker-debug ... -DPACMIDI_DEBUG_LOG=ON (in container)
Install: tar the bundle over ssh root@maschine-plus.local into
"/run/media/mmcblk0p1/Native Instruments/VST"; the user runs it with ! (password prompt).

## Key Patterns
SSH to the device needs the user's own interactive password entry — a tool call cannot supply
it, so any device exploration command must be handed to the user to run (or prefixed with ! by
them) and its output pasted back.
PanelPage.lua (on-device, /usr/share/doc/ni-maschine-plus-lab/files/panel/) is the reference for
reading a plug-in's parameters into a Custom Resources panel: NI.DATA.ParameterCache.
Reload the project after installing: a loaded instance keeps the old binary.

## Next Steps
1. Back on the device: find Scripts/Shared/Pages/PageMaschine.lua (likely a different mount than
   /usr/share/doc) and grep for Keyboard-mode's pad-label logic; read AddAPluginPanel.md and the
   ni-mh1071-display README for display internals (#7).
2. Decide the fix for #3 (debug-build hang) and #4 (~200ms gap) once device time allows.
3. Get PR #10 reviewed/merged.
4. Commit this session's PROGRESS.md update.
