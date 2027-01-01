#!/bin/sh
# ./run.sh <seconds> [out_dir] : boot Spider-Man 2 (PS2, PAL) in the patched
# Play! core. Pad: append lines to <out_dir>/pad.txt. Log: <out_dir>/err.txt.
cd "$(dirname "$0")"
SECS=${1:-600}; OUT=${2:-runs/live}
ISO=${SM2_ISO:-../../iso/Spider-Man 2 (Europe) (En,Fr,De,Es,It).iso}
CORE=${SM2_CORE:-../../upstream/Play/build-retro/Source/ui_libretro/play_libretro.dylib}
PLAYDATA=${SM2_PLAYDATA:-$PWD/playdata}
rm -rf "$OUT" && mkdir -p "$OUT" "$PLAYDATA" && : > "$OUT/pad.txt"
# Play! keeps its config and memory cards (vfs/mc0) in playdata/, not ~/Documents
PLAY_DATA_PATH="$PLAYDATA" ./sm2probe "$CORE" "$ISO" "$OUT" "$SECS" > "$OUT/out.txt" 2> "$OUT/err.txt" &
echo $! > "$OUT/pid"
wait $!
echo "exit $?"
