#!/bin/sh
# Regenerate the lifted C for Spider-Man 2 from game/default.xbe.
# Runs XboxRecomp's pipeline (parse -> disasm -> func_id -> abi -> recomp)
# with this project's seed list, writing into src/recomp/gen.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
PY="$HERE/../.venv/bin/python"
XBE="$HERE/game/default.xbe"
cd "$HERE/../upstream/XboxRecomp"
mkdir -p "$HERE/logs"
"$PY" -m tools.xbe_parser "$XBE" --json "$HERE/game/sm2_analysis.json" > "$HERE/logs/xbe_parser.txt"
"$PY" -m tools.disasm "$XBE" -v --seed-functions "$HERE/seeds/manual_seeds.json" > "$HERE/logs/disasm.txt" 2>&1
"$PY" -m tools.func_id "$XBE" -v > "$HERE/logs/func_id.txt" 2>&1
"$PY" -m tools.abi_analysis "$XBE" -v > "$HERE/logs/abi.txt" 2>&1
rm -f "$HERE"/src/recomp/gen/recomp_*.c
"$PY" -m tools.recomp "$XBE" --all --split 250 --exclude-manual "$HERE/src/recomp_manual.c" --gen-dir "$HERE/src/recomp/gen" > "$HERE/logs/recomp.txt" 2>&1
grep -E "Total functions|Seed file" "$HERE/logs/disasm.txt" || true
tail -3 "$HERE/logs/recomp.txt"
