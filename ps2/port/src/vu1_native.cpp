// Native VU1 programs (../vu1, made by vu1gen.py from ../../vu) in place of
// the VU JIT. A program is recognised by its entry and by a hash of the code
// it can reach; anything else runs in the JIT.
#include <algorithm>
#include <arm_neon.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include "MIPS.h"
#include "ee/GIF.h"
#include "ee/Vif.h"
#include "ee/Vpu.h"
#include "gxm_core.h"
#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#endif
extern "C"
{
#define VU_HOST_KICK vu_kick
#include "../vu1/vu_rt.h"
}
#include "../vu1/table.h"
// these keep data between their parts: the second VU1 has its own copy of them (vpk.sh)
extern "C" void vu_hand0000b_2(vu_state*, uint32_t*, uint32_t);
extern "C" void vu_hand13b0_2(vu_state*, uint32_t*, uint32_t);

enum
{
	UNKNOWN,
	PRESENT,
	ABSENT,
};
static const unsigned PROGRAMS = sizeof(g_programs) / sizeof(g_programs[0]);
static bool g_said[PROGRAMS];
static uint16 g_first[0x800], g_next[PROGRAMS]; // programs by entry, index + 1

// Program 0000a makes a building: some twenty quads, a packet for each, and the same registers again before every group of them.
// Here they become what they are: the same triangles in the same order, the same registers, in a few packets.
struct QUADS
{
	enum { MOST = 32 };
	CGSHandler::GPU_VERTEX* out = nullptr;
	uint32 count = 0; // of quads that wait there
	uint16x8_t maxY;
	uint32 last[24];
	bool known = false; // these registers were the last ones sent by this run
	uint32 registers[16];
};

// Program 0000b makes the volumes that the buildings keep from the light (option ombres): some 24 triangles for each, that only add
// one or take one away. They go to the GPU as such, instead of 40 writes to the GS's registers for each building.
struct VOLUMES
{
	enum { MOST = 340 }; // triangles, by four; CGSHandler::GetMeshRoom has a limit
	uint64* out = nullptr;
	uint32 count = 0; // of triangles that wait there
	uint32 prim = 0, color = 0, q = 0;
	bool hasQ = false;
};

// Two VU1 can work at the same time, each on a thread (CSubSystem::RunVif1)
struct UNIT
{
	// The registers stay here from one native program to the next; Play!'s copy is
	// only brought up to date for whoever reads or changes it (HostVu1Sync).
	vu_state regs; // first: vu_kick finds the unit from it
	MIPSSTATE* owner = nullptr; // whose registers regs has
	CVpu* vpu = nullptr;
	uint8 status[PROGRAMS]; // against the code now in micro memory
	uint64 changed = ~0ull, hashed = 0; // chunks of micro memory written since the last run, with a valid hash
	uint64 chunkHash[64];
	// Results of the last comparisons, by the content of the chunks where the program is: the game goes from one to another of a few microcodes
	struct
	{
		uint64 key;
		uint8 status;
	} known[PROGRAMS][4];
	uint8 nextKnown[PROGRAMS];
	uint32 changes = 0, chunkChange[64], checked[PROGRAMS]; // count of changes, at the last one of each chunk, at the last check of each program
	// The game goes round a few contents of the micro memory: what was found for a content (a sum over its chunks) and an address
	uint64 content = 0, chunkPart[64];
	struct
	{
		uint64 key;
		const VU1_PROGRAM* program;
	} found[256];
	// what each program costs: one run in 64 is timed, and the packets it sends apart
	uint32 count = 0, kickUs = 0, kicks = 0;
	bool timed = false;
	QUADS quads;
	VOLUMES volumes;
	uint32 runs[PROGRAMS], timedRuns[PROGRAMS], timedUs[PROGRAMS], timedKickUs[PROGRAMS], timedKicks[PROGRAMS];
};
alignas(64) static UNIT g_units[2];

bool g_hostVu1Native = true;
int g_hostQuads = 1; // 0: one packet for each, as the program does
unsigned g_vu1From = 0, g_vu1To = ~0u; // programs of the table to use, to find a faulty one

void HostVu1MicroChanged(unsigned unit, uint32 start, uint32 end)
{
	for(uint32 c = start / 256; c < 64 && c * 256 < end; c++) g_units[unit].changed |= 1ull << c;
}

// packets go to the GIF at the time of the XGKICK, as in the microcode
static uint32 NowUs()
{
#ifdef __vita__
	return sceKernelGetProcessTimeLow();
#endif
	return static_cast<uint32>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

CVpu& HostVu1Unit(vu_state* s) { return *reinterpret_cast<UNIT*>(s)->vpu; }

extern "C" void vu_kick(vu_state* s, uint32_t* memory, uint32_t address)
{
	auto& u = *reinterpret_cast<UNIT*>(s);
	// Two packets out of three are there only to wait for the one before: no loop, the end, and no PRIM
	const auto tag = memory + (address & 0x3FF) * 4;
	if((tag[0] & 0xFFFF) == 0x8000 && !(tag[1] & 0x4000) && u.vpu->GetGif().IsBetweenPackets()) return;
	if(u.timed)
	{
		uint32 start = NowUs();
		u.vpu->ProcessXgKick(address);
		u.kickUs += NowUs() - start;
		u.kicks++;
		return;
	}
	u.vpu->ProcessXgKick(address);
}

static void SendQuads(UNIT& u)
{
	auto& q = u.quads;
	if(!q.count) return;
	uint16x4_t y = vmax_u16(vget_low_u16(q.maxY), vget_high_u16(q.maxY)); // X, 0, Y, 0
	u.vpu->GetGif().WriteQuads(q.count * 4, vget_lane_u16(y, 2), q.last);
	q.count = 0;
}

static bool AddQuad(UNIT& u, const uint32* from)
{
	auto& q = u.quads;
	if((from[11] | from[23] | from[35] | from[47]) & 0x8000) return false; // a vertex that draws nothing
	if(q.count == QUADS::MOST) SendQuads(u);
	if(!q.count)
	{
		q.out = u.vpu->GetGif().OpenQuads(QUADS::MOST * 4);
		if(!q.out) return false;
		q.maxY = vdupq_n_u16(0);
	}
	auto to = reinterpret_cast<uint32*>(q.out + q.count * 4);
	auto maxY = q.maxY;
	for(int i = 0; i < 4; i++, from += 12, to += 8)
	{
		const uint32x4_t st = vld1q_u32(from), color = vld1q_u32(from + 4), xyz = vld1q_u32(from + 8);
		const uint16x4_t color16 = vmovn_u32(color);
		const uint64x1_t color8 = vreinterpret_u64_u8(vmovn_u16(vcombine_u16(color16, color16)));
		vst1q_u32(to, vcombine_u32(vget_low_u32(st), vreinterpret_u32_u64(vsli_n_u64(vreinterpret_u64_u32(vget_high_u32(st)), color8, 32))));
		vst1q_u32(to + 4, xyz);
		maxY = vmaxq_u16(maxY, vreinterpretq_u16_u32(xyz));
		if(i == 0) vst1q_u32(q.last, st), vst1q_u32(q.last + 4, color), vst1q_u32(q.last + 8, xyz);
		if(i == 3) vst1q_u32(q.last + 12, st), vst1q_u32(q.last + 16, color), vst1q_u32(q.last + 20, xyz);
	}
	q.maxY = vsetq_lane_u16(0, vsetq_lane_u16(0, maxY, 7), 6); // not the depth
	q.count++;
	return true;
}

extern "C" void vu_quad_kick(vu_state* s, uint32_t* memory, uint32_t address)
{
	auto& u = *reinterpret_cast<UNIT*>(s);
	auto& q = u.quads;
	address &= 0x3FF;
	const auto tag = memory + address * 4;
	if(!g_hostQuads || address > 0x3FF - 16 || u.vpu->GetVif().IsScanning()) return SendQuads(u), vu_kick(s, memory, address);
	if(tag[0] == 0xFFFF8004 && tag[1] == 0x3002C000 && (tag[2] & 0xFFF) == 0x512 && AddQuad(u, tag + 4)) return;
	if((tag[0] & 0xFFFF) == 0x8000 && !(tag[1] & 0x4000) && u.vpu->GetGif().IsBetweenPackets()) return; // see vu_kick
	// TEX0, TEX1 and the two MIPTBP
	const bool registers = (tag[0] & 0xFFFF) == 0x8004 && (tag[1] >> 26) == 0x4 && (tag[2] & 0xF) == 0xE && tag[6] == 0x06 && tag[10] == 0x14 && tag[14] == 0x34 && tag[18] == 0x36;
	if(registers && q.known && !memcmp(q.registers, tag + 4, sizeof(q.registers))) return;
	SendQuads(u);
	q.known = registers;
	if(registers) memcpy(q.registers, tag + 4, sizeof(q.registers));
	vu_kick(s, memory, address);
}

static void SendVolumes(UNIT& u)
{
	auto& v = u.volumes;
	if(!v.count) return;
	// up to a multiple of 96 bytes, so that the next ones go on from there: triangles without a surface
	for(; v.count & 3; v.count++)
		for(int i = 0; i < 3; i++) vst1_u64(v.out + v.count * 3 + i, vdup_n_u64(0));
	u.vpu->GetGif().WriteVolumes(v.count * 3, v.prim, v.color, v.hasQ ? &v.q : nullptr);
	v.count = 0, v.hasQ = false;
}

// A packet of the volumes. false: something else, nothing was done
static bool AddVolumes(UNIT& u, const uint32* memory, uint32 address)
{
	enum { CORNERS = 16 };
	const uint32* tag = memory + address * 4;
	const uint32 loops = tag[0] & 0x7FFF, registers = tag[1] >> 28, prim = tag[1] >> 15 & 0x7FF;
	if(!(tag[0] & 0x8000) || (tag[1] & 0x0C004000) != 0x00004000 || ((prim & 7) != 4 && (prim & 7) != 5)) return false; // the end, PRIM, by quadwords
	uint32 count = loops, stride = registers * 4, color = 4, place;
	if(registers == 2 && (tag[2] & 0xFF) == 0x51) place = 8;
	else if(registers == 3 && (tag[2] & 0xFFF) == 0x512) color = 8, place = 12;
	else if(registers == 9 && loops == 1 && tag[2] == 0x55555551 && (tag[3] & 15) == 5) count = 8, stride = 4, place = 8; // one colour for all
	else return false;
	if(count < 3 || count > CORNERS || address + 1 + loops * registers > 0x400) return false;
	const bool one = registers == 9;

	alignas(16) uint64 at[CORNERS];
	int32 x[CORNERS], y[CORNERS];
	uint32 less = 0, wrong = 0; // a bit for each corner: the triangle that ends there takes one away
	for(uint32 i = 0; i < count; i++)
	{
		const uint32* p = tag + place + i * stride;
		const uint32* c = tag + color + (one ? 0 : i * stride);
		const uint32x4_t xyz = vld1q_u32(p);
		// as CGSH_Gxm makes its own vertices: the depth as a number with a point
		const uint32x2_t xy = vreinterpret_u32_u16(vmovn_u32(xyz)), z = vreinterpret_u32_f32(vget_high_f32(vcvtq_f32_u32(xyz)));
		vst1_u64(at + i, vreinterpret_u64_u32(vzip_u32(xy, z).val[0]));
		x[i] = p[0] & 0xFFFF, y[i] = p[1] & 0xFFFF;
		wrong |= p[3] & 0x8000;
		if(i < 2) continue; // the colour of a triangle is that of its last corner
		wrong |= ((c[0] + 1) & 0xFD) | ((c[0] ^ c[1]) & 0xFF) | ((c[0] ^ c[2]) & 0xFF); // 1 or 255, three times
		less |= (c[0] >> 1 & 1) << i;
	}
	if(wrong) return false;

	auto& v = u.volumes;
	if(v.count + count > VOLUMES::MOST) SendVolumes(u);
	if(!v.count)
	{
		v.out = reinterpret_cast<uint64*>(u.vpu->GetGif().OpenVolumes(VOLUMES::MOST * 3));
		if(!v.out) return false;
	}
	auto out = v.out + v.count * 3; // not cached: in order
	const bool fan = (prim & 7) == 5;
	for(uint32 i = 2; i < count; i++)
	{
		const uint32 a = fan ? 0 : i - 2, b = i - 1;
		const int64 area = static_cast<int64>(x[b] - x[a]) * (y[i] - y[a]) - static_cast<int64>(x[i] - x[a]) * (y[b] - y[a]);
		if(!area) continue;
		const bool turns = (area < 0) != ((less >> i & 1) != 0);
		vst1_u64(out, vld1_u64(at + a)), vst1_u64(out + 1, vld1_u64(at + (turns ? i : b))), vst1_u64(out + 2, vld1_u64(at + (turns ? b : i)));
		out += 3, v.count++;
	}
	const uint32* last = tag + color + (one ? 0 : (count - 1) * stride);
	v.prim = prim, v.color = (last[0] & 0xFF) | (last[1] & 0xFF) << 8 | (last[2] & 0xFF) << 16 | last[3] << 24;
	if(registers == 3) v.q = last[-2], v.hasQ = true;
	return true;
}

extern "C" void vu_volume_kick(vu_state* s, uint32_t* memory, uint32_t address)
{
	auto& u = *reinterpret_cast<UNIT*>(s);
	address &= 0x3FF;
	const auto tag = memory + address * 4;
	if((tag[0] & 0xFFFF) == 0x8000 && !(tag[1] & 0x4000) && u.vpu->GetGif().IsBetweenPackets()) return; // see vu_kick
	if(g_hostQuads && !u.vpu->GetVif().IsScanning() && AddVolumes(u, memory, address)) return;
	SendVolumes(u);
	vu_kick(s, memory, address);
}

// For the log: the programs that take the most time, in percent of a core (the packets not counted)
void HostVu1Costs(double seconds)
{
	static uint32 last[2][PROGRAMS][5];
	// Reading the clock takes a while too: about once inside of what is measured for a packet, and once around
	static const double clockUs = []() { const uint32 start = NowUs(); for(int i = 0; i < 1000; i++) NowUs(); return (NowUs() - start) / 1000.0; }();
	struct COST
	{
		double percent, runs, us, kickUs, packets; // packets: per second
		const char* name;
	} costs[PROGRAMS];
	double all = 0, kicks = 0;
	for(unsigned i = 0; i < PROGRAMS; i++)
	{
		auto& c = costs[i] = {0, 0, 0, 0, 0, g_programs[i].name};
		double timed = 0, packets = 0;
		for(unsigned k = 0; k < 2; k++)
		{
			auto& u = g_units[k];
			const uint32 now[5] = {u.runs[i], u.timedRuns[i], u.timedUs[i], u.timedKickUs[i], u.timedKicks[i]};
			c.runs += now[0] - last[k][i][0], timed += now[1] - last[k][i][1], c.us += now[2] - last[k][i][2], c.kickUs += now[3] - last[k][i][3], packets += now[4] - last[k][i][4];
			memcpy(last[k][i], now, sizeof(now));
		}
		if(timed > 0) c.us /= timed, c.kickUs /= timed;
		c.us = std::max(c.us - c.kickUs - (timed > 0 ? packets / timed + 1 : 0) * clockUs, 0.0);
		c.kickUs = std::max(c.kickUs - (timed > 0 ? packets / timed : 0) * clockUs, 0.0);
		c.packets = timed > 0 ? packets / timed * c.runs / seconds : 0;
		c.percent = c.us * c.runs / seconds / 1e4;
		all += c.percent, kicks += c.kickUs * c.runs / seconds / 1e4;
	}
	std::partial_sort(costs, costs + 12, costs + PROGRAMS, [](const COST& a, const COST& b) { return a.percent > b.percent; });
	std::string line;
	char text[96];
	for(int k = 0; k < 12 && costs[k].percent > 0; k++)
		snprintf(text, sizeof(text), "%s %s %.1f %% (%.0f/s, %.0f us)", k ? "," : "", costs[k].name, costs[k].percent, costs[k].runs / seconds, costs[k].us), line += text;
	if(all > 0) HostLog("[STAT] vu1 programs: %.1f %% of a core in all, their packets %.1f %% |%s", all, kicks, line.c_str());
	std::partial_sort(costs, costs + 10, costs + PROGRAMS, [](const COST& a, const COST& b) { return a.packets > b.packets; });
	double packets = 0;
	for(const auto& c : costs) packets += c.packets;
	line.clear();
	for(int k = 0; k < 10 && costs[k].packets > 0; k++)
		snprintf(text, sizeof(text), "%s %s %.0f/s (%.1f for a run, %.1f us)", k ? "," : "", costs[k].name, costs[k].packets, costs[k].packets * seconds / costs[k].runs, costs[k].kickUs * costs[k].runs / seconds / costs[k].packets), line += text;
	if(packets > 0) HostLog("[STAT] vu1 packets: %.0f/s |%s", packets, line.c_str());
}

static const uint64 HASH_PRIME = 0x100000001B3ull;

static uint64 ChunkHash(const uint8* chunk)
{
	alignas(16) uint32 a[4] = {0x811C9DC5, 0x811C9DC6, 0x811C9DC7, 0x811C9DC8};
	uint32x4_t h = vld1q_u32(a), prime = vdupq_n_u32(0x01000193);
	for(int k = 0; k < 16; k++) h = vmulq_u32(veorq_u32(h, vld1q_u32(reinterpret_cast<const uint32*>(chunk) + k * 4)), prime);
	vst1q_u32(a, h);
	return static_cast<uint64>(a[2] * 0x01000193 ^ a[3]) << 32 | (a[0] * 0x01000193 ^ a[1]);
}

static bool Matches(UNIT& u, const VU1_PROGRAM& p, const uint8* micro)
{
	uint64 h = 0xCBF29CE484222325ull;
	for(auto r = p.ranges; r[0] != 0xFFFF; r += 2)
		for(uint32 a = r[0]; a < r[1];)
		{
			uint64 v;
			if(!(a & 255) && r[1] - a >= 256)
			{
				uint32 c = a / 256;
				if(!(u.hashed >> c & 1)) u.chunkHash[c] = ChunkHash(micro + a), u.hashed |= 1ull << c;
				v = u.chunkHash[c];
				a += 256;
			}
			else
			{
				memcpy(&v, micro + a, 8);
				a += 8;
			}
			h = (h ^ v) * HASH_PRIME;
		}
	return h == p.hash;
}

static uint8 GetStatus(UNIT& u, unsigned i, const uint8* micro)
{
	uint64 key = HASH_PRIME;
	for(uint64 m = g_programs[i].chunks; m; m &= m - 1)
	{
		uint32 c = __builtin_ctzll(m);
		if(!(u.hashed >> c & 1)) u.chunkHash[c] = ChunkHash(micro + c * 256), u.hashed |= 1ull << c;
		key = (key ^ u.chunkHash[c]) * HASH_PRIME;
		key ^= key >> 29;
	}
	for(auto& k : u.known[i])
		if(k.key == key && k.status != UNKNOWN) return k.status;
	auto& k = u.known[i][u.nextKnown[i]++ & 3];
	k.key = key;
	return k.status = Matches(u, g_programs[i], micro) ? PRESENT : ABSENT;
}

static const VU1_PROGRAM* Search(UNIT& u, const uint8* micro, uint32 address)
{
	static std::once_flag indexed;
	std::call_once(indexed, []() {
		for(unsigned i = PROGRAMS; i--;)
		{
			auto& first = g_first[g_programs[i].entry / 8];
			g_next[i] = first;
			first = i + 1;
		}
	});
	for(unsigned n = g_first[(address & 0x3FF8) / 8]; n; n = g_next[n - 1])
	{
		unsigned i = n - 1;
		if(u.checked[i] != u.changes) // has its code changed since?
		{
			for(uint64 c = g_programs[i].chunks; c; c &= c - 1)
				if(u.chunkChange[__builtin_ctzll(c)] > u.checked[i])
				{
					u.status[i] = UNKNOWN;
					break;
				}
			u.checked[i] = u.changes;
		}
		if(u.status[i] == UNKNOWN) u.status[i] = GetStatus(u, i, micro);
		if(u.status[i] != PRESENT || i < g_vu1From || i >= g_vu1To) continue;
		if(!g_said[i]) HostLog("[VU1] native program %s", g_programs[i].name);
		g_said[i] = true;
		return &g_programs[i];
	}
	return nullptr;
}

static const VU1_PROGRAM* Find(UNIT& u, const uint8* micro, uint32 address)
{
	if(u.changed)
	{
		u.changes++;
		for(uint32 half = 0; half < 2; half++)
			for(uint32 m = static_cast<uint32>(u.changed >> half * 32); m; m &= m - 1)
			{
				const uint32 c = half * 32 + __builtin_ctz(m);
				u.chunkChange[c] = u.changes;
				const uint64 h = ChunkHash(micro + c * 256);
				if(u.hashed && u.chunkHash[c] == h) continue;
				u.chunkHash[c] = h;
				uint64 part = (h + (c + 1) * 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull;
				part ^= part >> 32;
				part *= HASH_PRIME;
				u.content += part - u.chunkPart[c];
				u.chunkPart[c] = part;
			}
		u.hashed = ~0ull; // the first time, all of them have changed
		u.changed = 0;
	}
	const uint64 key = (u.content ^ address) * HASH_PRIME + 1;
	auto& f = u.found[key >> 40 & 255];
	if(f.key == key) return f.program;
	auto program = Search(u, micro, address);
	if(program) f.key = key, f.program = program; // an unknown one goes through the search each time: the JIT is slower anyway
	return program;
}

static inline void CopyVf(void* to, const void* from)
{
	auto d = static_cast<uint32*>(to);
	auto s = static_cast<const uint32*>(from);
	for(int i = 0; i < 128; i += 16)
	{
		__builtin_prefetch(s + i + 32);
		uint32x4_t a = vld1q_u32(s + i), b = vld1q_u32(s + i + 4), c = vld1q_u32(s + i + 8), e = vld1q_u32(s + i + 12);
		vst1q_u32(d + i, a), vst1q_u32(d + i + 4, b), vst1q_u32(d + i + 8, c), vst1q_u32(d + i + 12, e);
	}
}

void HostVu1Sync(bool keep, unsigned unit)
{
	auto& u = g_units[unit];
	if(!u.owner) return;
	auto& s = u.regs;
	auto& state = *u.owner;
	u.owner = nullptr;
	if(!keep) return;
	CopyVf(state.nCOP2, s.vf);
	memcpy(&state.nCOP2A, &s.acc, 16);
	for(int i = 0; i < 16; i++) state.nCOP2VI[i] = static_cast<uint16>(s.vi[i]);
	memcpy(&state.nCOP2Q, &s.q, 4);
	memcpy(&state.nCOP2I, &s.i, 4);
	memcpy(&state.nCOP2P, &s.p, 4);
	// nothing is pending in the pipelines once a program has ended
	state.pipeQ.counter = 0, memcpy(&state.pipeQ.heldValue, &s.q, 4);
	state.pipeP.counter = 0, memcpy(&state.pipeP.heldValue, &s.p, 4);
	state.nCOP2CF = s.clip;
	state.nCOP2R = s.pad[1];
	for(auto& v : state.pipeClip.values) v = s.clip;
}

// A program without a native version: the JIT takes it, slower. Its code and
// what it starts from are kept next to the log for a few runs, to write the
// missing version and to check it (records of UNKNOWN_RECORD bytes).
static const unsigned UNKNOWN_RECORD = 64 + 512 + 64 + 2 * 0x4000;
static void KeepUnknown(UNIT& u, CVpu& vpu, const MIPSSTATE& state, const uint8* micro, const uint8* mem, uint32 address)
{
	static struct
	{
		uint64 key;
		uint32 runs;
	} known[32];
	static unsigned count = 0;
	static std::mutex mutex;
	std::lock_guard<std::mutex> lock(mutex);
	uint32 c = (address & 0x3FFF) / 256;
	if(!(u.hashed >> c & 1)) u.chunkHash[c] = ChunkHash(micro + c * 256), u.hashed |= 1ull << c;
	uint64 key = u.chunkHash[c] ^ address;
	unsigned i = 0;
	while(i < count && known[i].key != key) i++;
	if(i == count)
	{
		if(count == 32) return;
		known[count++] = {key, 0};
	}
	uint32 run = ++known[i].runs;
	if((run & (run - 1)) || run > 512) return; // the runs 1, 2, 4... 512
	char path[80];
	int folder = snprintf(path, sizeof(path), "ux0:data/sm2vita/");
	snprintf(path + folder, sizeof(path) - folder, "vu1-%04x-%08x.bin", static_cast<unsigned>(address), static_cast<unsigned>(key ^ key >> 32));
	if(run == 1) HostLog("[VU1] no native program for %04X, given to the JIT: %s", static_cast<unsigned>(address), path + folder);
	FILE* f = fopen(path, run == 1 ? "wb" : "ab");
	if(!f) return;
	uint32 head[16] = {0x31555655, address, run, vpu.GetVif().GetTOP(), vpu.GetVif().GetITOP(), state.nCOP2Q, state.nCOP2I, state.nCOP2P, state.nCOP2CF, state.nCOP2R, state.nCOP2MF, state.nCOP2SF};
	memcpy(head + 12, &state.nCOP2A, 16);
	fwrite(head, 1, sizeof(head), f);
	fwrite(state.nCOP2, 1, 512, f);
	fwrite(state.nCOP2VI, 1, 64, f);
	fwrite(micro, 1, 0x4000, f);
	fwrite(mem, 1, 0x4000, f);
	fclose(f);
}

static inline void Own(UNIT& u, MIPSSTATE& state)
{
	auto& s = u.regs;
	if(u.owner != &state)
	{
		u.owner = &state;
		CopyVf(s.vf, state.nCOP2);
		memcpy(&s.acc, &state.nCOP2A, 16);
		for(int i = 0; i < 16; i++) s.vi[i] = static_cast<int16>(state.nCOP2VI[i]);
		memcpy(&s.q, &state.nCOP2Q, 4);
		memcpy(&s.i, &state.nCOP2I, 4);
		memcpy(&s.p, &state.nCOP2P, 4);
		s.clip = state.nCOP2CF;
		s.pad[1] = state.nCOP2R;
	}
	else
	{
		for(int i = 0; i < 16; i += 4) vst1q_s32(&s.vi[i], vmovl_s16(vmovn_s32(vld1q_s32(&s.vi[i]))));
	}
}

// For vu1_mesh.cpp: is it this program that goes on now? And the registers, for whoever works in its place.
bool HostVu1IsNext(CVpu& vpu, uint32 address, void (*run)(vu_state*, uint32_t*, uint32_t))
{
	auto& state = vpu.GetContext().m_State;
	if(state.nPC != address || !g_hostVu1Native) return false;
	auto program = Find(g_units[vpu.GetUnit()], vpu.GetMicroMemory(), address);
	return program && program->run == run;
}
// is it there, for later?
bool HostVu1Has(CVpu& vpu, uint32 address, void (*run)(vu_state*, uint32_t*, uint32_t))
{
	auto program = Find(g_units[vpu.GetUnit()], vpu.GetMicroMemory(), address);
	return program && program->run == run;
}
vu_state& HostVu1Registers(CVpu& vpu)
{
	auto& u = g_units[vpu.GetUnit()];
	Own(u, vpu.GetContext().m_State);
	u.vpu = &vpu;
	return u.regs;
}

// vu1_mesh.cpp: a program that is not of a model being kept
void HostModelOther(unsigned unit);
extern void (*g_modelProgram[2])(vu_state*, uint32_t*, uint32_t); // the one of the model being kept, or nullptr
extern uint32 g_modelScene[2]; // not 0: of scenery
void HostSceneRun(unsigned unit, void (*run)(vu_state*, uint32_t*, uint32_t), const uint32* memory, uint32 address);
bool HostBuildingRun(CVpu&, vu_state&, uint32* memory);
static void RunBuilding(vu_state* s, uint32_t* memory, uint32_t entry)
{
	if(!HostBuildingRun(HostVu1Unit(s), *s, memory)) vu_hand0000a(s, memory, entry);
}

bool HostVu1Run(CVpu& vpu, MIPSSTATE& state, const uint8* micro, uint8* mem, uint32 address)
{
	const unsigned unit = vpu.GetUnit();
	auto& u = g_units[unit];
	auto program = g_hostVu1Native ? Find(u, micro, address) : nullptr;
	if(!program)
	{
		HostModelOther(unit);
		HostVu1Sync(true, unit);
		if(g_hostVu1Native) KeepUnknown(u, vpu, state, micro, mem, address);
		return false;
	}

	if(g_modelProgram[unit] && program->run != g_modelProgram[unit]) HostModelOther(unit);
	if(g_modelScene[unit]) HostSceneRun(unit, program->run, reinterpret_cast<const uint32*>(mem), address);
	Own(u, state);
	auto& s = u.regs;
	s.mac = state.nCOP2MF;
	s.status = state.nCOP2SF;
	s.top = vpu.GetVif().GetTOP();
	s.itop = vpu.GetVif().GetITOP();
	s.pad[0] = 0;
	s.pad[2] = 0;
	u.vpu = &vpu;
	auto run = program->run;
	if(run == vu_hand0000a) run = RunBuilding;
	else if(unit == 1)
	{
		if(run == vu_hand0000b) run = vu_hand0000b_2;
		else if(run == vu_hand13b0) run = vu_hand13b0_2;
	}
	const unsigned number = program - g_programs;
	u.runs[number]++;
	if(!(++u.count & 63))
	{
		u.timed = true, u.kickUs = 0, u.kicks = 0;
		uint32 start = NowUs();
		run(&s, reinterpret_cast<uint32_t*>(mem), program->entry);
		u.timedUs[number] += NowUs() - start;
		u.timedKickUs[number] += u.kickUs;
		u.timedKicks[number] += u.kicks;
		u.timedRuns[number]++;
		u.timed = false;
	}
	else run(&s, reinterpret_cast<uint32_t*>(mem), program->entry);
	if(u.quads.count) SendQuads(u);
	u.quads.known = false;
	SendVolumes(u);

	if(s.pad[2]) // a computed jump out of the translated code: the JIT goes on
	{
		static int said = 0;
		if(said++ < 20) HostLog("[VU1] program %s: jump to %04X", program->name, static_cast<unsigned>(s.pad[2] & ~1u));
		HostVu1Sync(true, unit);
		state.nPC = s.pad[2] & ~1u;
		return false;
	}
	state.nPC = s.pad[0]; // MSCNT goes on from there
	return true;
}
