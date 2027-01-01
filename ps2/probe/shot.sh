#!/bin/sh
# shot.sh [run_dir] : convert the newest framebuffer capture to PNG in the scratchpad.
RUN=${1:-runs/live}
OUT=${TMPDIR:-/tmp}
f=$(ls -t "$RUN"/fb/*.bmp | head -1)
sips -s format png "$f" --out "$OUT" >/dev/null 2>&1 && echo "$f"
