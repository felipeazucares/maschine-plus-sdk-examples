# Pac-Midi progress

Pac-Midi (plugins/pacmidi): a Maschine+ VST3 plug-in that turns each note into Bank Select
(CC#0, plus CC#32 from Bank LSB) and a Program Change, sent via ALSA to DIN or USB.
Was on branch `pacmidi` (fork felipeazucares/maschine-plus-sdk-examples, never NI); PR #10
merged into `main` (33ee08b, 2026-12-19) and the branch deleted, both locally and on the fork.
Later work goes through a branch and a PR into `main`.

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
- [x] Zoom G11 Bank Select researched (#12): BANK program-change-receive mode needs CC#32
      present (any value) before it responds at all, and even then addresses only 4 patches per
      Bank Select value (the G11's own "bank" = 4 patch memories, 125 banks = 500 patches
      exactly, per its manual) -- not the usual ~128. Confirmed on real hardware. A genuine gap
      in Pac-Midi's one-note-per-patch model for devices like this, not a bug in what Pac-Midi
      sends; filed as #12 with the full reasoning.
- [x] Version parameter added (#13): a new read-only 8th parameter shows the build's version
      (`LAB_PLUGIN_VERSION`), or the same text plus " DBG" in a `PACMIDI_DEBUG_LOG` build --
      previously the only way to tell was SSH + `strings | grep pacmidi.log`. Test-first
      (`tests/pacmidi_tests.cpp`), critiqued (6 findings: wrong registration order displacing
      Min Gap/Change Only, a parameter-change leak that could desync it, a too-narrow test, a
      stale DESIGN.md table, a self-contradicting comment, an unnamed magic index -- all applied
      and re-confirmed resolved), verified green (`docker run --rm -v "$PWD":/src
      maschine-plus-sdk`: validator 47/47, common_tests + pacmidi_tests both pass). Not yet
      installed/checked on the real device.
- [x] Docker image loaded from ~/Desktop/maschine-plus-sdk.tar.gz on this machine and used for
      the above build -- `docker load` now verified, not just the save.
- [x] `cmake`, `ninja`, `poppler` installed via Homebrew on the Mac doing this work (needed for
      the Docker build path and for reading a PDF manual respectively); no SDK `host` preset
      here, since this machine has only Xcode Command Line Tools, not full Xcode.
- [x] Patches/Bank parameter (#12), 2026-12-19, PR #14 merged into `main` (282db7c), #12 closed: 1-128,
      default 128 (unchanged behaviour). Below 128 the note splits into CC#0 and PC; Bank Off
      counts from bank 1; a note past CC#0 127 sends nothing; Last PC shows the program sent.
      Test-first. Critic: Opus (stronger than the Sonnet worker, below the Fable tier; no override
      set): 6 low findings, all applied (the double `targetFor()` call was kept on purpose).
      Docker build: validator 47/47, common_tests + pacmidi_tests pass. User reports it
      "works great" on hardware (2026-12-19).
- [x] Version knob fixed (#13), 2026-12-19: Maschine+ leaves read-only parameters off its
      displays (so Last PC had never appeared either). Version is now an ordinary knob whose two
      choices read the same; confirmed working on the device by the user.
- [x] Numbering (#11, Last PC only) and device names (#1), 2026-12-19, on branch
      `names-and-numbering`, merged into `main` by PR #15 (cb0344c). Last PC is now on knob page 2 with Numbering
      (Program/Global); channel names come from `pacmidi-devices.txt` on the SD card.
      Test-first. Critic: Opus (stronger than the Sonnet worker, below the Fable tier; no override
      set): 10 findings (3 medium, 7 low), applied except two: Last PC keeps kCanAutomate (it
      might be hidden again without it), and the name width is only documented. Docker build:
      validator 47/47, common_tests + pacmidi_tests pass. Not yet checked on the device.
- [x] Name knobs and per-channel settings (#1), 2026-12-19, merged in PR #15 (cb0344c), which closed #1 and #13: page 2 spells the
      selected channel's name (8 letters); its name, Bank LSB and Patches/Bank are saved by the
      plug-in to `pacmidi-devices.txt`. Last PC and Numbering moved to page 3. The version is now
      0.4.N, counting up each configure (0.4.2). Docker build: validator 47/47, both test
      programs pass. User reports "all good" on the device. Not run through the critic.
- [x] Keyboard mode on 0.4.2: the pads would not go below 11 because the group's root note was B-2
      (note 11), with OCTAVE- greyed out. SEMITONE- down to C-2 reaches 0; a Maschine setting, not
      a Pac-Midi fault (advice given, result not reported).
- [x] Debug build's file writes moved off the audio thread (#3), 2026-12-20, branch
      `debug-log-thread`, merged into `main` by PR #16 (9f34fc7): `DebugLog.h` queues up to 512 lines without blocking
      and a normal-priority thread writes them every 100 ms; the release build does not compile it.
      Test-first. Critic: Opus (stronger than the Sonnet worker, below the Fable tier; no override
      set): 7 low/medium findings, all applied, except the per-instance tag suggested in one (the
      old log had none). Tests also pass under the thread sanitizer on the Mac. Docker debug and
      release builds: validator 47/47, tests pass. Build 0.4.3. Not yet run on the device, so it
      is not confirmed that this was the cause of the hang.
- [x] Name Edit knob and patch numbers on the pads (#11), 2026-12-20, branch `naming-toggle`: Name
      Edit (default Off) shows the letter knobs, now on the last page; First Patch (0/1) added;
      Numbering and First Patch saved per channel; the pad overlay reads the labels Pac-Midi writes
      to `pacmidi-pads.txt`. Build 0.4.6. Test-first. Critic: Opus (stronger than the Sonnet
      worker, below the Fable tier; no override set): 11 findings and some test gaps. Applied,
      except: live page redraw needs a device check, instances share one pad file, the blank
      knobs can be automated (removing that might hide them); a channel with nothing saved going
      back to Program is documented. Docker debug and release builds: validator 47/47, tests pass;
      unit tests pass under the thread sanitizer and the overlay under Lua 5.1 on the Mac side.
      User reports it "works brilliantly" on the Maschine+ (2026-12-20).
- [x] PR #17 (patch numbers on the pads, Name Edit) merged into `main` (49d1edb), closing #11.
- [x] Splash screen (#2), 2026-12-20, merged into `main` by PR #18 (097c87b): shown the first time Pac-Midi is
      focused after the scripts load; installed with `custom-resources/install.sh`, which adds its
      lines to copies of the device's own controller script and stylesheet. User reports it "works
      brilliantly" on the Maschine+. Checked against stand-ins under Lua 5.1 and busybox. Not run
      through a critic.
- [x] Name Edit knob removed, 2026-12-20, merged into `main` by PR #19 (b9cba66), build 0.4.7: Maschine+ did
      not show or hide knobs when it was turned, nor after reloading the project (user report), so
      the name knobs are now always on page 3. Its saved-state slot is kept (`kUnused`). Docker
      build: validator 47/47, tests pass. Not yet reported as checked on the device.
- [x] Closed at the user's request, 2026-12-20: #2 (splash done, Pac-Man panel not to be built),
      #3 (fix merged, debug build never tried on the device) and #5 (MiniFreak bank 4; no test
      result was reported).
- [x] Docs, 2026-12-20, merged into `main` by PR #20 (6df972a): user guide added (`plugins/pacmidi/README.md`) and
      `DESIGN.md` brought up to date. The README's install steps were not run from scratch.
- [x] Plug-in thumbnail tried and dropped, 2026-12-20: Maschine+ showed neither a
      `NI Resources/image/pac-midi/` picture set nor a VST3 snapshot in the bundle for Pac-Midi's
      module-view thumbnail. An overlay patch was not investigated. No repo changes kept.

## Open
- [ ] USB to a MiniFreak on the M+ USB host port: not tested (no host-port device seen yet). (#6)
- [ ] Reading patch names from the MiniFreak, VE-500, G11 (proprietary USB protocols). (#8)
- [x] Copyright header confirmed: LICENSE.txt and all 59 source files use "Copyright (c) 2026 inMusic NI GmbH"; original SDK author was an NI employee (vincenzo.pacella@native-instruments.de). Closed #9.
- [ ] Not separately confirmed on the device: whether Last PC gets recorded as automation, and
      whether a reloaded project's old knob values can overwrite a newer saved name or setting.
- [ ] Build 0.4.7: seen running on the device (photo, 2026-12-20: Version 0.4.7, three knob pages);
      the name knobs on page 3 have not been reported as checked.
- [ ] Artwork test files on the device (`NI Resources/image/pac-midi/`, and `Contents/Resources/
      Snapshots/` in the installed PacMidi.vst3): removal command given, not confirmed run.
