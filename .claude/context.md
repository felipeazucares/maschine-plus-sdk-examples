# Session Context

## Current Work
Pac-Midi plug-in (plugins/pacmidi), branch `pacmidi`, pushed to the user's fork
(felipeazucares/maschine-plus-sdk-examples). NEVER push to NI: origin's push URL is disabled.
Verified on a real Maschine+ and MiniFreak (DIN) this session. User is moving to another computer.

## Recent Changes
plugins/pacmidi/PacMidi.cpp, PacMidiMap.h (Pacer, Key, messagesFor), CMakeLists.txt,
tests/pacmidi_tests.cpp, tests/CMakeLists.txt, root CMakeLists.txt (Linux guard).
Latest commit 779bd3e (Min Gap, Change Only). Untracked and left alone: .DS_Store,
.devcontainer:devcontainer.json, add-pacmidi.sh. PROGRESS.md and .claude/ are new, uncommitted.

## Stable Features
Bank Select + PC over DIN (client 16 "Maschine Plus") and USB ("USB MAS+" client 20 fallback,
host-port device preferred). Min Gap 100 ms default, Change Only On default. State uses
lab::vst::writeState (magic PMID). Debug build option PACMIDI_DEBUG_LOG logs to the SD card.

## Open Issues
No GitHub issues (disabled on the fork). See PROGRESS.md "Open": bank 4, USB host MiniFreak,
~200 ms gap, debug-build hang cause, Lua PC display, patch-name reading, copyright owner.

## Build
docker build -t maschine-plus-sdk docker   (SDK .sh installer must be in docker/, gitignored)
docker run --rm -v "$PWD":/src maschine-plus-sdk     -> build/docker/VST3/Release/PacMidi.vst3
Debug: cmake --preset maschine-plus -B build/docker-debug ... -DPACMIDI_DEBUG_LOG=ON (in container)
Install: tar the bundle over ssh root@maschine-plus.local into
"/run/media/mmcblk0p1/Native Instruments/VST"; the user runs it with ! (password prompt).

## Key Patterns
Reload the project after installing: a loaded instance keeps the old binary.
Idea Space playback via MCP may need set_arranger timeline then idea_space before restart_transport.
Long commands wrap in the user's terminal: put them in a short script.
Maschine+ restarts drop the MCP and wipe the unsaved project; no persistent journal on the device.

## Next Steps
1. Copy ~/Desktop/maschine-plus-sdk.tar.gz (1.6 GB, gzip-verified) to the new computer.
2. On the new computer: clone the fork, checkout pacmidi, docker load (same CPU type) or rebuild.
3. Test MiniFreak bank 4 (Bank knob 4 = CC#0 3) and USB host-port delivery.
4. Decide on commits for PROGRESS.md and .claude/ (currently untracked).
