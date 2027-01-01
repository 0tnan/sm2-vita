"""Project Spider-Man 2's measured per-frame work onto the PS Vita CPU.

Inputs
  blocks.tsv      block id, block VA, function VA, x86 instructions, spin flag
                  (written by icount_instrument.py)
  two snapshots   g_sm2_bb counts taken SM2_BBDUMP_FILE-style, a few seconds
                  apart while the game runs paced (30 frames per second)
  frames          frames (flips) between the two snapshots
  asm dir         XboxRecomp disassembly listings, to classify instructions
  dis dir         arm-vita-eabi-objdump of the lifted C built for the
                  Cortex-A9 (tools/build_vita_arm.sh)

For every function it takes E(f) = ARM instructions / x86 instructions of the
function's static code, and weights it by the x86 instructions the function
really executed. A static ratio stands in for the dynamic one: a hot loop that
expands more (or less) than the function's average skews it, so the result is
an estimate, reported next to the unweighted ratio.

Usage: python -I vita_ratio.py blocks.tsv a.bin b.bin frames asm_dir dis_dir
"""
import array
import os
import re
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from icount_instrument import load_insns  # noqa: E402

ARM_FUNC = re.compile(r"^[0-9a-f]+ <(sub_[0-9A-F]{8})(?:_gen)?(?:\.[\w.]+)?>:$")
ARM_INSN = re.compile(r"^\s+[0-9a-f]+:\t([^.\s]\S*)")  # not .word literal pools

VITA_HZ = 444e6
FPS = 30.0


def load_counts(path, n):
    a = array.array("Q")
    with open(path, "rb") as fh:
        a.frombytes(fh.read())
    assert len(a) >= n, (path, len(a), n)
    return a


def classify(mn, ops):
    if "xmm" in ops or mn in ("movss", "movaps", "movups", "addss", "mulss",
                              "subss", "divss", "sqrtss", "shufps", "rcpss",
                              "rsqrtss", "minss", "maxss", "comiss", "ucomiss",
                              "cvtsi2ss", "cvttss2si", "andps", "xorps", "orps"):
        return "sse"
    if mn.startswith("f") and mn not in ("fs:",):
        return "x87"
    if "ptr" in ops:
        return "int+mem"
    return "int"


def main():
    tsv, a_bin, b_bin, frames, asm_dir, dis_dir = sys.argv[1:7]
    frames = float(frames)

    blocks = []
    with open(tsv) as fh:
        for line in fh:
            bid, va, fva, n, spin = line.split()
            blocks.append((int(va, 16), int(fva, 16), int(n), int(spin)))
    ca = load_counts(a_bin, len(blocks))
    cb = load_counts(b_bin, len(blocks))

    insns = load_insns(asm_dir)

    # Static x86 size per function (unique blocks) and dynamic counts.
    static_x86 = defaultdict(int)
    seen = set()
    dyn_x86 = defaultdict(int)
    mix = defaultdict(int)
    spin_total = 0
    for i, (va, fva, n, spin) in enumerate(blocks):
        if (fva, va) not in seen:
            seen.add((fva, va))
            static_x86[fva] += n
        c = cb[i] - ca[i]
        if not c:
            continue
        if spin:
            spin_total += c * n
            continue
        dyn_x86[fva] += c * n
        a = va
        for _ in range(n):
            if a not in insns:
                break
            mn, ops, nxt = insns[a]
            mix[classify(mn, ops)] += c
            if nxt is None:
                break
            a = nxt

    # ARM instructions per function (clones such as .part/.isra folded in).
    static_arm = defaultdict(int)
    for name in os.listdir(dis_dir):
        cur = None
        with open(os.path.join(dis_dir, name)) as fh:
            for line in fh:
                m = ARM_FUNC.match(line)
                if m:
                    cur = int(m.group(1)[4:], 16)
                    continue
                if line.startswith("0") or not line.strip():
                    if not line.strip():
                        continue
                    cur = None          # some other symbol
                    continue
                if cur is not None and ARM_INSN.match(line):
                    static_arm[cur] += 1

    total_dyn = sum(dyn_x86.values())
    covered = sum(v for f, v in dyn_x86.items() if static_arm.get(f) and static_x86.get(f))
    arm_dyn = sum(v * static_arm[f] / static_x86[f] for f, v in dyn_x86.items()
                  if static_arm.get(f) and static_x86.get(f))
    e_dyn = arm_dyn / covered if covered else float("nan")
    tot_arm = sum(static_arm[f] for f in static_x86 if f in static_arm)
    tot_x86 = sum(static_x86[f] for f in static_x86 if f in static_arm)

    print("frames: %.0f" % frames)
    print("x86 instructions executed per frame (all threads, spin excluded): %.2f M"
          % (total_dyn / frames / 1e6))
    print("spin per frame (excluded): %.2f M" % (spin_total / frames / 1e6))
    tot_mix = sum(mix.values())
    print("dynamic mix: " + ", ".join("%s %.1f %%" % (k, 100.0 * v / tot_mix)
                                      for k, v in sorted(mix.items(), key=lambda kv: -kv[1])))
    print("static ARM/x86 over all functions: %.2f" % (tot_arm / tot_x86))
    print("ARM/x86 weighted by execution (E): %.2f  (%.1f %% of executed code matched)"
          % (e_dyn, 100.0 * covered / total_dyn))

    print("\nhottest functions (x86 per frame, share, static E):")
    for f, v in sorted(dyn_x86.items(), key=lambda kv: -kv[1])[:25]:
        e = static_arm[f] / static_x86[f] if static_x86.get(f) and static_arm.get(f) else float("nan")
        print("  sub_%08X  %9.0f  %5.1f %%  E %.2f" % (f, v / frames, 100.0 * v / total_dyn, e))

    arm_per_frame = total_dyn / frames * e_dyn
    print("\nCortex-A9 at 444 MHz, 30 fps (budget %.1f M cycles per frame per core):"
          % (VITA_HZ / FPS / 1e6))
    for ipc in (0.5, 0.7, 0.9):
        cyc = arm_per_frame / ipc
        print("  IPC %.1f: %.1f M cycles per frame = %.0f %% of one core"
              % (ipc, cyc / 1e6, 100.0 * cyc / (VITA_HZ / FPS)))


if __name__ == "__main__":
    main()
