#!/bin/sh
# Installs the overlay (pad patch numbers and the splash) on a Maschine+. Asks for the password once.
# Usage: sh install.sh [user@host]
set -e
cd "$(dirname "$0")"
COPYFILE_DISABLE=1 tar --exclude .DS_Store -cf - Custom/3.7.3 splash-rules.txt patch-splash.sh |
    ssh "${1:-root@maschine-plus.local}" 'set -e; t=$(mktemp -d); tar -o -xf - -C "$t"
        sh "$t/patch-splash.sh" "$t" "/run/media/mmcblk0p1/Native Instruments/Maschine Resources"; rm -rf "$t"'
