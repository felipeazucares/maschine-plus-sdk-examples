# Pac-Midi Custom Resources overlay

Shows on each pad in Keyboard mode, when Pac-Midi is the focused plug-in, the number of the patch
that the pad selects, as the synth shows it, instead of the note name. Pac-Midi works the numbers out
from its Bank, Patches/Bank, Numbering and First Patch knobs and writes them to
`pacmidi-pads.txt` at the top of the SD card, one line for each note; the overlay reads that file.
There is one file for all instances: with more than one Pac-Midi, the pads show the one that was
last changed or was switched on. If the file cannot be read, the pads show note numbers.

Built for Maschine+ OS **3.7.3**. It's a Custom Resources overlay: Lua on the SD card that
Maschine loads instead of its own built-in file, the same mechanism the SDK's own
`AddAPluginPanel.md` example uses (`/usr/share/doc/ni-maschine-plus-lab/Examples/AddAPluginPanel.md`
on the device). See #7 and #2 on the GitHub repo for the research behind this.

`Built-in/3.7.3/` holds the file exactly as pulled from the device (see [Provenance](#provenance))
and `Custom/3.7.3/` the same file with the two changes below — `diff -u Built-in/3.7.3/... Custom/3.7.3/...`
renders the actual patch, rather than taking this README's word for what changed.

## What it changes

The pad labels come from one file, `Scripts/Shared/Helpers/PadModeHelper.lua`, which is shared by
every Maschine+ controller mode — not specific to the panel or to any one plug-in. (The splash screen
is described [below](#splash-screen): two more scripts and two pictures of Pac-Midi's own, and copies
of the built-in `MaschineControllerMH1071.lua` and `WelcomeSplashPage.txt` that `install.sh` makes on
the device.) Two changes from the built-in `PadModeHelper.lua`, both guarded by a check for Pac-Midi
being the focused plug-in:

1. Adds `PadModeHelper.isPacMidiFocused()`, which checks the focused slot's module and plug-in
   name the same way the SDK's own `PanelPage.getFocusPanel()` does, wrapped in `pcall` so a
   firmware API this overlay guessed wrong about fails safe (returns false, no Pac-Midi label)
   instead of breaking Keyboard mode for every plug-in.
2. In `getScreenPadButtonStateKeyboardMode()`'s plain note-name branch (not the chord-set or
   user-chord branches, which are untouched, nor while chord-edit is on), swaps the pad's label
   to `PadModeHelper.pacMidiLabel(Key)`, the pad's line of `pacmidi-pads.txt` (or its note
   number without the file) — when Pac-Midi is focused; otherwise it falls back to the original
   note-name text unchanged.

Every other plug-in's Keyboard mode is unaffected.

## Install

Normally: do the [Pad numbers and splash screen steps of the README](../README.md#install) (EXPORT,
`sh install.sh`, RELOAD). That installs everything below, the splash too.

To install the pad numbers only, by hand:

1. Copy the one file `Custom/3.7.3/Scripts/Shared/Helpers/PadModeHelper.lua` onto the SD card, so
   that the result is
   `Native Instruments/Maschine Resources/Custom/3.7.3/Scripts/Shared/Helpers/PadModeHelper.lua`
   (make the folders if they are not there; not `.../Custom/3.7.3/3.7.3/Scripts/...`). The rest of
   `Custom/3.7.3/` is the splash, which this way is left out. Merge if you already have an overlay
   there; it only conflicts if you already override that same file.
2. On the device: **Settings → SYSTEM → ADVANCED → Scripts** (the SDK's own docs call this
   feature "Custom Resources"; the on-device menu labels it "Scripts" — same switch-and-RELOAD
   control, confirmed on a real Maschine+), switch it on, press **RELOAD**.
3. Load Pac-Midi into a sound, switch the pads to Keyboard mode: each pad should show its PC
   number instead of its note name. Save your project first — a script error can restart
   Maschine (same caution as the SDK's own examples).

Verified working on a real Maschine+ (2026-12-19): pads show the PC number, not the note name,
when Pac-Midi is focused; the patch numbers file also works on the device (2026-12-20).

## Splash screen

The first time Pac-Midi is the focused plug-in after the scripts load, the overlay shows its splash
(#2): a 480×272 picture on each display, closed by any pad, by another page opening, or after 8
seconds. It needs the pad overlay above, which knows when Pac-Midi is focused.

Install it, with the rest of the overlay, by running `sh install.sh` in this folder, then **RELOAD**.
The splash cannot be copied on by hand, because two of its files are made on the device:
`patch-splash.sh` takes the built-in `MaschineControllerMH1071.lua` and `WelcomeSplashPage.txt`
(from **EXPORT**) and adds Pac-Midi's lines to copies in `Custom/`, so no more of NI's files are
kept here. It borrows the page slot of the first-boot welcome tour.

To remove it, delete those two files from `Custom/3.7.3/` on the SD card. Verified on a Maschine+
(2026-12-20).

## Updating for a different Maschine+ OS version

This overlay replaces the whole built-in file, so it only loads for the OS version it's named
after (Maschine reads `Custom/<version>/`, not `Custom/3.7.3/` on a different version). To port
it:

1. On the device, with that OS version running: **Settings → SYSTEM → ADVANCED → Custom
   Resources → EXPORT**, then pull
   `Native Instruments/Maschine Resources/Built-in/<version>/Scripts/Shared/Helpers/PadModeHelper.lua`
   off the SD card.
2. `diff` it against `Built-in/3.7.3/Scripts/Shared/Helpers/PadModeHelper.lua` here to see where
   NI moved things, then re-apply the same two changes (`diff Built-in/3.7.3/... Custom/3.7.3/...`
   here is exactly that patch — the "Pac-Midi patch" comments in the file mark both edits).
3. Put both the new version's pristine copy and your re-patched copy under new
   `Built-in/<version>/` and `Custom/<version>/` folders, so the next port has the same two
   files to diff.

## Provenance

Both `PadModeHelper.lua` copies here are Native Instruments / inMusic NI GmbH's own Maschine+ OS
3.7.3 firmware script, pulled off the device via its own Custom Resources EXPORT feature — not
code written for this repository. See `THIRD-PARTY-NOTICES.txt` at the repo root. `Built-in/3.7.3/`
is that file byte-for-byte unmodified (verified with `diff` against the export); `Custom/3.7.3/`
is the same file with the two changes described above, each marked with a comment naming it as
the Pac-Midi patch.

## Caveats

- Full-file overlay, not a small patch: if NI changes `PadModeHelper.lua` in a future OS update,
  this file silently stops applying that update's changes until it's re-ported (above). The
  SDK's own panel example avoids this for the three files *it* touches by patching added lines
  into the current built-in copy instead — not done here because the one line this overlay needs
  to change sits inside a `local` function, not reachable from outside the file.
- The plug-in-name check is a plain string match on `"Pac-Midi"`. Renaming the plug-in's `kName`
  in `PacMidi.cpp` would need the same rename here.
- That check identifies Pac-Midi by its *slot display name*, the same way the SDK's own
  `PanelPage.getFocusPanel()` identifies a plug-in for its panel — not by a stable plug-in
  identity. Renaming the slot (or the sound/preset it's part of) to something else would turn
  the PC display off; naming an unrelated slot "Pac-Midi" would turn it on. A firmware API for a
  stable identity may exist, but using one correctly needs verifying on the device, which this
  patch hasn't done — the display-name match is the same risk NI's own example already accepts.
- The check also looks at the *focused* slot, not necessarily the slot whose pads are actually
  playing right now — if Pac-Midi sits in a chain where focus can land on a different slot while
  its pads still drive it, the label falls back to note names even though Pac-Midi is still what
  receives the notes.
