# Pac-Midi Custom Resources overlay

Shows the Program Change number on each pad in Keyboard mode when Pac-Midi is the focused
plug-in, instead of the note name. Pac-Midi sends a note's Program Change as the note's own
pitch, unchanged (see [../../../DESIGN.md](../../../DESIGN.md)), so the pad already carries the
number it will send — this just prints it.

Built for Maschine+ OS **3.7.3**. It's a Custom Resources overlay: Lua on the SD card that
Maschine loads instead of its own built-in file, the same mechanism the SDK's own
[`AddAPluginPanel.md`](https://docs.native-instruments.com) example uses (see
`/usr/share/doc/ni-maschine-plus-lab/Examples/AddAPluginPanel.md` on the device). See #7 and #2
on the GitHub repo for the research behind this.

## What it changes

One file, `Scripts/Shared/Helpers/PadModeHelper.lua`, which is shared by every Maschine+
controller mode — not specific to the panel or to any one plug-in. Two changes from the
built-in file, both guarded by a check for Pac-Midi being the focused plug-in:

1. Adds `PadModeHelper.isPacMidiFocused()`, which checks the focused slot's module and plug-in
   name the same way the SDK's own `PanelPage.getFocusPanel()` does.
2. In `getScreenPadButtonStateKeyboardMode()`'s plain note-name branch (not the chord-set or
   user-chord branches, which are untouched), swaps the pad's label to `tostring(Key)` — the
   pad's raw MIDI note number, which is exactly the Program Change Pac-Midi will send for it —
   when Pac-Midi is focused; otherwise it falls back to the original note-name text unchanged.

Every other plug-in's Keyboard mode is unaffected.

## Install

1. Copy `Custom/3.7.3/` onto the SD card, into
   `Native Instruments/Maschine Resources/Custom/3.7.3/` (merge if you already have an overlay
   there — this adds one file under `Scripts/Shared/Helpers/`, so it only conflicts if you
   already override that same file).
2. On the device: **Settings → SYSTEM → ADVANCED → Custom Resources**, switch it on, press
   **RELOAD**.
3. Load Pac-Midi into a sound, switch the pads to Keyboard mode: each pad should show its PC
   number instead of its note name. Save your project first — a script error can restart
   Maschine (same caution as the SDK's own examples).

## Updating for a different Maschine+ OS version

This overlay replaces the whole built-in file, so it only loads for the OS version it's named
after (Maschine reads `Custom/<version>/`, not `Custom/3.7.3/` on a different version). To port
it:

1. On the device, with that OS version running: **Settings → SYSTEM → ADVANCED → Custom
   Resources → EXPORT**, then pull
   `Native Instruments/Maschine Resources/Built-in/<version>/Scripts/Shared/Helpers/PadModeHelper.lua`
   off the SD card.
2. Diff it against `Custom/3.7.3/Scripts/Shared/Helpers/PadModeHelper.lua` here to find where NI
   moved things, then re-apply the same two changes (the diff against *this repo's* unmodified
   3.7.3 copy, not shipped here, is exactly the "Pac-Midi patch" comments in the file).
3. Put the result under a new `Custom/<version>/Scripts/Shared/Helpers/` folder.

## Caveats

- Full-file overlay, not a small patch: if NI changes `PadModeHelper.lua` in a future OS update,
  this file silently stops applying that update's changes until it's re-ported (above). The
  SDK's own panel example avoids this for the three files *it* touches by patching added lines
  into the current built-in copy instead — not done here because the one line this overlay needs
  to change sits inside a `local` function, not reachable from outside the file.
- The plug-in-name check is a plain string match on `"pac-midi"` (Pac-Midi's name, lower-cased).
  Renaming the plug-in's `kName` in `PacMidi.cpp` would need the same rename here.
