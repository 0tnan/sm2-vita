#pragma once
// Measurement counters for the sm2-vita study (cumulative, read by the
// sm2probe frontend through the exported symbol sm2_ctr).
#include <cstdint>
enum SM2_CTR
{
	SM2_EE_BUSY,      // EE instructions executed (block sizes, idle skipped)
	SM2_EE_IDLE,      // EE ticks skipped as idle
	SM2_VBLANKS,      // vblank starts
	SM2_VU0,          // VU0 micro instructions executed
	SM2_VU1,          // VU1 micro instructions executed
	SM2_DISPFB,       // DISPFB1/2 base pointer changes (game frames)
	SM2_TRIS,         // GS triangles
	SM2_SPRITES,      // GS sprites
	SM2_LINES,        // GS lines and points
	SM2_IOP_BUSY,     // IOP instructions executed
	SM2_IOP_IDLE,
	SM2_SIO2_PADREAD, // SIO2 pad 'read data' commands (game's own PADMAN.IRX)
	SM2_SIO2_PRESSED, // ... answered with at least one button down
	SM2_HLE_PADWRITE, // HLE padman writes with a pad buffer registered
	SM2_GS_DRAWS,     // GL draw calls after Play!'s batching (vertex buffer flushes)
	SM2_GS_STATES,    // rendering context (re)computations: GS state changes
	SM2_GS_PIXELS,    // pixels covered by triangles and sprites (before tests)
	SM2_GS_FBTEX,     // texture lookups served by a framebuffer (render to texture)
	SM2_GS_UPLOAD,    // host to local transfer bytes (texture uploads)
	SM2_GS_LOCALCOPY, // local to local transfers
	SM2_GS_READBACK,  // local to host transfers
	SM2_GS_PRIM_TEX,  // drawn primitives: textured
	SM2_GS_PRIM_CLUT, // ... with a palette texture (PSMT8/4/8H/4HL/4HH)
	SM2_GS_PRIM_BLEND,// ... alpha blended
	SM2_GS_PRIM_DATE, // ... destination alpha test
	SM2_GS_PRIM_ATEST,// ... alpha test
	SM2_GS_PRIM_FOG,  // ... fog
	SM2_GS_FBSWITCH,  // render target (FRAME.FBP) changes between states
	SM2_VU1_STARTS,   // VU1 microprogram starts
	SM2_VU1_MPG,      // microcode bytes uploaded to VU1 that changed micro memory
	SM2_CTR_MAX = 32
};

// Blended primitives by ALPHA register low byte (A | B<<2 | C<<4 | D<<6).
extern "C" uint64_t sm2_gs_alpha_hist[256];

// VU1 work by microprogram: start address + first two instruction pairs.
struct SM2_VU1_PROG
{
	uint32_t addr;
	uint32_t code[4];
	uint32_t pad;
	uint64_t starts;
	uint64_t words; // VU quota units: 2 per instruction pair
};
static constexpr uint32_t SM2_VU1_PROG_MAX = 512;
extern "C" SM2_VU1_PROG sm2_vu1_prog[SM2_VU1_PROG_MAX];
extern "C" uint32_t sm2_vu1_prog_n;
extern "C" int32_t sm2_vu1_prog_cur;

// Render targets: GS FRAME register (low word) + scissor size.
struct SM2_GS_RT
{
	uint32_t frame;   // FBP | FBW << 16 | PSM << 24
	uint32_t scissor; // width | height << 16
	uint64_t prims;
	uint64_t pixels;
	uint64_t blendPixels;
	uint64_t texUses; // times this buffer was then sampled as a texture
};
static constexpr uint32_t SM2_GS_RT_MAX = 128;
extern "C" SM2_GS_RT sm2_gs_rt[SM2_GS_RT_MAX];
extern "C" uint32_t sm2_gs_rt_n;
void sm2_gs_rt_draw(uint32_t frame, uint32_t scissor, uint64_t pixels, bool blend);

// What is drawn into one watched target (sm2_gs_watch_fbp): primitives by
// (vertex count, PRIM bits, TEX0 base/format, ALPHA).
struct SM2_GS_WATCH
{
	uint32_t prim;  // vertex count << 16 | PRIM low 11 bits
	uint32_t tex;   // TBP0 | PSM << 16 (0 when untextured)
	uint32_t alpha; // ALPHA low byte | FIX << 8
	uint32_t pad;
	uint64_t count, pixels;
};
static constexpr uint32_t SM2_GS_WATCH_MAX = 128;
extern "C" SM2_GS_WATCH sm2_gs_watch[SM2_GS_WATCH_MAX];
extern "C" uint32_t sm2_gs_watch_n;
extern "C" volatile int32_t sm2_gs_watch_fbp;
void sm2_gs_rt_texuse(uint32_t fbp);

// GS draw sequence (2026-11-27): once the frontend sets sm2_gs_seq_arm, every
// primitive is appended to sm2_gs_seq, consecutive primitives with the same
// state merged (count, pixels), until the buffer is full. Tells in which
// order the game draws into its targets and reads them back as textures.
struct SM2_GS_SEQ
{
	uint32_t frame; // FRAME low word: FBP | FBW << 16 | PSM << 24
	uint32_t zbuf;  // ZBP | PSM << 16 | ZMSK << 20
	uint32_t test;  // TEST low word (ATE, ATST, AREF, AFAIL, DATE, DATM, ZTE, ZTST)
	uint32_t tex;   // TBP0 | PSM << 16 | TW << 24 | TH << 28 (0: untextured)
	uint32_t alpha; // ALPHA low byte | FIX << 8 (0: not blended), | 0x10000 when blended
	uint32_t prim;  // vertex count << 16 | PRIM low 11 bits
	uint32_t fbtex; // framebuffer the texture was found in (base / 8192) + 1, 0: none
	uint32_t count;
	uint64_t pixels;
};
static constexpr uint32_t SM2_GS_SEQ_MAX = 16384;
extern "C" SM2_GS_SEQ sm2_gs_seq[SM2_GS_SEQ_MAX];
extern "C" volatile uint32_t sm2_gs_seq_n;
extern "C" volatile int32_t sm2_gs_seq_arm;
extern "C" volatile uint32_t sm2_gs_seq_fbtex; // current texture's framebuffer + 1 (set by texture lookups)

// VU1 state captures for offline translation tests. The frontend sets
// sm2_vu1_cap_addr/code (entry address and its first word) and _left.
struct SM2_VU_REGS
{
	uint32_t vf[32][4];
	uint32_t acc[4];
	uint32_t vi[16];
	uint32_t q, i, p, r, clip, mac, status, top, itop, pad[7];
};
struct SM2_VU1_CAP
{
	uint32_t addr, nkick, cycles, pad;
	uint32_t kicks[60];
	SM2_VU_REGS in, out;
	uint8_t micro[16384];
	uint8_t memIn[16384];
	uint8_t memOut[16384];
};
static constexpr uint32_t SM2_VU1_CAP_MAX = 48;
extern "C" SM2_VU1_CAP sm2_vu1_cap[SM2_VU1_CAP_MAX];
extern "C" volatile int32_t sm2_vu1_cap_addr;
extern "C" volatile uint32_t sm2_vu1_cap_code;
extern "C" volatile uint32_t sm2_vu1_cap_left;
extern "C" volatile uint32_t sm2_vu1_cap_every;
// optional second test: the micro memory word at byte address _waddr equals
// _wval (tells apart programs that share the entry address and first word)
extern "C" volatile int32_t sm2_vu1_cap_waddr;
extern "C" volatile uint32_t sm2_vu1_cap_wval;
extern "C" uint32_t sm2_vu1_cap_n;

// Readback of a render target when it is next sampled as a texture
// (frontend sets sm2_gs_dump_fbp; the core fills buf/w/h and resets it to -1).
extern "C" volatile int32_t sm2_gs_dump_fbp;
extern "C" volatile int32_t sm2_gs_dump_psm; // -1: the framebuffer the lookup found
extern "C" volatile int32_t sm2_gs_dump_mode; // 0: when sampled, 1: when drawing moves to another target
extern "C" volatile int32_t sm2_gs_dump_w, sm2_gs_dump_h;
extern "C" uint8_t sm2_gs_dump_buf[1024 * 1024 * 4];
extern "C" volatile uint64_t sm2_ctr[SM2_CTR_MAX];

// Per-block execution counts of EE code, indexed by (block start & 0x1FFFFFF) >> 2,
// with the block's instruction count beside it. The JIT calls sm2_ee_block()
// at the end of every EE block (the start is taken from nPC: Play! shares the
// code of identical blocks).
static constexpr uint32_t SM2_EE_BB_ENTRIES = 0x800000;
extern "C" uint64_t sm2_ee_bb[SM2_EE_BB_ENTRIES];
extern "C" uint16_t sm2_ee_bb_size[SM2_EE_BB_ENTRIES];
class CMIPS;
extern "C" void sm2_ee_block(CMIPS* ctx, uint32_t size); // block start = ctx->m_State.nPC
// EE function captures (SM2_EE_CAP, see PS2VM.cpp): the probe sets this to start
extern "C" volatile uint32_t sm2_ee_cap_arm;
