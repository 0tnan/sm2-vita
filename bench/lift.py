"""Lift the i386 kernels in k_x86.o to C with XboxRecomp's own translator.

Mirrors tools/recomp/fpdiff.py:translate(), but places the whole .text at
BASE so every function keeps its real address and size.
Usage: python -I lift.py <XboxRecomp dir> <k_x86.o> <out.c> [prefix]
"""
import sys

from elftools.elf.elffile import ELFFile

xr, obj, out = sys.argv[1:4]
prefix = sys.argv[4] if len(sys.argv) > 4 else "lifted"
sys.path.insert(0, xr)
from tools.recomp import config                     # noqa: E402
from tools.recomp.translator import FunctionTranslator  # noqa: E402

BASE = 0x00011000

elf = ELFFile(open(obj, "rb"))
image = elf.get_section_by_name(".text").data()
funcs = [(s.name, s["st_value"], s["st_size"])
         for s in elf.get_section_by_name(".symtab").iter_symbols()
         if s["st_info"]["type"] == "STT_FUNC"]

config._install([config.Section(".text", BASE, len(image), 0, len(image), True)],
                entry_point=BASE, kernel_thunk_addr=BASE, origin="bench")
db = {BASE + off: {"start": hex(BASE + off), "end": BASE + off + size,
                   "_addr": BASE + off, "size": size}
      for _, off, size in funcs}

chunks = []
for name, off, size in funcs:
    va = BASE + off
    text = FunctionTranslator(image, db).translate_function(va, db[va])
    chunks.append(text.replace(f"sub_{va:08X}", f"{prefix}_{name}"))
    bad = [m for m in ("RECOMP_UNIMPL", "/* FPU:", "unhandled", "unsupported") if m in text]
    print(f"{name}: {size} bytes x86 -> {text.count(chr(10))} lines C"
          + (f"  !! {bad}" if bad else ""))

open(out, "w").write("\n\n".join(chunks) + "\n")
