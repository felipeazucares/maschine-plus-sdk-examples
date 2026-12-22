# Making a Pac-Midi release

A release is a zip of the built plug-in, on the project's GitHub Releases page, so that people can
install Pac-Midi without building it ([the install steps](../README.md#install)).

1. Merge what is to go in into `main`, and pull it.
2. Build with Docker and make sure that it passes: `docker run --rm -v "$PWD":/src maschine-plus-sdk`
   (validator, `common_tests`, `pacmidi_tests`).
3. Try that build on a Maschine+: install it, rescan, and check that **Version** shows the number
   that the zip will be named for.
   Every configure of the build takes the next number from `plugins/pacmidi/BUILD_NUMBER`, which
   changes in your working copy. **Commit that change** (with only that file, after the build you
   tried), so that the tag below is on a commit whose number is the one in the zip, and the next
   build goes on from it.
4. `sh plugins/pacmidi/release/package.sh` makes `dist/PacMidi-<version>.zip` and its `.sha256`.
   The version comes from the built bundle (the third number counts up with every build), not from a
   number typed in.
   `sh plugins/pacmidi/release/test-package.sh` tests the script.
5. Copy `RELEASE_NOTES_TEMPLATE.md` and fill it in.
6. Tag the commit from step 3 (the one with the `BUILD_NUMBER` change), and make the release on your own repository (not NI's):

   ```sh
   git tag -a v<version> -m "Pac-Midi <version>"
   git push <your remote> v<version>
   gh release create v<version> -R <you>/<repo> --title "Pac-Midi <version>" \
     --notes-file <filled-in notes> dist/PacMidi-<version>.zip dist/PacMidi-<version>.zip.sha256
   ```

The zip holds the plug-in, the README, `LICENSE.txt` and `THIRD-PARTY-NOTICES.txt` (the VST3 SDK
is MIT licensed, and its notice has to travel with the binary). It does not hold the Custom
Resources overlay, which has a copy of NI's own firmware script in it: that stays in the repository.
