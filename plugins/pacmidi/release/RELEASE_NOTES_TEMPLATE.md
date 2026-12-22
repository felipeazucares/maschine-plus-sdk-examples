<!-- Copy into the release's description and fill in. Delete this line. -->
## Pac-Midi <version>

<one or two sentences: what this release is>

### What changed

- <change, with the issue number, for example (#21)>

### Install

1. Unzip `PacMidi-<version>.zip` and copy the `PacMidi.vst3` folder into `Native Instruments/VST/`
   on the Maschine+'s SD card, so that `PacMidi.so` ends up in
   `Native Instruments/VST/PacMidi.vst3/Contents/x86_64-linux/`.
2. On the Maschine+: Settings → SYSTEM → ADVANCED → **Custom VSTs** on, then **RESCAN**.
3. Load **Pac-Midi** (vendor *Maschine Plus Lab*) into a sound. Version should read `<version>`.

The zip has `README.md` with the knobs, how to set up a device, and what to do if something does
not work. The optional pad-number and splash-screen overlay is not in the zip: it is in
`plugins/pacmidi/custom-resources/` of the repository, with its own install steps.

Check the download: `shasum -a 256 -c PacMidi-<version>.zip.sha256`.

### Tested on

- Maschine+ OS <version>, with <devices>.

### Known limitations

- A MiniFreak on the Maschine+'s own USB host port has not been tested.
- Patch names cannot be read from the synth.
- All instances share one pad file: the pads show the one that last changed.
- <anything new in this release>
