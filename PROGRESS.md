# Pac-Midi progress

Pac-Midi (plugins/pacmidi): a Maschine+ VST3 plug-in that turns each note into Bank Select
(CC#0, plus CC#32 from Bank LSB) and a Program Change, sent via ALSA to DIN or USB.
Was on branch `pacmidi` (fork felipeazucares/maschine-plus-sdk-examples, never NI); PR #10
merged into `main` (33ee08b, 2026-12-19) and the branch deleted, both locally and on the fork.
All work now lives on `main`.

## Done and verified (2026-12-18)
- [x] Docker build, VST3 validator (47/47) and ctest (common_tests, pacmidi_tests) pass.
- [x] Plug-in loads on the Maschine+ (rescan, no failed files).
- [x] USB output reaches the Mac via "USB MAS+" (seen in MIDI Monitor: Bank Select, then PC).
- [x] DIN output changes patches on a MiniFreak (channel 1, Bank 1 = CC#0 0, PC from note).
- [x] Min Gap (default 100 ms) and Change Only (default On); a 6-minute loop of fast notes ran
      with no hang on the Maschine or the MiniFreak at 100 ms.
- [x] Review fixes: cached ALSA lookup, atomics, repo state format, defaults, queue spacing.
- [x] Used in anger to record patch changes on the Maschine+: "works perfectly" (confirms the
      DIN verification above under real playing, not just a bench test).
- [x] DESIGN.md written: parameters, MIDI message mapping, timing/repeat behavior, output
      routing, state format, build/test, known limitations, feature requests. Committed (4c2590b)
      and pushed.
- [x] PR #10 opened, then merged (33ee08b): every item below and both feature requests filed as
      GitHub issues #1-9 (3 enhancement, 2 bug, 4 question); #7 since closed, verified (below).
- [x] Lua Custom Resources showing PC instead of note names (#7): verified on a real Maschine+
      (2026-12-19) — pads show the PC number, not the note name, when Pac-Midi is focused.
      `plugins/pacmidi/custom-resources/`: a Custom Resources overlay patches the built-in
      `PadModeHelper.lua` (pulled via EXPORT on OS 3.7.3); every other plug-in's Keyboard mode is
      unaffected. Hardened by a critic pass (8cdaabf, then 9c7169d): pcall-wrapped focus check,
      chord-edit excluded, pristine Built-in/3.7.3 copy shipped alongside for a real diff, NI
      attribution added to THIRD-PARTY-NOTICES.txt. On the device, this is **Settings > SYSTEM >
      ADVANCED > Scripts** (switch on, RELOAD) — the on-device label differs from the SDK docs'
      "Custom Resources" name for the same feature; the README now says so. Also answers the
      Pac-Man panel (#2) via `PanelPage.lua`'s own `ParameterCache` mechanism, documented in the
      same research (see #7 comments).

## Open
- [ ] MiniFreak bank 4 (CC#0 = 3): inferred, not tested. (#5)
- [ ] USB to a MiniFreak on the M+ USB host port: not tested (no host-port device seen yet). (#6)
- [ ] The Bank Select to PC gap measures about 200 ms, not the coded 2 ms: not understood. (#4)
- [ ] Earlier Maschine hang during fast live play with the DEBUG build (file writes in
      process()): cause not confirmed; the release build has not hung. (#3)
- [ ] Reading patch names from the MiniFreak, VE-500, G11 (proprietary USB protocols). (#8)
- [ ] Copyright header says "inMusic NI GmbH" (copied from the repo): confirm the owner. (#9)
- [ ] Show which device a channel addresses (#1): not started.
- [ ] Pac-Man-themed splash screen and panel via Lua (#2): not started; see the #7 note above for
      the panel mechanism it would use.

- [x] Docker image saved to ~/Desktop/maschine-plus-sdk.tar.gz (1.6 GB, gzip test ok); not yet
      loaded on another machine, so `docker load` is unverified.

## Not done / indeterminate
- Nothing is mid-flight. Working tree on `main` is clean.
