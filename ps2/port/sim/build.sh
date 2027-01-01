#!/bin/zsh
# ./build.sh : the simulator (Unicorn from the project's .venv), on a Mac or on Linux
set -e
cd "$(dirname "$0")"
R=$(cd ../../.. && pwd); UC=($R/.venv/lib/python3*/site-packages/unicorn); UC=$UC[1]; CS=${UC%unicorn}capstone
python3 -I genreal.py $R > real_gxm.h
if [ "$(uname)" = Linux ]; then
	L=($UC/lib/libunicorn.so* $CS/lib/libcapstone.so*) # the wheels for Linux: one file each, whatever its number
	# the loader looks for the name written inside the library, which is not always the one of the file
	mkdir -p lib; for x in $L; do cp -f $x lib/$(basename $x); n=$(objdump -p $x | awk '/SONAME/{print $2}'); [ -z "$n" -o -e lib/$n ] || ln -s $(basename $x) lib/$n; done
	clang++ -std=c++20 -O3 -ffast-math -fno-finite-math-only -w -I../maccheck/inc -I$UC/include -I$CS/include sim.cpp ../maccheck/fakegxm.cpp lib/$(basename $L[1]) lib/$(basename $L[-1]) -pthread -Wl,-rpath,$PWD/lib -o sim.new
	mv sim.new sim; exit
fi
clang++ -std=c++20 -O3 -ffast-math -fno-finite-math-only -w -I../maccheck/inc -I$UC/include -I$CS/include sim.cpp ../maccheck/fakegxm.cpp $UC/lib/libunicorn.2.dylib $CS/lib/libcapstone.dylib -Wl,-rpath,$UC/lib -Wl,-rpath,$CS/lib -o sim.new
install_name_tool -change @rpath/libcapstone.5.dylib @rpath/libcapstone.dylib sim.new 2>/dev/null; codesign -f -s - sim.new 2>/dev/null
mv sim.new sim
