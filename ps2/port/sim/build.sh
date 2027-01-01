#!/bin/zsh
# ./build.sh : the simulator (Unicorn from the project's .venv)
set -e
cd "$(dirname "$0")"
R=$(cd ../../.. && pwd); UC=($R/.venv/lib/python3*/site-packages/unicorn); UC=$UC[1]; CS=${UC%unicorn}capstone
python3 -I genreal.py $R > real_gxm.h
clang++ -std=c++20 -O3 -ffast-math -fno-finite-math-only -w -I../maccheck/inc -I$UC/include -I$CS/include sim.cpp ../maccheck/fakegxm.cpp $UC/lib/libunicorn.2.dylib $CS/lib/libcapstone.dylib -Wl,-rpath,$UC/lib -Wl,-rpath,$CS/lib -o sim.new
install_name_tool -change @rpath/libcapstone.5.dylib @rpath/libcapstone.dylib sim.new 2>/dev/null; codesign -f -s - sim.new 2>/dev/null
mv sim.new sim
