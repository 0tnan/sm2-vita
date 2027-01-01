/* made by vu0gen.py: do not edit */
#include "ee_rt.h"
#include "vu0.h"
#include "vu0_fast.h"
/* the game reads these results: they are cut toward zero, as on the PS2 */
#define VU_PRECISE
#include "../port/vu1/vu_rt.h"
/* VU0 has 256 quadwords of memory */
#undef VU_LQ
#define VU_LQ(mem, a) vld1q_f32((const float*)((mem) + (((a) & 0xFF) << 2)))

static void vu0_0000(ee_state* s, const uint32_t* mem)
{
  const float32x4_t VF0 = {0.0f, 0.0f, 0.0f, 1.0f};
  float32x4_t vf1 = vld1q_f32(s->vf[1].f);
  float32x4_t vf2 = vld1q_f32(s->vf[2].f);
  float32x4_t vf3 = vld1q_f32(s->vf[3].f);
  float32x4_t vf4 = vld1q_f32(s->vf[4].f);
  float32x4_t vf5 = vld1q_f32(s->vf[5].f);
  float32x4_t vf6 = vld1q_f32(s->vf[6].f);
  float32x4_t vf7 = vld1q_f32(s->vf[7].f);
  float32x4_t vf8 = vld1q_f32(s->vf[8].f);
  float32x4_t vf9 = vld1q_f32(s->vf[9].f);
  float32x4_t vf10 = vld1q_f32(s->vf[10].f);
  float32x4_t vf11 = vld1q_f32(s->vf[11].f);
  int32_t vi1 = (int16_t)s->vi[1];
  int32_t vi15 = (int16_t)s->vi[15];
  float32x4_t acc = vld1q_f32(s->vacc.f);
  uint32_t mac = s->mf, mac_2, mac_4, mac_6, mac_8, mac_10, mac_12, mac_14, mac_16, mac_18, mac_20, mac_22, mac_24, mac_26, mac_28, mac_30, mac_32, mac_34, mac_36;
  int br;
L_0000:;
    {
      float32x4_t u1 = vsubq_f32(VF0, VF0);
      mac_2 = vu_mac(u1, 0x77);
      vf1 = VU_SEL(7, u1, vf1);
    }
    {
      vf2 = VU_SEL(14, VU_LQ(mem, 0 + 12), vf2);
    }
    {
      vf3 = VU_SEL(8, VU_LQ(mem, 0 + 13), vf3);
    }
    {
      vf4 = VU_LQ(mem, 0 + 0);
    }
    {
      vf5 = VU_LQ(mem, 0 + 1);
    }
    {
      vf6 = VU_LQ(mem, 0 + 2);
    }
    {
      float32x4_t u3 = vaddq_f32(vf1, BCX(vf3));
      mac_4 = vu_mac(u3, 0x77);
      vf7 = VU_LQ(mem, 0 + 3);
      vf3 = VU_SEL(7, u3, vf3);
    }
    {
      float32x4_t u5 = VU_MULL(vf4, vf2, 0);
      mac_6 = vu_mac(u5, 0xff);
      vf4 = VU_LQ(mem, 0 + 8);
      acc = u5;
    }
    {
      float32x4_t u7 = VU_MLAL(acc, vf5, vf2, 1);
      mac_8 = vu_mac(u7, 0xff);
      vf5 = VU_LQ(mem, 0 + 9);
      acc = u7;
    }
    {
      float32x4_t u9 = VU_MLAL(acc, vf6, vf2, 2);
      mac_10 = vu_mac(u9, 0xff);
      vf6 = VU_LQ(mem, 0 + 10);
      acc = u9;
    }
    {
      float32x4_t u11 = vaddq_f32(acc, vf7);
      mac_12 = vu_mac(u11, 0xff);
      vf7 = VU_LQ(mem, 0 + 11);
      acc = u11;
    }
    {
      float32x4_t u13 = vaddq_f32(acc, vf3);
      mac_14 = vu_mac(u13, 0xff);
      vf8 = VU_LQ(mem, 0 + 4);
    }
    {
      vf9 = VU_LQ(mem, 0 + 5);
    }
    {
      vf10 = VU_LQ(mem, 0 + 6);
    }
    {
      vf11 = VU_LQ(mem, 0 + 7);
    }
    {
      vi1 = (int16_t)(((mac_14 & 0xF0) ? 2u : 0u) & 0x002);
    }
    {
      br = vi1 != 0;
    }
    {
      vi15 = (int16_t)(0 - 1);
    }
    if(br) {
    mac = mac_14;
      goto L_0188;
    }
    {
      float32x4_t u15 = VU_MULL(vf8, vf2, 0);
      mac_16 = vu_mac(u15, 0xff);
      vi1 = (int16_t)(0 + 204);
      acc = u15;
    }
    {
      float32x4_t u17 = VU_MLAL(acc, vf9, vf2, 1);
      mac_18 = vu_mac(u17, 0xff);
      acc = u17;
    }
    {
      float32x4_t u19 = VU_MLAL(acc, vf10, vf2, 2);
      mac_20 = vu_mac(u19, 0xff);
      acc = u19;
    }
    {
      float32x4_t u21 = vaddq_f32(acc, vf11);
      mac_22 = vu_mac(u21, 0xff);
      acc = u21;
    }
    {
      float32x4_t u23 = vaddq_f32(acc, vf3);
      mac_24 = vu_mac(u23, 0xcc);
    }
    {
      vi1 = (int16_t)(mac_24 & (vi1 & 0xFFFF));
    }
    {
      br = vi1 != 0;
    }
    if(br) {
    mac = mac_24;
      goto L_0188;
    }
    {
      float32x4_t u25 = vmlsq_f32(acc, vf3, BCW(VF0));
      mac_26 = vu_mac(u25, 0x33);
      vi1 = (int16_t)(0 + 48);
    }
    {
      vi1 = (int16_t)(mac_26 & (vi1 & 0xFFFF));
    }
    {
      br = vi1 != 0;
    }
    {
      vi15 = (int16_t)(0 + 1);
    }
    if(br) {
    mac = mac_26;
      goto L_0188;
    }
    {
      float32x4_t u27 = VU_MULL(vf4, vf2, 0);
      mac_28 = vu_mac(u27, 0xff);
      acc = u27;
    }
    {
      float32x4_t u29 = VU_MLAL(acc, vf5, vf2, 1);
      mac_30 = vu_mac(u29, 0xff);
      acc = u29;
    }
    {
      float32x4_t u31 = VU_MLAL(acc, vf6, vf2, 2);
      mac_32 = vu_mac(u31, 0xff);
      acc = u31;
    }
    {
      float32x4_t u33 = vaddq_f32(acc, vf7);
      mac_34 = vu_mac(u33, 0xff);
      acc = u33;
    }
    {
      float32x4_t u35 = vmlsq_f32(acc, vf3, BCW(VF0));
      mac_36 = vu_mac(u35, 0xff);
    }
    {
      vi1 = (int16_t)(((mac_36 & 0xF0) ? 2u : 0u) & 0x002);
    }
    {
      br = vi1 != 0;
    }
    if(br) {
    mac = mac_36;
      goto L_0188;
    }
    {
      vi15 = (int16_t)(0 + 0);
    }
    mac = mac_36;
L_0188:;
    goto L_exit;
L_exit:
  vst1q_f32(s->vf[1].f, vf1);
  vst1q_f32(s->vf[2].f, vf2);
  vst1q_f32(s->vf[3].f, vf3);
  vst1q_f32(s->vf[4].f, vf4);
  vst1q_f32(s->vf[5].f, vf5);
  vst1q_f32(s->vf[6].f, vf6);
  vst1q_f32(s->vf[7].f, vf7);
  vst1q_f32(s->vf[8].f, vf8);
  vst1q_f32(s->vf[9].f, vf9);
  vst1q_f32(s->vf[10].f, vf10);
  vst1q_f32(s->vf[11].f, vf11);
  s->vi[1] = (uint16_t)vi1;
  s->vi[15] = (uint16_t)vi15;
  vst1q_f32(s->vacc.f, acc);
  s->mf = mac;
}

static void vu0_0800(ee_state* s, const uint32_t* mem)
{
  const float32x4_t VF0 = {0.0f, 0.0f, 0.0f, 1.0f};
  float32x4_t vf1 = vld1q_f32(s->vf[1].f);
  float32x4_t vf2 = vld1q_f32(s->vf[2].f);
  float32x4_t vf3 = vld1q_f32(s->vf[3].f);
  float32x4_t vf4 = vld1q_f32(s->vf[4].f);
  float32x4_t vf5 = vld1q_f32(s->vf[5].f);
  float32x4_t vf6 = vld1q_f32(s->vf[6].f);
  int32_t vi1 = (int16_t)s->vi[1];
  float32x4_t acc = vld1q_f32(s->vacc.f);
  uint32_t mac = s->mf, mac_2, mac_5, mac_8, mac_10, mac_12, mac_14, mac_16;
  int br;
L_0800:;
    {
      float32x4_t u1 = vsubq_f32(VF0, VF0);
      mac_2 = vu_mac(u1, 0xff);
      vf2 = u1;
    }
    {
      float32x4_t u3 = VU_SMAX(VF0, BCW(VF0));
      vf3 = u3;
    }
    {
      vf6 = VU_LQ(mem, 0 + 128);
    }
    {
      vf5 = VU_LQ(mem, 0 + 129);
    }
    {
      float32x4_t u4 = vaddq_f32(vf2, BCW(vf1));
      mac_5 = vu_mac(u4, 0xff);
      vf4 = VU_LQ(mem, 0 + 130);
      vf2 = u4;
    }
    {
      float32x4_t u6 = VU_SMAX(VF0, BCW(VF0));
      vf3 = VU_LQ(mem, 0 + 131);
      vf1 = VU_SEL(1, u6, vf1);
    }
    {
      float32x4_t u7 = VU_MULL(vf6, vf1, 0);
      mac_8 = vu_mac(u7, 0xff);
      acc = u7;
    }
    {
      float32x4_t u9 = VU_MLAL(acc, vf5, vf1, 1);
      mac_10 = vu_mac(u9, 0xff);
      acc = u9;
    }
    {
      float32x4_t u11 = VU_MLAL(acc, vf4, vf1, 2);
      mac_12 = vu_mac(u11, 0xff);
      acc = u11;
    }
    {
      float32x4_t u13 = VU_MLAL(acc, vf3, vf1, 3);
      mac_14 = vu_mac(u13, 0xff);
      acc = u13;
    }
    {
      float32x4_t u15 = vaddq_f32(acc, vf2);
      mac_16 = vu_mac(u15, 0xff);
      acc = u15;
    }
    {
      vi1 = (int16_t)(((mac_16 & 0xF0) ? 2u : 0u) & 0x002);
    }
    {
      br = vi1 != 0;
    }
    if(br) {
    mac = mac_16;
      goto L_08a0;
    }
    {
      vi1 = (int16_t)(0 + 1);
    }
    mac = mac_16;
    goto L_exit;
L_08a0:;
    {
      vi1 = (int16_t)(0 + 0);
    }
    goto L_exit;
L_exit:
  vst1q_f32(s->vf[1].f, vf1);
  vst1q_f32(s->vf[2].f, vf2);
  vst1q_f32(s->vf[3].f, vf3);
  vst1q_f32(s->vf[4].f, vf4);
  vst1q_f32(s->vf[5].f, vf5);
  vst1q_f32(s->vf[6].f, vf6);
  s->vi[1] = (uint16_t)vi1;
  vst1q_f32(s->vacc.f, acc);
  s->mf = mac;
}

static void vu0_08b0(ee_state* s, const uint32_t* mem)
{
  const float32x4_t VF0 = {0.0f, 0.0f, 0.0f, 1.0f};
  float32x4_t vf1 = vld1q_f32(s->vf[1].f);
  float32x4_t vf2 = vld1q_f32(s->vf[2].f);
  float32x4_t vf3 = vld1q_f32(s->vf[3].f);
  float32x4_t vf4 = vld1q_f32(s->vf[4].f);
  float32x4_t vf5 = vld1q_f32(s->vf[5].f);
  float32x4_t vf6 = vld1q_f32(s->vf[6].f);
  int32_t vi1 = (int16_t)s->vi[1];
  int32_t vi2 = (int16_t)s->vi[2];
  int32_t vi3 = (int16_t)s->vi[3];
  int32_t vi5 = (int16_t)s->vi[5];
  float32x4_t acc = vld1q_f32(s->vacc.f);
  uint32_t mac = s->mf, mac_2, mac_5, mac_7, mac_9, mac_11, mac_13, mac_15, mac_17, mac_19, mac_21, mac_23, mac_25;
  int br;
L_08b0:;
    {
      float32x4_t u1 = vsubq_f32(VF0, VF0);
      mac_2 = vu_mac(u1, 0xff);
      vf2 = u1;
    }
    {
      float32x4_t u3 = VU_SMAX(VF0, BCW(VF0));
      vf2 = u3;
    }
    {
      vi1 = (int16_t)(0 + 2);
    }
    {
      vi2 = (int16_t)(0 + 132);
    }
    mac = mac_2;
L_08d8:;
    {
      vi5 = (int16_t)(vi5 - 1);
    }
    {
      br = vi5 < 0;
    }
    if(br) {
      goto L_09e0;
    }
    {
      vf3 = VU_LQ(mem, vi2 + 0);
      vi2 = (int16_t)(vi2 + 1);
    }
    {
      vf6 = VU_LQ(mem, vi2 + 0);
      vi2 = (int16_t)(vi2 + 1);
    }
    {
      vf5 = VU_LQ(mem, vi2 + 0);
      vi2 = (int16_t)(vi2 + 1);
    }
    {
      vf4 = VU_LQ(mem, vi2 + 0);
      vi2 = (int16_t)(vi2 + 1);
    }
    {
      float32x4_t u4 = VU_MULL(vf3, vf1, 0);
      mac_5 = vu_mac(u4, 0xff);
      vf3 = VU_LQ(mem, vi2 + 0);
      vi2 = (int16_t)(vi2 + 1);
      acc = u4;
    }
    {
      float32x4_t u6 = VU_MLAL(acc, vf6, vf1, 1);
      mac_7 = vu_mac(u6, 0xff);
      vi1 = (int16_t)(0 + 240);
      acc = u6;
    }
    {
      float32x4_t u8 = VU_MLAL(acc, vf5, vf1, 2);
      mac_9 = vu_mac(u8, 0xff);
      acc = u8;
    }
    {
      float32x4_t u10 = vaddq_f32(acc, vf4);
      mac_11 = vu_mac(u10, 0xff);
      acc = u10;
    }
    {
      float32x4_t u12 = VU_MLAL(acc, vf2, vf1, 3);
      mac_13 = vu_mac(u12, 0xff);
      acc = u12;
    }
    {
      vi3 = (int16_t)(mac_13 & (vi1 & 0xFFFF));
    }
    {
      br = vi3 != vi1;
    }
    if(br) {
    mac = mac_13;
      goto L_08d8;
    }
    {
      float32x4_t u14 = vmulq_f32(vf1, vf3);
      mac_15 = vu_mac(u14, 0xee);
      vi1 = (int16_t)(0 + 16);
      vf3 = VU_SEL(14, u14, vf3);
    }
    {
      float32x4_t u16 = vaddq_f32(vf3, BCY(vf3));
      mac_17 = vu_mac(u16, 0x88);
      acc = VU_SEL(8, u16, acc);
    }
    {
      float32x4_t u18 = VU_MLAL(acc, vf2, vf3, 2);
      mac_19 = vu_mac(u18, 0x88);
      vf3 = VU_SEL(8, u18, vf3);
    }
    {
      float32x4_t u20 = VU_MULL(VF0, vf3, 0);
      mac_21 = vu_mac(u20, 0x11);
      acc = VU_SEL(1, u20, acc);
    }
    {
      float32x4_t u22 = VU_MLAL(acc, VF0, vf1, 3);
      mac_23 = vu_mac(u22, 0x11);
      acc = VU_SEL(1, u22, acc);
    }
    {
      float32x4_t u24 = VU_MLAL(acc, VF0, vf3, 3);
      mac_25 = vu_mac(u24, 0x11);
      acc = VU_SEL(1, u24, acc);
    }
    {
      vi1 = (int16_t)(mac_25 & (vi1 & 0xFFFF));
    }
    {
      br = vi1 == 0;
    }
    if(br) {
    mac = mac_25;
      goto L_08d8;
    }
    {
      vi1 = (int16_t)(0 + 1);
    }
    mac = mac_25;
    goto L_exit;
L_09e0:;
    {
      vi1 = (int16_t)(0 + 0);
    }
    goto L_exit;
L_exit:
  vst1q_f32(s->vf[2].f, vf2);
  vst1q_f32(s->vf[3].f, vf3);
  vst1q_f32(s->vf[4].f, vf4);
  vst1q_f32(s->vf[5].f, vf5);
  vst1q_f32(s->vf[6].f, vf6);
  s->vi[1] = (uint16_t)vi1;
  s->vi[2] = (uint16_t)vi2;
  s->vi[3] = (uint16_t)vi3;
  s->vi[5] = (uint16_t)vi5;
  vst1q_f32(s->vacc.f, acc);
  s->mf = mac;
}

/* on the console, the quick ones first (vu0_fast.h). -DEE_VU0_COMPARE: both, and the answers have to be the same */
#ifndef __arm__
#define RUN(e, same) vu0_##e(s, mem)
#elif defined(EE_VU0_COMPARE)
#include <stdio.h>
#define RUN(e, same) \
  do { \
    static uint32_t runs, unsure, wrong; \
    ee_state t = *s; \
    const int done = vu0_fast_##e(&t, mem); \
    vu0_##e(s, mem); \
    if(!done) unsure++; \
    else if(!(same)) wrong++; \
    if((++runs & 0x3FFF) == 0 || (done && !(same) && wrong < 9)) fprintf(stderr, "[VU0] " #e ": %u runs, %u unsure, %u ARE wrong\n", runs, unsure, wrong); \
  } while(0)
#else
#define RUN(e, same) do { if(!vu0_fast_##e(s, mem)) vu0_##e(s, mem); } while(0)
#endif

void ee_vu0_run(ee_state* s, const uint32_t* mem, uint32_t entry)
{
  switch(entry)
  {
  case 0x0000: RUN(0000, t.vi[15] == s->vi[15]); break;
  case 0x0800: RUN(0800, t.vi[1] == s->vi[1]); break;
  case 0x08b0: RUN(08b0, t.vi[1] == s->vi[1] && t.vi[5] == s->vi[5]); break;
  }
}

/* the code these functions come from */
static const uint16_t ranges[][2] = {{0x0000, 0x0198}, {0x0800, 0x09f0}};
int ee_vu0_same(const void* micro)
{
  uint64_t h = 0xcbf29ce484222325ull;
  for(unsigned r = 0; r < sizeof(ranges) / sizeof(ranges[0]); r++)
    for(uint32_t a = ranges[r][0]; a < ranges[r][1]; a += 4) h = (h ^ *(const uint32_t*)((const char*)micro + a)) * 0x100000001b3ull;
  return h == 0x0493fa8749a2c4eaull;
}
