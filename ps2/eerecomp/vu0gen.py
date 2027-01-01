#!/usr/bin/env python3
"""The VU0 programs the game calls (vcallms: is this sphere, this box in the camera's view?), as C on ee_state.

    python3 -I vu0gen.py <micromem0.bin>       -> vu0.c

The code comes from ../vu/vu2c.py. Kept: the registers each program uses, and the MAC flags. Not kept: the status and
clip flags, which nothing in the game reads (no cfc2 of vi16 nor vi18)."""
import os, re, subprocess, sys, tempfile
E = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(E, "..", "vu")); sys.path.insert(0, E)
ENTRIES = (0x0000, 0x0800, 0x08B0)
import vu2c
code = open(sys.argv[1], "rb").read()
assert len(code) == 4096
ranges, out = [], []
for e in ENTRIES:
    g = vu2c.Gen(code + bytes(12288), [e]); src = g.run()
    seen = sorted(set(g.seen) | {p + 8 for p in g.seen if code[p + 7] >> 6 & 1})
    for p in seen:
        if ranges and ranges[-1][1] == p: ranges[-1][1] = p + 8
        elif not any(a <= p < b for a, b in ranges): ranges.append([p, p + 8])
    head = src[:src.index("  switch(entry)")]
    body = src[src.index("L_%04x:;" % e):src.index("L_exit:")]
    body = re.sub(r"    /\* .*? \*/\n", "", body)
    body = re.sub(r"      VU_TRACE\(\w+\);\n", "", body)
    body = re.sub(r"    \{\n    \}\n", "", body)
    body = re.sub(r"    q_arr -= \d+; p_arr -= \d+;\n", "", body)
    body = re.sub(r"      \(void\)mac_\d+;\n", "", body)
    assert not re.search(r"\bs->|\bq\b|\bp\b|\bI\b|clip|\bq_|\bp_", body), re.search(r".*(\bs->|\bq\b|\bp\b|\bI\b|clip|\bq_|\bp_).*", body)[0]
    vf = sorted({int(x) for x in re.findall(r"\bvf(\d+)\b", body)}); vi = sorted({int(x) for x in re.findall(r"\bvi(\d+)\b", body)})
    setf = [n for n in vf if re.search(r"\bvf%d = " % n, body)]; seti = [n for n in vi if re.search(r"\bvi%d = " % n, body)]
    macs = sorted(set(re.findall(r"\bmac_\d+", body)), key=lambda x: int(x[4:]))
    o = ["static void vu0_%04x(ee_state* s, const uint32_t* mem)" % e, "{", "  const float32x4_t VF0 = {0.0f, 0.0f, 0.0f, 1.0f};"]
    o += ["  float32x4_t vf%d = vld1q_f32(s->vf[%d].f);" % (n, n) for n in vf]
    o += ["  int32_t vi%d = (int16_t)s->vi[%d];" % (n, n) for n in vi]
    o += ["  float32x4_t acc = vld1q_f32(s->vacc.f);", "  uint32_t mac = s->mf, %s;" % ", ".join(macs), "  int br;"]
    o += [body.rstrip().replace("goto L_exit;", "goto L_exit;"), "L_exit:"]
    o += ["  vst1q_f32(s->vf[%d].f, vf%d);" % (n, n) for n in setf] + ["  s->vi[%d] = (uint16_t)vi%d;" % (n, n) for n in seti]
    o += ["  vst1q_f32(s->vacc.f, acc);", "  s->mf = mac;", "}", ""]
    out.append("\n".join(o))
# what the game reads after each of them
ANSWERS = {0x0000: (15,), 0x0800: (1,), 0x08B0: (1, 5)}
ranges.sort()
h = 0xCBF29CE484222325
for a, b in ranges:
    for i in range(a, b, 4): h = ((h ^ int.from_bytes(code[i:i + 4], "little")) * 0x100000001B3) & (1 << 64) - 1
open(os.path.join(E, "vu0.c"), "w").write("""/* made by vu0gen.py: do not edit */
#include "ee_rt.h"
#include "vu0.h"
#include "vu0_fast.h"
/* the game reads these results: they are cut toward zero, as on the PS2 */
#define VU_PRECISE
#include "../port/vu1/vu_rt.h"
/* VU0 has 256 quadwords of memory */
#undef VU_LQ
#define VU_LQ(mem, a) vld1q_f32((const float*)((mem) + (((a) & 0xFF) << 2)))

%s
/* on the console, the quick ones first (vu0_fast.h). -DEE_VU0_COMPARE: both, and the answers have to be the same */
#ifndef __arm__
#define RUN(e, same) vu0_##e(s, mem)
#elif defined(EE_VU0_COMPARE)
#include <stdio.h>
#define RUN(e, same) \\
  do { \\
    static uint32_t runs, unsure, wrong; \\
    ee_state t = *s; \\
    const int done = vu0_fast_##e(&t, mem); \\
    vu0_##e(s, mem); \\
    if(!done) unsure++; \\
    else if(!(same)) wrong++; \\
    if((++runs & 0x3FFF) == 0 || (done && !(same) && wrong < 9)) fprintf(stderr, "[VU0] " #e ": %%u runs, %%u unsure, %%u ARE wrong\\n", runs, unsure, wrong); \\
  } while(0)
#else
#define RUN(e, same) do { if(!vu0_fast_##e(s, mem)) vu0_##e(s, mem); } while(0)
#endif

void ee_vu0_run(ee_state* s, const uint32_t* mem, uint32_t entry)
{
  switch(entry)
  {
%s
  }
}

/* the code these functions come from */
static const uint16_t ranges[][2] = {%s};
int ee_vu0_same(const void* micro)
{
  uint64_t h = 0xcbf29ce484222325ull;
  for(unsigned r = 0; r < sizeof(ranges) / sizeof(ranges[0]); r++)
    for(uint32_t a = ranges[r][0]; a < ranges[r][1]; a += 4) h = (h ^ *(const uint32_t*)((const char*)micro + a)) * 0x100000001b3ull;
  return h == 0x%016xull;
}
""" % ("\n".join(out), "\n".join("  case 0x%04x: RUN(%04x, %s); break;" % (e, e, " && ".join("t.vi[%d] == s->vi[%d]" % (n, n) for n in ANSWERS[e])) for e in ENTRIES),
       ", ".join("{0x%04x, 0x%04x}" % tuple(r) for r in ranges), h))
print("vu0.c: %d programs, code %s" % (len(ENTRIES), " ".join("%04x-%04x" % tuple(r) for r in ranges)))
