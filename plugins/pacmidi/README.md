# Pac-Midi

A Maschine+ plug-in that changes patches on external MIDI gear from the pads. Each note sends Bank
Select and Program Change over DIN or USB, with the note number as the program. Velocity is ignored,
and Pac-Midi makes no sound of its own.

With the optional [overlay](custom-resources/README.md), the pads in Keyboard mode show the patch
number that each one selects, and Pac-Midi shows a splash screen.

## Install

Pac-Midi is a plug-in for the Maschine+ itself: it runs on the device, and putting it there needs
only a way to copy a folder onto the SD card. The optional overlay (step 4) needs more, and says so.

**What you need**

- A Maschine+ with its SD card in. Pac-Midi was built and tried on Maschine+ OS **3.7.3**. The
  plug-in file is under 1 MB, so any free space on the card will do.
- A way to put a folder on the card: the card in your computer's card reader, or, if you have SSH
  access to the Maschine+, a command from your computer (below).
- For the optional overlay (step 4) as well: SSH access to the Maschine+, a copy of this repository,
  and a Unix-style shell on your computer (macOS or Linux, or WSL or Git Bash on Windows).
- The plug-in, either the zip from the project's
  [Releases page](https://github.com/felipeazucares/maschine-plus-sdk-examples/releases) (if there is
  one yet) or one you [build yourself](#build-from-source).

**1. Copy the plug-in onto the card.** The folder `PacMidi.vst3` goes in `Native Instruments/VST/`
at the top of the card. Make the folders if they are not there. It must end up as:

```
Native Instruments/VST/PacMidi.vst3/Contents/x86_64-linux/PacMidi.so
Native Instruments/VST/PacMidi.vst3/Contents/Resources/moduleinfo.json
```

not one `PacMidi.vst3` folder inside another. With the card in the Maschine+ it is mounted at
`/run/media/mmcblk0p1`. With SSH access you can copy it from your computer: unzip the release,
`cd` into the folder that it made (`PacMidi-<version>`, which holds `PacMidi.vst3`) and run:

```sh
tar -cf - PacMidi.vst3 |
  ssh root@maschine-plus.local 'tar -o -C "/run/media/mmcblk0p1/Native Instruments/VST" -xf - && sync'
```

**2. Rescan.** On the Maschine+, open **Settings → SYSTEM → ADVANCED**, select **Custom VSTs** and
switch it on, then press **RESCAN**. **LIST** shows what the scan found: Pac-Midi should be there,
and nothing should be listed as failed.

**3. Load it.** In the plug-in menu of a sound, Pac-Midi is under the vendor *Maschine Plus Lab*.
Page 1 of its knobs shows the **Version**. To update, copy the new folder over the old one, rescan,
remove Pac-Midi from the sound and add it again. If Version still shows the old number, restart the
Maschine+.

**4. Pad numbers and splash screen (optional).** Without this, Pac-Midi works the same, and the pads
show note names. The overlay is a set of Lua scripts that Maschine loads from the card instead of
its own: it makes the pads in Keyboard mode show each pad's patch number, and shows the splash
screen the first time Pac-Midi is focused. It is for OS **3.7.3** only: the scripts are named for
that version, and Maschine ignores them on another one (see [what to do about that](custom-resources/README.md#updating-for-a-different-maschine-os-version)).

1. On the Maschine+, run **EXPORT** once under Settings → SYSTEM → ADVANCED, so that the built-in
   scripts are on the card.
2. From a copy of this repository on your computer, run `sh plugins/pacmidi/custom-resources/install.sh`.
   It copies the overlay to the Maschine+ over SSH, so it asks for the device's password unless
   you have set up an SSH key. It adds these under
   `Native Instruments/Maschine Resources/Custom/3.7.3/`: `PadModeHelper.lua`, a changed copy of
   NI's file of that name (it **overwrites** a `PadModeHelper.lua` that is already there); Pac-Midi's
   own splash scripts and pictures; and copies of the built-in `MaschineControllerMH1071.lua` and
   `WelcomeSplashPage.txt` (made by the EXPORT) with Pac-Midi's lines added. Nothing in the
   `Built-in` folder is changed. It stops, changing nothing, if EXPORT has not been run, or if
   someone else's overlay is already in place of the controller script or the splash stylesheet.
3. Under Settings → SYSTEM → ADVANCED → **Scripts**, switch scripts on and press **RELOAD**. Save
   your project first: a script error can restart the Maschine+.

To take the overlay off again, delete those files from `Custom/3.7.3/` on the card and press
RELOAD. [custom-resources/README.md](custom-resources/README.md) says exactly what changes.

### If something does not work

| What you see | Try |
|---|---|
| Pac-Midi is not in **LIST** or the plug-in menu | **Custom VSTs** must be switched on, and RESCAN pressed after the copy. Check the path above, with no extra `PacMidi.vst3` folder inside the first. Use the Linux x86-64 build (the release zip, or the Docker build), not a macOS or Windows build |
| It is listed as failed | The copy is probably cut short: copy it again, and run `sync` or eject the card properly |
| Version shows an old number | Rescan, remove Pac-Midi from the sound and add it again, then restart the Maschine+ if it still shows the old one |
| No MIDI at the synth | **Channel** must be the synth's MIDI channel and **Output** DIN or USB, the one it is plugged into. With **Change Only** On, a patch that was sent last is not sent again |
| A channel's name or settings are not remembered | They are saved to `pacmidi-devices.txt` at the top of the card: it must be in, with room, and not write-protected |
| The pads show note names, not patch numbers | The overlay is not installed, **Scripts** is off or was not RELOADed, the OS is not 3.7.3, or the plug-in slot (or the sound or preset it is in) has been renamed from Pac-Midi. Pac-Midi must be the focused plug-in, in Keyboard mode |
| The Maschine+ restarted after RELOAD | A script failed to load. Remove the overlay files (above) and report the OS version |

## Quick start

1. [Install](#install) the plug-in, then load **Pac-Midi** into a sound.
2. Set **Channel** to the synth's MIDI channel and **Output** to DIN or USB.
3. Set **Bank**, switch the pads to Keyboard mode and press one.

The bottom note is program 0. If the pads will not go down that far, lower the group's root note to
C-2 with SEMITONE−.

## Knobs

### Page 1

| Knob | Values | Default | What it does |
|---|---|---|---|
| Channel | 1–16 | 1 | MIDI channel. Shows the device's name too, for example `1 G11` |
| Bank | Off, 1–128 | 1 | Sends CC#0 = value − 1. Off sends none |
| Bank LSB | Off, 0–127 | Off | Sends CC#32. Off sends none |
| Output | DIN, USB | DIN | DIN, or the first USB MIDI device on the Maschine+. With none, USB goes to the connected computer |
| Min Gap | Off, 10–1000 ms | 100 ms | Shortest time between patch changes. Of the notes that arrive sooner, the last one is sent |
| Change Only | Off, On | On | Does not resend the patch that was sent last |
| Patches/Bank | 1–128 | 128 | Patches in one of the synth's banks. Below 128, the notes run on into the next banks |
| Version | | | The installed build. Turning it does nothing |

### Page 2

| Knob | Values | Default | What it does |
|---|---|---|---|
| Last PC | -, 0–16384 | - | Number of the patch last sent. Turning it does nothing |
| Numbering | Program, Global | Program | **Global** uses the bank to work out the patch number |
| First Patch | 0, 1 | 0 | The number the synth gives its first patch |

The other knobs on this page are blank. They keep the name knobs together on page 3.

### Page 3

**Name 1–8** spell a name for the device on the selected channel, one letter to a knob: blank (shown
as `_`), A–Z, 0–9 and `-`.

## Setting up a device

Each channel remembers its name, Bank LSB, Patches/Bank, Numbering and First Patch. Set them once;
they come back whenever you select that channel, in every project. A channel with nothing saved
gets the defaults.

| Device | Settings |
|---|---|
| Arturia MiniFreak | Numbering **Global**, First Patch **1**. Bank 1 then starts at patch 1 and bank 2 at 129 |
| Zoom G11 (BANK mode) | Patches/Bank **4**, Bank LSB anything but Off |

## The SD card

Pac-Midi keeps two files at the top of the card:

- `pacmidi-devices.txt`: the settings of each channel. You can edit it by hand, with lines
  `channel=name`, `channel.lsb=off` (or 0–127), `channel.perbank=1–128`,
  `channel.numbering=program` (or `global`) and `channel.first=0` (or 1).
  Pac-Midi keeps the file before the last save as `pacmidi-devices.txt.bak`, and uses it if the
  file is damaged.
- `pacmidi-pads.txt`: the pad numbers, which the overlay reads. Pac-Midi rewrites it.

## Build from source

In the repository's root folder, with Docker:

```sh
docker build -t maschine-plus-sdk docker          # once; see "Build in a container" in ../../README.md
docker run --rm -v "$PWD":/src maschine-plus-sdk
```

This builds, runs the VST3 validator and runs the tests. The plug-in is then in
`build/docker/VST3/Release/PacMidi.vst3`: [install](#install) it from there, for example with

```sh
tar -C build/docker/VST3/Release -cf - PacMidi.vst3 |
  ssh root@maschine-plus.local 'tar -o -C "/run/media/mmcblk0p1/Native Instruments/VST" -xf - && sync'
```

To make a zip for a release, see [release/README.md](release/README.md).

## Limits

- All instances share one pad file: the pads show the one that last changed.
- A MiniFreak on the Maschine+'s own USB host port has not been tested.
- Patch names cannot be read from the synth.
- A debug build (`-DPACMIDI_DEBUG_LOG=ON`) logs to `pacmidi.log` on the SD card. It has not been
  tried on a device since its logging moved off the audio thread.

[DESIGN.md](../../DESIGN.md) describes how it works.
