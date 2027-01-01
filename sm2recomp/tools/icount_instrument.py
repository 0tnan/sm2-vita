"""Instrument the lifted C to count executed x86 instructions.

Every basic block of the generated code starts with a `loc_XXXXXXXX: ;` label
(jump targets, the fall-through after a conditional jump, and the return
address after a call). For each label this counts the x86 instructions of the
block -- from the label's address up to the first control transfer, or the
next label -- using XboxRecomp's disassembly listings, and inserts

    loc_XXXXXXXX: ; _ic->insns += N;

so the counter advances by the number of guest instructions the block stands
for. `_ic` is the calling host thread's counter slot, fetched once at the top
of every function (SM2_IC_SELF, see src/main_posix.c), so each guest thread
-- game loop, streaming, DPCs -- is counted on its own. Busy-wait blocks go to
_ic->spin instead, so time spent waiting for the (software) GPU does not
count as work:
  - tight self-loops of at most 4 instructions (polls of a register or flag),
  - blocks and functions listed in SPIN below (D3D waits found by hand).

Usage: python -I icount_instrument.py <asm_dir> <gen_dir> <out_dir>
Writes instrumented copies of every gen file into out_dir (headers copied
as-is) and prints a summary. Never modifies gen_dir.
"""
import os
import re
import shutil
import sys

INSN_RE = re.compile(r"^\s+0x([0-9A-F]{8})\s+[0-9a-f]+\s+(\S+)\s*(.*?)\s*$")
LABEL_RE = re.compile(r"^loc_([0-9A-F]{8}): ;\s*$")
# Lifted `rep movs*` / `rep stos*`: the element count is in ecx right before.
REP_RE = re.compile(r"^\s*\{ (uint64_t _n = \(uint64_t\)ecx \*|uint32_t _i; int32_t _st = RECOMP_DF_STEP\(\d\); for \(_i = 0; _i < ecx;)")
FUNC_RE = re.compile(r"^void (sub_([0-9A-F]{8})(?:_gen)?|xbe_entry_point)\(void\)\s*$")
PRELUDE = """#include <stdint.h>
struct sm2_ic { uint64_t insns, spin, rep; };
extern _Thread_local struct sm2_ic *t_sm2_ic;
extern struct sm2_ic *sm2_ic_register(uint32_t first_va);
extern uint64_t g_sm2_bb[];
#define SM2_IC_SELF(va) struct sm2_ic *_ic = t_sm2_ic ? t_sm2_ic : sm2_ic_register(va); (void)_ic
"""
TARGET_RE = re.compile(r"^0x([0-9a-f]+)$")

# D3D (XDK 5849) waits in Spider-Man 2, see NOTES.md.
SPIN_BLOCKS = {
    0x003C4510,  # KickOff: spin until NV2A 0x100410 bit 16 clears
    0x003C4534,  # KickOff: call "GPU busy?" ...
    0x003C4539,  # ... while it returns nonzero
    0x003C47E7,  # BlockOnTime: spin until the GPU semaphore reaches the fence
}
SPIN_FUNCS = [
    (0x003C12C0, 0x003C12EF),  # "GPU busy?" (DMA_PUT != DMA_GET || PGRAPH busy)
]

ENDS = {"ret", "retf", "call", "int3", "hlt", "loop", "loope", "loopne",
        "jecxz", "jcxz", "ud2", "iret", "iretd"}


def load_insns(asm_dir):
    insns = {}
    for name in sorted(os.listdir(asm_dir)):
        if not name.endswith(".asm"):
            continue
        with open(os.path.join(asm_dir, name), encoding="utf-8",
                  errors="replace") as fh:
            prev = None
            for line in fh:
                m = INSN_RE.match(line)
                if not m:
                    continue
                addr = int(m.group(1), 16)
                insns[addr] = [m.group(2).lower(), m.group(3), None]
                if prev is not None and prev[0] < addr <= prev[0] + 15:
                    insns[prev[0]][2] = addr
                prev = (addr,)
    return insns


def block_size(addr, insns, labels):
    """(instructions, last mnemonic, jump target or None)."""
    n, a = 0, addr
    while a in insns and n < 4096:
        mn, ops, nxt = insns[a]
        n += 1
        if mn.startswith("j") or mn in ENDS or mn.startswith("ret"):
            t = TARGET_RE.match(ops)
            return n, mn, int(t.group(1), 16) if t else None
        if nxt is None or nxt in labels:
            return n, mn, None
        a = nxt
    return n, None, None


POLL_OK = {"test", "cmp", "pause", "nop"}


def is_poll_loop(addr, insns, n):
    """A self-loop that only reads and compares: no stores, no counters."""
    a = addr
    for _ in range(n - 1):              # the final jcc is the loop itself
        mn, ops, nxt = insns[a]
        if mn == "mov":
            if "ptr" in ops.split(",")[0]:
                return False            # a store: real work (copy/fill)
        elif mn == "lea" and ops.replace(" ", "") == "esp,[esp]":
            pass                        # alignment filler
        elif mn not in POLL_OK:
            return False
        a = nxt
    return True


def in_spin_func(addr):
    return any(lo <= addr < hi for lo, hi in SPIN_FUNCS)


def main():
    asm_dir, gen_dir, out_dir = sys.argv[1:4]
    insns = load_insns(asm_dir)
    files = sorted(os.listdir(gen_dir))
    # A block ends at the next label *of the same function*: overlapping
    # functions put labels inside each other's blocks.
    func_labels = {}                     # (file, function index) -> labels
    for name in files:
        if name.endswith(".c"):
            fidx = -1
            with open(os.path.join(gen_dir, name), encoding="utf-8") as fh:
                for line in fh:
                    if FUNC_RE.match(line):
                        fidx += 1
                        continue
                    m = LABEL_RE.match(line)
                    if m:
                        func_labels.setdefault((name, fidx), set()).add(
                            int(m.group(1), 16))

    sizes, spin, labels = {}, set(), set()
    for key, labs in func_labels.items():
        for lab in labs:
            n, mn, target = block_size(lab, insns, labs)
            sizes[(key, lab)] = n
            labels.add(lab)
            if lab in SPIN_BLOCKS or in_spin_func(lab) or (
                    target == lab and n <= 4 and mn and mn.startswith("j")
                    and is_poll_loop(lab, insns, n)):
                spin.add(lab)

    os.makedirs(out_dir, exist_ok=True)
    counted = missing = funcs = reps = 0
    # Per-block execution counts (g_sm2_bb[id]++), with the map in blocks.tsv:
    # id, block VA, function VA, x86 instructions, spin flag.
    bb_rows = []
    for name in files:
        src = os.path.join(gen_dir, name)
        dst = os.path.join(out_dir, name)
        if not name.endswith(".c"):
            shutil.copyfile(src, dst)
            continue
        out = [PRELUDE]
        func_va = None
        cur_func = 0
        fidx = -1
        with open(src, encoding="utf-8") as fh:
            for line in fh:
                f = FUNC_RE.match(line)
                if f:
                    fidx += 1
                    func_va = int(f.group(2), 16) if f.group(2) else 0
                    cur_func = func_va
                    out.append(line)
                    continue
                if func_va is not None and line.startswith("{"):
                    out.append(line)
                    out.append("    SM2_IC_SELF(0x%08Xu);\n" % func_va)
                    func_va = None
                    funcs += 1
                    continue
                m = LABEL_RE.match(line)
                if m:
                    lab = int(m.group(1), 16)
                    n = sizes.get(((name, fidx), lab), 0)
                    if n == 0:
                        missing += 1
                        out.append(line)
                        continue
                    var = "_ic->spin" if lab in spin else "_ic->insns"
                    bid = len(bb_rows)
                    bb_rows.append((bid, lab, cur_func, n, int(lab in spin)))
                    out.append("loc_%08X: ; %s += %d; g_sm2_bb[%d]++;\n"
                               % (lab, var, n, bid))
                    counted += 1
                elif REP_RE.match(line):
                    out.append("    _ic->rep += ecx;\n")
                    out.append(line)
                    reps += 1
                else:
                    out.append(line)
        with open(dst, "w", encoding="utf-8") as fh:
            fh.writelines(out)

    with open(os.path.join(out_dir, "sm2_bb.c"), "w") as fh:
        fh.write("#include <stdint.h>\n/* initialised: a common symbol would lose to main_posix.c weak stand-in */\nuint64_t g_sm2_bb[%d] = {0};\n"
                 "uint32_t g_sm2_bb_n = %d;\n" % (len(bb_rows), len(bb_rows)))
    with open(os.path.join(out_dir, "blocks.tsv"), "w") as fh:
        for r in bb_rows:
            fh.write("%d\t%08X\t%08X\t%d\t%d\n" % r)
    print("block counters: %d" % len(bb_rows))
    print("instructions in listings: %d" % len(insns))
    print("functions given a counter slot: %d" % funcs)
    print("rep movs/stos counted per element: %d sites" % reps)
    print("labels: %d, instrumented: %d, not in listings: %d"
          % (len(labels), counted, missing))
    print("spin blocks: %d (%s)" % (len(spin), ", ".join(
        "%08X" % a for a in sorted(spin)[:12]) + (" ..." if len(spin) > 12 else "")))
    print("blocks: %d, mean size: %.2f instructions" % (len(sizes),
          sum(sizes.values()) / max(1, len(sizes))))


if __name__ == "__main__":
    main()
