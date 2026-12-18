# Pac-Midi progress

Pac-Midi (plugins/pacmidi): a Maschine+ VST3 plug-in that turns each note into Bank Select
(CC#0, plus CC#32 from Bank LSB) and a Program Change, sent via ALSA to DIN or USB.
Branch `pacmidi`, pushed to the fork felipeazucares/maschine-plus-sdk-examples (never to NI).

## Done and verified (2026-12-18)
- [x] Docker build, VST3 validator (47/47) and ctest (common_tests, pacmidi_tests) pass.
- [x] Plug-in loads on the Maschine+ (rescan, no failed files).
- [x] USB output reaches the Mac via "USB MAS+" (seen in MIDI Monitor: Bank Select, then PC).
- [x] DIN output changes patches on a MiniFreak (channel 1, Bank 1 = CC#0 0, PC from note).
- [x] Min Gap (default 100 ms) and Change Only (default On); a 6-minute loop of fast notes ran
      with no hang on the Maschine or the MiniFreak at 100 ms.
- [x] Review fixes: cached ALSA lookup, atomics, repo state format, defaults, queue spacing.

## Open
- [ ] MiniFreak bank 4 (CC#0 = 3): inferred, not tested.
- [ ] USB to a MiniFreak on the M+ USB host port: not tested (no host-port device seen yet).
- [ ] The Bank Select to PC gap measures about 200 ms, not the coded 2 ms: not understood.
- [ ] Earlier Maschine hang during fast live play with the DEBUG build (file writes in
      process()): cause not confirmed; the release build has not hung.
- [ ] Check Lua Custom Resources can show PC numbers instead of note names.
- [ ] Reading patch names from the MiniFreak, VE-500, G11 (proprietary USB protocols).
- [ ] Copyright header says "inMusic NI GmbH" (copied from the repo): confirm the owner.

- [x] Docker image saved to ~/Desktop/maschine-plus-sdk.tar.gz (1.6 GB, gzip test ok); not yet
      loaded on another machine, so `docker load` is unverified.

## Not done / indeterminate
- Nothing is mid-flight. PROGRESS.md and .claude/ are uncommitted.
