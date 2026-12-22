#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 inMusic NI GmbH
# Tests package.sh against a made-up bundle, so that no build is needed. Usage: sh test-package.sh
cd "$(dirname "$0")" || exit 1
here=$(pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failures=0
check() { # check "what" command...
    what=$1; shift
    if "$@" >/dev/null 2>&1; then :; else echo "FAIL: $what"; failures=$((failures + 1)); fi
}

# A bundle as the build makes it, with a stray .DS_Store that must not get into the zip.
bundle="$tmp/PacMidi.vst3"
mkdir -p "$bundle/Contents/Resources" "$bundle/Contents/x86_64-linux"
printf '{\n  "Name": "Pac-Midi",\n  "Version": "9.9.9",\n  "Other": {\n    "Version": "1.0.0"\n  }\n}\n' > "$bundle/Contents/Resources/moduleinfo.json"
printf 'binary' > "$bundle/Contents/x86_64-linux/PacMidi.so"
touch "$bundle/.DS_Store"

# It packs the bundle under the version in moduleinfo.json (the first one).
check "package.sh succeeds" sh "$here/package.sh" "$bundle" "$tmp/out"
zip="$tmp/out/PacMidi-9.9.9.zip"
check "zip is named for the version" test -f "$zip"
list=$(unzip -Z1 "$zip" 2>/dev/null)
for f in PacMidi-9.9.9/PacMidi.vst3/Contents/x86_64-linux/PacMidi.so \
         PacMidi-9.9.9/PacMidi.vst3/Contents/Resources/moduleinfo.json \
         PacMidi-9.9.9/PacMidi.vst3/Contents/Resources/THIRD-PARTY-NOTICES.txt \
         PacMidi-9.9.9/README.md PacMidi-9.9.9/LICENSE.txt PacMidi-9.9.9/THIRD-PARTY-NOTICES.txt; do
    check "zip holds $f" sh -c "printf '%s\n' \"\$1\" | grep -qx \"\$2\"" _ "$list" "$f"
done
check "no .DS_Store in the zip" sh -c "! printf '%s\n' \"\$1\" | grep -q DS_Store" _ "$list"
# The overlay is NI's script plus ours: it is installed from the repository, not shipped.
check "no custom-resources in the zip" sh -c "! printf '%s\n' \"\$1\" | grep -q custom-resources" _ "$list"
if command -v shasum >/dev/null 2>&1; then verify="shasum -a 256 -c"; else verify="sha256sum -c"; fi
check "checksum file verifies" sh -c "cd '$tmp/out' && $verify PacMidi-9.9.9.zip.sha256"
check "zip README says its links go to the repository" sh -c "unzip -p '$zip' PacMidi-9.9.9/README.md | head -n 3 | grep -qi repository"

# A second run replaces the first without complaint.
check "package.sh runs twice" sh "$here/package.sh" "$bundle" "$tmp/out"

# Mistakes are said, not packed.
check "missing bundle is an error" sh -c "! sh '$here/package.sh' '$tmp/nothing' '$tmp/out2'"
mkdir -p "$tmp/bad.vst3/Contents/Resources" "$tmp/bad.vst3/Contents/x86_64-linux"
printf '{}\n' > "$tmp/bad.vst3/Contents/Resources/moduleinfo.json"
printf 'binary' > "$tmp/bad.vst3/Contents/x86_64-linux/PacMidi.so"  # so that only the version is missing
check "bundle without a version is an error" sh -c "! sh '$here/package.sh' '$tmp/bad.vst3' '$tmp/out3'"
check "nothing made for a bad bundle" sh -c "! ls '$tmp/out2' '$tmp/out3' 2>/dev/null | grep -q zip"

# A relative output folder works, from wherever the script is run.
mkdir -p "$tmp/cwd"
check "relative output folder" sh -c "cd '$tmp/cwd' && sh '$here/package.sh' '$bundle' out-rel"
check "relative output has the zip" test -f "$tmp/cwd/out-rel/PacMidi-9.9.9.zip"

# A moduleinfo.json on one line: the bundle's version, not the last one on the line.
mkdir -p "$tmp/one.vst3/Contents/Resources" "$tmp/one.vst3/Contents/x86_64-linux"
printf '{"Version":"4.5.6","Classes":[{"Version":"1.0.0"}]}\n' > "$tmp/one.vst3/Contents/Resources/moduleinfo.json"
printf 'binary' > "$tmp/one.vst3/Contents/x86_64-linux/PacMidi.so"
check "one-line moduleinfo.json" sh "$here/package.sh" "$tmp/one.vst3" "$tmp/out4"
check "one-line moduleinfo.json takes the first version" test -f "$tmp/out4/PacMidi-4.5.6.zip"

# No half-made output: a failing zip leaves neither a zip nor a checksum.
mkdir -p "$tmp/fakebin"
printf '#!/bin/sh\nexit 1\n' > "$tmp/fakebin/zip"
chmod +x "$tmp/fakebin/zip"
check "a failing zip is an error" sh -c "! PATH='$tmp/fakebin':\$PATH sh '$here/package.sh' '$bundle' '$tmp/out5'"
check "a failing zip leaves nothing" sh -c "[ -z \"\$(ls '$tmp/out5' 2>/dev/null)\" ]"

if [ "$failures" -eq 0 ]; then echo "all tests passed"; else echo "$failures check(s) failed"; fi
exit "$failures"
