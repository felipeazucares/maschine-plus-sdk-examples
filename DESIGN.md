# Pac-Midi specification

Dec 18, 2026 · @Phil

## Overview

Pac-Midi turns each note Maschine+ sends into a Bank Select and Program Change message for external MIDI gear, over ALSA to DIN or USB. It lives in `plugins/pacmidi` of the maschine-plus-sdk-examples repo, built the same way as the Zacken and Spur examples (`lab_add_plugin()`, `ParamEffect`). Unlike Zacken (an instrument) and Spur (an effect), Pac-Midi outputs silence: it is a MIDI utility that drives an external synth’s bank and program changes from the notes it receives, with the note number treated as the program number and velocity ignored.

## Parameters

Twelve parameters (Pac-Midi has no editor), plus eight name knobs: Channel, Bank, Bank LSB, Output, Min Gap, Change Only, Patches/Bank and Version on the first page; Last PC, Numbering, First Patch and Name Edit on the second; and, only while Name Edit is on, Name 1–8 on a third. Four blank knobs fill the second page then, so that the eight letters share a page. Maschine+ leaves read-only parameters off its displays, so no knob that should show is marked read-only.

| Parameter | Range | Default | What it does |
| --- | --- | --- | --- |
| Channel | 1–16 | 1 | MIDI channel for every outgoing message |
| Bank | Off, 1–128 | 1 | Bank Select MSB: sends CC#0 = value − 1; Off sends no Bank Select |
| Bank LSB | Off, 0–127 | Off | Bank Select LSB: sends CC#32 = value − 1; Off sends none |
| Output | DIN, USB | DIN | Which ALSA sequencer port the messages go to |
| Last PC | -, 0–16384 | – | The number of the last note sent, as Numbering and First Patch say; turning the knob changes nothing |
| Min Gap | Off, 10, 20, 50, 100, 200, 500, 1000 ms | 100 ms | Minimum spacing between program changes; a note that arrives sooner is held and replaces any note already held |
| Change Only | Off, On | On | Suppresses a resend when output, channel, bank and program all match the last message sent |
| Version | the build's version, plus " DBG" in a `PACMIDI_DEBUG_LOG` build | – | Which build is installed; turning the knob changes nothing (#13) |
| Patches/Bank | 1–128 | 128 | How many patches the synth has in a bank; below 128, the notes run on through the banks (#12) |
| Numbering | Program, Global | Program | Whether Last PC shows the program sent or the patch counted through the banks (#11) |
| First Patch | 0, 1 | 0 | The number of the synth's first patch, for Last PC and the pads |
| Name Edit | Off, On | Off | Shows the name knobs. Off, they and the blank knobs are marked read-only and hidden, so Maschine+ leaves them off |

Channel sets which device and part hears the messages; Bank and Bank LSB set which bank a Program Change’s number is read within on that device.

## MIDI message mapping

Each note becomes up to three messages, always in this order:

1. Bank Select (CC#0 = Bank − 1) — sent only if Bank is not Off.
2. Bank Select LSB (CC#32 = Bank LSB − 1) — sent only if Bank LSB is not Off.
3. Program Change (value = the note’s pitch) — always sent.

Example: a MiniFreak’s bank 4 is CC#0 = 3, so Bank knob = 4 sends CC#0 = 3; a note at pitch 127 then sends Program Change 127.

Consecutive messages of one note are spaced by a fixed gap (coded as 2 ms, `kMessageGapNs`) so a synth does not drop a Program Change arriving in the same instant as its Bank Select — see Known limitations for the measured gap.

### Banks smaller than 128

Some devices hold fewer than 128 patches in a bank; the Zoom G11 holds 4. With **Patches/Bank** (`N`) below 128, `targetFor()` splits the note number:

- Bank Select: CC#0 = (Bank − 1) + note ÷ N, rounded down
- Program Change: the remainder of note ÷ N

With N = 4 and Bank = 1, note 9 sends CC#0 = 2 and Program Change 1. Bank Off counts as Bank 1, so a Bank Select is always sent. A note that would need CC#0 above 127 sends nothing. With Numbering at Program, Last PC shows the program sent, not the note. At N = 128 the mapping is the one above.

On the G11 in BANK mode, Bank LSB must also be set to something other than Off.

### Global numbering

With **Numbering** set to Global, Last PC and the pads show (CC#0) × Patches/Bank + program, counted from **First Patch**: with 128 per bank and First Patch 1, as on a MiniFreak, the first patch of the second bank is 129. Bank Off counts as the first bank, and Bank LSB is not counted. For the pads in Keyboard mode, Pac-Midi writes the label of each note to `pacmidi-pads.txt` at the top of the SD card when it is switched on and, from a thread of its own, whenever these knobs change (by hand or by automation), and the overlay in `custom-resources/` reads it (#11). There is one file for all instances.

Bank LSB, Patches/Bank, Numbering and First Patch are saved for each channel with its name, and come back when the channel is selected. A channel with nothing saved gets the defaults, so choosing one sets Numbering back to Program and First Patch to 0.

## Device names

Each channel can be named after the device on it (#1). Pick the channel on the first page, turn Name Edit (second page) on, then spell the name on the third, one knob to a letter: blank (shown as `_`), A–Z, 0–9 and `-`, eight letters at most. The Channel knob then reads, for example, `1 G11`.

Each channel also keeps its device’s **Bank LSB** and **Patches/Bank**. Turning either saves both for the selected channel, as does spelling its name. Choosing a channel turns them to what is saved for it, or to Off and 128 if nothing is. When a project is loaded, what is saved for its channel goes before what the project holds.

Pac-Midi saves a name as it is spelled, to `pacmidi-devices.txt` at the top of the SD card, so the names and settings are the same in every project. The name knobs are not part of a project's state. The file can also be written by hand, with lines `channel=name`, `channel.lsb=off` (or 0–127), `channel.perbank=1–128`, `channel.numbering=program` (or `global`) and `channel.first=0` (or 1), and names up to 16 characters; turning a name knob for such a channel cuts its name to what the knobs can show.

## Timing and repeat behavior

The `Pacer` class (`PacMidiMap.h`) decides, per note, whether to send now, hold, or skip — counted in audio samples, not wall-clock time.

**Min Gap** sets the minimum spacing between sends. A note that arrives sooner than the gap after the last send is held rather than dropped; if another note arrives while one is already held, the newer note replaces the older one, so a fast run of notes ends on its last note, not its first. A held note is sent once the gap elapses, checked at the top of each audio block (`takeDue()`).

**Change Only**, when On, suppresses a send whose `Key` — output, channel, bank, bank LSB and program — is identical to the last message actually sent; a genuinely new program (a different note, or the same note after the bank changed) always sends.

## Output routing

| Output | ALSA destination | Fallback |
| --- | --- | --- |
| DIN | Maschine+’s own DIN MIDI port (client “Maschine Plus”) | none — it is the device’s only DIN port |
| USB | The first USB MIDI device on the Maschine’s host port | “USB MAS+”: the Maschine’s own link to a connected computer, when no host-port device is present |

Ports are looked up by name, not client number (client numbers can change between boots). The lookup is cached: once a destination is found it is reused, and a missing destination is retried at most once a second (`retryGap()`) rather than walking every ALSA client on every note — so an unplugged USB cable costs one failed lookup a second, not one per note.

## State persistence

Pac-Midi saves its state through `lab::vst::writeState`, the same format every plug-in in this repo uses (`common/vst/State.h`), with state magic `PMID` and format version 1. The twelve parameter values are written in their table order (Last PC and Version are written too, but never restored on read — see Parameters); new parameters are meant to be added at the end of `PacMidiMap.h`’s parameter enum, so that a project saved by an older build still loads correctly in a newer one.

## Build, debug logging and test

The version is 0.4.N, where N is in `plugins/pacmidi/BUILD_NUMBER` and goes up by one each time CMake configures, as every Docker build does. Commit the file with the change that was built.

Builds the same way as Zacken and Spur: `cmake --preset maschine-plus && cmake --build --preset maschine-plus`, or the Docker flow (`docker build -t maschine-plus-sdk docker` then `docker run --rm -v "$PWD":/src maschine-plus-sdk`), producing `plugins/pacmidi/*.vst3` under `build/*/VST3/Release`.

A CMake option, `PACMIDI_DEBUG_LOG` (off by default), compiles in logging of every ALSA client and port, and every message sent, to `/run/media/mmcblk0p1/pacmidi.log` on the device’s SD card — used to confirm DIN and USB port names on a real Maschine+. Enable it with `-DPACMIDI_DEBUG_LOG=ON`. The audio thread only queues the lines in memory (`DebugLog.h`, 512 lines); a separate thread writes them to the card every 100 ms, so a slow card cannot stall the audio (#3). With the queue full, lines are dropped and the log says how many.

`tests/pacmidi_tests.cpp` tests `PacMidiMap.h`’s pure logic — parameter stepping and `messagesFor()` — with no ALSA or VST3 SDK dependency, run with `ctest --preset maschine-plus` alongside `common_tests`.

## Known limitations and open issues

From `PROGRESS.md`. Nothing is mid-flight — these are the items still open after the verified work (Docker build, VST3 validator, `ctest`, on-device load, DIN and USB output confirmed on a real MiniFreak and Mac).

| Issue | Status | Note |
| --- | --- | --- |
| MiniFreak bank 4 (CC#0 = 3) | Untested | Inferred from the mapping, not tested on hardware |
| USB to a MiniFreak on the M+ USB host port | Untested | No host-port device seen yet |
| Bank Select→PC gap measures \~200 ms | Open | Coded gap is 2 ms (`kMessageGapNs`); the mismatch is not understood |
| Debug-build hang during fast live play | Open | `logSend()`/`dumpClient()` do blocking file I/O (`fopen`/`fprintf`/`fclose` to the SD card) from `process()`, the real-time audio callback — a likely cause, not yet fixed or confirmed |
| Lua Custom Resources showing PC numbers instead of note names | Verified | `plugins/pacmidi/custom-resources/`: a Keyboard-mode patch to `PadModeHelper.lua`, confirmed on a real Maschine+ |
| Reading patch names from the MiniFreak, VE-500, G11 | Open | Each needs its own proprietary USB protocol |
| Copyright header says “inMusic NI GmbH” | Unconfirmed | Copied from the repo template; the actual owner is unconfirmed |

## Feature requests

- **Pac-Man-themed UI**: a Lua Custom Resources splash screen and panel styled after Pac-Man, in place of (or alongside) the default parameter display.
