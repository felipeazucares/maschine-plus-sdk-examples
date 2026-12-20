#!/bin/sh
# Runs on the Maschine+ (see install.sh): copies the overlay in $1 into the Maschine Resources folder $2,
# then makes the two overlay files that are the device's own built-in ones with Pac-Midi's lines added.
set -e
src=$1
built="$2/Built-in/3.7.3"
custom="$2/Custom/3.7.3"
controller=Scripts/Maschine/MaschineMH1071/MaschineControllerMH1071.lua
style=stylesheets/Maschine/HW/MaschineMH1071/WelcomeSplashPage.txt
start='^ControllerScriptInterface = MaschineControllerMH1071()'

for f in "$controller" "$style"; do
    if [ ! -f "$built/$f" ]; then
        echo "Missing $built/$f: run EXPORT on the Maschine first. Nothing changed." >&2
        exit 1
    fi
    if [ -f "$custom/$f" ] && ! grep -q 'Pac-Midi splash' "$custom/$f"; then
        echo "$custom/$f is someone else's overlay. Nothing changed." >&2
        exit 1
    fi
done
if ! grep -q "$start" "$built/$controller"; then
    echo "The controller script is not as expected. Nothing changed." >&2
    exit 1
fi

mkdir -p "$custom" "$custom/$(dirname "$controller")" "$custom/$(dirname "$style")"
cp -R "$src/Custom/3.7.3/." "$custom/"
sed "/$start/i\\
pcall(require, \"Scripts/PacMidi/PacMidiSplash\") -- Pac-Midi splash
" "$built/$controller" > "$custom/$controller"
cat "$built/$style" "$src/splash-rules.txt" > "$custom/$style"
sync
echo "Installed. On the Maschine+: Settings > SYSTEM > ADVANCED > Scripts > RELOAD."
