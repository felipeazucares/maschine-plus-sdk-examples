# Session Context

## Current Work
Pac-Midi (plugins/pacmidi) on `main`, nothing in flight on a branch. Latest commit 77931be adds
a read-only Version parameter (#13) -- build-verified, install command handed to the user this
session but not confirmed run before the session ended.

## Recent Changes
plugins/pacmidi/PacMidi.cpp, PacMidiMap.h (8th parameter, kVersion), tests/pacmidi_tests.cpp
(invariant test), DESIGN.md (parameter table + state section), PROGRESS.md. Also researched and
filed #11 (bank-inclusive patch display) and #12 (Zoom G11 bank-addressing limit, confirmed on
hardware). Local Homebrew installs this session: cmake, ninja, poppler (for the Docker build
path and reading a PDF manual) -- this machine has only Xcode CLT, not full Xcode, so the SDK's
`host` preset doesn't work here; use Docker.

## Stable Features
Bank Select + PC over DIN/USB, Min Gap, Change Only, state format (lab::vst, magic PMID).
Keyboard-mode PC-number overlay (plugins/pacmidi/custom-resources/) verified on real hardware.
Docker image at ~/Desktop/maschine-plus-sdk.tar.gz; `docker load` + build + ctest verified
working on this Mac (colima docker, aarch64, QEMU for the x86-64 validator/tests).

## Open Issues
#1 enhancement - Show which device a channel addresses
#2 enhancement - Pac-Man-themed splash screen and panel (Lua)
#3 bug - Debug-build hang during fast live play (blocking file I/O in process()) -- may have
   recurred this session; build installed at the time unconfirmed
#5 question - Verify MiniFreak bank 4 (CC#0 = 3)
#6 question - Verify USB output on the M+ USB host port
#8 enhancement - Read patch names from the MiniFreak, VE-500, G11
#9 question - Confirm the copyright header's owner
#11 enhancement - Bank-inclusive global patch numbering option
#12 bug - Zoom G11: BANK mode addresses only 4 patches per Bank value, confirmed on hardware
#13 enhancement - Version parameter: implemented, awaiting on-device install/verify

## Build
docker load -i ~/Desktop/maschine-plus-sdk.tar.gz   (image already saved; load once per machine)
docker run --rm -v "$PWD":/src maschine-plus-sdk     -> build/docker/VST3/Release/PacMidi.vst3
Install: tar -C build/docker/VST3/Release -cf - PacMidi.vst3 | ssh root@maschine-plus.local
  'tar -o -C "/run/media/mmcblk0p1/Native Instruments/VST" -xf - && sync', then on-device
  Custom VSTs -> RESCAN.

## Key Patterns
SSH needs the user's own password entry -- hand off commands, redirect output to a file, read
the file back; if the user can't select/copy TUI text, write the command to a /tmp script and
give one short `bash /tmp/foo.sh` line instead.
On-device Lua/skin overlay reload is Settings > SYSTEM > ADVANCED > Scripts (RELOAD), not
"Custom Resources" as the SDK docs call it. Plug-in install is Custom VSTs > RESCAN, separate.

## Next Steps
1. Confirm the #13 install actually happened: check the 8th knob shows a version string.
2. Then #3 (debug-build hang) is the recommended next body of work -- test-first a bounded
   non-blocking log queue, wire it into logSend()/dumpClient(), verify on hardware.
3. #5, #6, #9 remain simple verification/admin items with no code change proposed.
