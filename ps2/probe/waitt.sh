#!/bin/sh
# waitt.sh <ms> [run_dir] : wait until the probe's clock passes <ms>, or the probe exits.
RUN=${2:-runs/live}
while :; do
  t=$(grep -o "PROBE\] t=[0-9]*" "$RUN/err.txt" 2>/dev/null | tail -1 | cut -d= -f2)
  [ -n "$t" ] && [ "$t" -ge "$1" ] && { echo "t=$t"; exit 0; }
  kill -0 "$(cat "$RUN/pid" 2>/dev/null)" 2>/dev/null || { echo "probe exited"; exit 1; }
  sleep 1
done
