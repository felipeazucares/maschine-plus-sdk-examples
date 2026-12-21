# Session Context

## Current Work
Confirmed copyright header owner for issue #9 (inMusic NI GmbH — correct per LICENSE.txt and SDK origin). Closed #9 via gh CLI. No code changes this session.

## Recent Changes
- Modified: `PROGRESS.md` — marked copyright item as complete with confirmation details

## Stable Features
- Bank Select (CC#0) + Program Change conversion from incoming notes
- DIN output via ALSA "Maschine Plus" client; USB output to first host-port device or fallback "USB MAS+"
- Min Gap timing, Change Only suppression, Patches/Bank splitting
- Custom Resources overlay: pad labels (`pacmidi-pads.txt`) + splash screen
- Per-channel device names (8 letters), Bank LSB, Patches/Bank, Numbering, First Patch saved to `pacmidi-devices.txt`
- Debug logging via separate thread (512-line queue, 100ms write interval)
- Version parameter shows build version; numbering is Program or Global

## Open Issues
- #6 — Verify USB output to a MiniFreak on the M+ USB host port (question)
- #8 — Read patch names from MiniFreak, VE-500, G11 (enhancement)

## Build
```bash
cmake --preset maschine-plus && cmake --build --preset maschine-plus
# or Docker:
docker build -t maschine-plus-sdk docker
docker run --rm -v "$PWD":/src maschine-plus-sdk
ctest --preset maschine-plus
```

## Key Patterns
- State format: magic `PMID`, version 1, written via `lab::vst::writeState` (common/vst/State.h)
- Parameters defined in `PacMidiMap.h` enum; new params appended at end for backward compat
- Device file format: `channel=name`, `channel.lsb=off|0-127`, `channel.perbank=1-128`, `channel.numbering=program|global`, `channel.first=0|1`
- Pad overlay writes labels to `pacmidi-pads.txt` at SD card root; Lua overlay reads them
- Version increments in `plugins/pacmidi/BUILD_NUMBER` each CMake configure

## Next Steps
1. Verify USB host port output with MiniFreak hardware (#6) — requires physical device
2. Check Last PC automation recording and project reload behavior on device (unconfirmed)
3. Consider #8 if proprietary protocol docs become available for MiniFreak/VE-500/G11
