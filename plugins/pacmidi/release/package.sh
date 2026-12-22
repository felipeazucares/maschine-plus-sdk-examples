#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH
# Packs a built PacMidi.vst3 as a zip for a GitHub release, with a checksum file.
# Usage: sh package.sh [bundle] [output folder]
#   bundle:        default build/docker/VST3/Release/PacMidi.vst3 (from the Docker build)
#   output folder: default dist/ (not kept in git)
# The zip is named for the version in the bundle's moduleinfo.json. It holds the bundle, the
# plug-in's README, the licence and the third-party notices; not the Custom Resources overlay,
# which holds a copy of NI's own script and is installed from the repository (see the README).
set -eu
root=$(cd "$(dirname "$0")/../../.." && pwd)
bundle=${1:-"$root/build/docker/VST3/Release/PacMidi.vst3"}
out=${2:-"$root/dist"}

info="$bundle/Contents/Resources/moduleinfo.json"
[ -f "$info" ] || { echo "package.sh: $info not found: build first, or give the bundle's folder" >&2; exit 1; }
[ -f "$bundle/Contents/x86_64-linux/PacMidi.so" ] || { echo "package.sh: no x86_64-linux/PacMidi.so in $bundle" >&2; exit 1; }
# The first "Version" in the file, also when the whole file is on one line.
version=$(grep -o '"Version"[[:space:]]*:[[:space:]]*"[^"]*"' "$info" | head -n 1 | sed 's/.*:[[:space:]]*"\(.*\)"/\1/')
[ -n "$version" ] || { echo "package.sh: no Version in $info" >&2; exit 1; }

name="PacMidi-$version"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/$name" "$out"
out=$(cd "$out" && pwd)  # absolute: zip runs in another folder
cp -R "$bundle" "$stage/$name/PacMidi.vst3"
{
    echo "> Links in this README to other files of the project (custom-resources, release, DESIGN.md) point into the project's repository, which is not in this zip."
    echo
    cat "$root/plugins/pacmidi/README.md"
} > "$stage/$name/README.md"
cp "$root/LICENSE.txt" "$root/THIRD-PARTY-NOTICES.txt" "$stage/$name/"
# The notices say that a finished bundle carries them (the build does not put them there).
cp "$root/THIRD-PARTY-NOTICES.txt" "$stage/$name/PacMidi.vst3/Contents/Resources/"
find "$stage" -name .DS_Store -delete

# Made aside and moved into place together, so that a failure leaves no zip without its checksum.
if command -v shasum >/dev/null 2>&1; then sum="shasum -a 256"; else sum=sha256sum; fi
(cd "$stage" && zip -q -r -X "$stage/$name.zip" "$name")
(cd "$stage" && $sum "$name.zip" > "$name.zip.sha256")
mv -f "$stage/$name.zip" "$out/$name.zip"
mv -f "$stage/$name.zip.sha256" "$out/$name.zip.sha256"
echo "$out/$name.zip"
