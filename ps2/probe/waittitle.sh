#!/bin/sh
# waittitle.sh [run_dir] : wait until the GS draws triangles again (title screen
# overlay; the attract videos are sprites only), print the probe time.
RUN=${1:-runs/live}
last=""
while :; do
  cur=$(grep "PROBE\] t=" "$RUN/err.txt" | tail -1 | sed -E 's/.* t=([0-9]+) .* tri=([0-9]+) .*/\1 \2/')
  set -- $cur
  if [ -n "$last" ] && [ "$2" != "$last" ]; then echo "t=$1 tri=$2"; exit 0; fi
  last=$2
  kill -0 "$(cat "$RUN/pid")" 2>/dev/null || { echo "probe exited"; exit 1; }
  sleep 1
done
