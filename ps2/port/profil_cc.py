#!/usr/bin/env python3
"""The compiler of Play!'s core, whatever the folder of the project (launcher of CMake, see corebuild.sh).

GCC names the functions that are not public, lambdas above all, by a hash of the whole path of their file: with the
profile of another folder they are not found again, and are optimised as if they never ran. So the source is
preprocessed, the folder of the project is replaced by /sm2vita, and the result is compiled."""
import os, subprocess, sys, tempfile
ROOT = os.path.realpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.."))
a = sys.argv[1:]
src = a[a.index("-c") + 1] if "-c" in a else ""
if "/Play-vita/Source/" not in src or "-o" not in a:
    os.execvp(a[0], a)
out = a[a.index("-o") + 1]


def without(args, one=(), two=(), starts=()):
    r, skip = [], False
    for x in args:
        if skip: skip = False
        elif x in two: skip = True
        elif x not in one and not x.startswith(starts or ("\0",)): r.append(x)
    return r


with tempfile.TemporaryDirectory() as t:
    i = t + "/x.ii"
    r = subprocess.run(without(a, two=("-o", "-c")) + ["-E", src, "-o", i])
    if r.returncode: sys.exit(r.returncode)
    d = open(i, "rb").read().replace(ROOT.encode(), b"/sm2vita")
    open(i, "wb").write(d)
    r = subprocess.run(without(a, one=("-MD",), two=("-o", "-c", "-MT", "-MF", "-I", "-isystem", "-D"), starts=("-I", "-D")) + ["-fpreprocessed", "-x", "c++-cpp-output", "-c", i, "-o", out])
    sys.exit(r.returncode)
