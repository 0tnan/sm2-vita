// The people in the streets by the GPU. A piece of list has several batches of vertices that never change, each vertex with the
// number of its bone; the bones came just before, in another piece. The program (0x1720 and 0x17a0: see ../../vu/loop1b48.h for
// what it computes) starts once for each batch. All the batches of a piece are one drawing here: what the GPU receives of them
// is made the second time that the piece is seen, and after that only the bones and the constants go to it.
//
// The program drops the vertices out of its volume, and cuts the triangles again (0x1d40): when some could be, it runs as usual.
#include <cstring>
#include "vu1_people.h"

enum
{
	LAST = 0x17D0, // here the third batch of the memory: it is there already, the start at 17A0 before this one did nothing
	MEMORY = 0x400,
	END = PEOPLE_BONE + PEOPLE_MOST * 4, // the large batches go where the first bones would be: they have fewer
	TAG = 0x8000, // a packet's only tag
};
static struct RECORD
{
	HOST_MODEL* model;
	SCENE_VERTEX* out;
	uint32 room, batches, wanted;
	bool good;
	int32 low[PEOPLE_MOST][3], high[PEOPLE_MOST][3];
	uint32 vertices[PEOPLE_MOST];
} g_records[2];

static inline uint32 Word(float32x4_t v, int i)
{
	uint32 w[4];
	vst1q_u32(w, vreinterpretq_u32_f32(v));
	return w[i];
}

void PeopleRecordStart(unsigned unit, HOST_MODEL& model, SCENE_VERTEX* out, uint32 room)
{
	auto& r = g_records[unit];
	r.model = &model, r.out = out, r.room = room, r.batches = r.wanted = 0, r.good = true;
	for(uint32 i = 0; i < PEOPLE_MOST; i++)
	{
		for(int a = 0; a < 3; a++) r.low[i][a] = INT32_MAX, r.high[i][a] = INT32_MIN;
		r.vertices[i] = 0;
	}
	model.batches.clear();
}

bool PeopleRecordRun(unsigned unit, const vu_state& s, const uint32* memory, uint32 address)
{
	auto& r = g_records[unit];
	auto& model = *r.model;
	if(!r.good) return false;
	r.good = false; // until it is there
	uint32 base, left;
	if(address == PEOPLE_START)
	{
		if(r.wanted) return false;
		r.wanted = memory[1 * 4] & 0xFFFF;
		base = memory[0] & 0xFFFF, left = std::min<uint32>(r.wanted, 3);
		if(!r.wanted) return false;
	}
	else base = Word(s.vf[20], 0) & 0xFFFF, left = (address == LAST) ? 0 : s.vi[4] & 0xFFFF;
	if(!r.wanted) return false;
	if(address != LAST && left == 1) return r.good = true; // nothing yet
	const uint32 bones = base + 1 + (memory[1 * 4 + 1] & 0xFFFF);
	if(base >= MEMORY) return false;
	const uint32 count = memory[base * 4] & 0x7FFF;
	if((memory[base * 4] != (TAG | count)) || (count < 3) || (count > r.room - model.count) || (base + 1 + count * 3 > END) || (bones + count * 2 > END)) return false;
	model.triangles.resize((model.count + count + 31) / 32);
	for(uint32 i = 0; i < count; i++)
	{
		auto v = reinterpret_cast<const int32*>(memory + (base + 1 + i * 3) * 4);
		const uint32 bone = (memory[(bones + i * 2) * 4] & 0xFFFF) - PEOPLE_BONE;
		if((bone & 3) || (bone / 4 >= PEOPLE_MOST)) return false;
		SCENE_VERTEX to = {};
		uint32 lost = 0;
		for(int a = 0; a < 3; a++)
		{
			const int32 place = v[8 + a];
			to.position[a] = static_cast<int16>(place);
			lost |= (place != to.position[a]) | (static_cast<uint32>(v[4 + a]) > 255);
			r.low[bone / 4][a] = std::min(r.low[bone / 4][a], place), r.high[bone / 4][a] = std::max(r.high[bone / 4][a], place);
		}
		for(int a = 0; a < 2; a++) to.st[a] = static_cast<int16>(v[a]), lost |= v[a] != to.st[a];
		if(lost) return false;
		to.fourth = v[4], to.normalY = v[5], to.normalZ = v[6], to.color[0] = bone;
		memcpy(static_cast<void*>(r.out + model.count + i), &to, sizeof(to));
		r.vertices[bone / 4]++;
		if((i >= 2) && !(v[11] & 0x8000)) model.triangles[(model.count + i) / 32] |= 1u << ((model.count + i) % 32);
	}
	model.count += count;
	r.batches++;
	return r.good = true;
}

bool PeopleRecordEnd(unsigned unit)
{
	auto& r = g_records[unit];
	auto& model = *r.model;
	if(!r.good || !r.wanted || (r.batches != r.wanted)) return false;
	for(uint32 i = 0; i < PEOPLE_MOST; i++)
	{
		if(!r.vertices[i]) continue;
		HOST_MODEL::BATCH bone = {i * 4, r.vertices[i], {}, {}}; // what follows it
		for(int a = 0; a < 3; a++) bone.center[a] = (r.high[i][a] + r.low[i][a]) * 0.5f, bone.half[a] = (r.high[i][a] - r.low[i][a]) * 0.5f;
		model.batches.push_back(bone);
	}
	return true;
}

static inline float32x4_t Extent(const float32x4_t* columns, float32x4_t half)
{
	return vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(vabsq_f32(columns[0]), vget_low_f32(half), 0), vabsq_f32(columns[1]), vget_low_f32(half), 1), vabsq_f32(columns[2]), vget_high_f32(half), 0);
}
static inline float32x4_t Turn(const float32x4_t* columns, float32x4_t p)
{
	return vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(columns[3], columns[0], vget_low_f32(p), 0), columns[1], vget_low_f32(p), 1), columns[2], vget_high_f32(p), 0);
}

bool PeopleAreInside(const HOST_MODEL& model, const vu_state& s, const uint32* memory)
{
	const auto bones = reinterpret_cast<const float*>(memory + PEOPLE_BONE * 4);
	const float32x2_t scale = vdup_lane_f32(vget_high_f32(s.vf[18]), 1);
	float32x4_t low = vdupq_n_f32(3e38f), high = vdupq_n_f32(-3e38f);
	for(const auto& bone : model.batches)
	{
		const float32x4x4_t b = {{vld1q_f32(bones + bone.first * 4), vld1q_f32(bones + bone.first * 4 + 4), vld1q_f32(bones + bone.first * 4 + 8), vld1q_f32(bones + bone.first * 4 + 12)}};
		const float32x4_t center = Turn(b.val, vmulq_lane_f32(vld1q_f32(bone.center), scale, 0)), half = Extent(b.val, vmulq_lane_f32(vld1q_f32(bone.half), scale, 0));
		low = vminq_f32(low, vsubq_f32(center, half)), high = vmaxq_f32(high, vaddq_f32(center, half));
	}
	const float32x4_t c = vmulq_n_f32(vaddq_f32(low, high), 0.5f), e = vmulq_n_f32(vsubq_f32(high, low), 0.5005f);
	// w - x, w - y, w - z, then w + x, w + y, w + z: each over 0 at the corner of the box where it is the least. Not |x| under w:
	// z and w go together
	uint32x4_t out = vdupq_n_u32(0);
	for(int side = 0; side < 2; side++)
	{
		float32x4_t planes[4];
		for(int j = 0; j < 4; j++)
		{
			const float32x4_t w = vdupq_lane_f32(vget_high_f32(s.vf[4 + j]), 1);
			planes[j] = side ? vaddq_f32(w, s.vf[4 + j]) : vsubq_f32(w, s.vf[4 + j]);
		}
		out = vorrq_u32(out, vmvnq_u32(vcgtq_f32(vsubq_f32(Turn(planes, c), Extent(planes, e)), vdupq_n_f32(0))));
	}
	const uint32x2_t any = vorr_u32(vget_low_u32(out), vdup_lane_u32(vget_high_u32(out), 0));
	return vget_lane_u64(vreinterpret_u64_u32(any), 0) == 0;
}

void PeopleConstants(const vu_state& s, float32x4_t* k)
{
	const auto lane = [](float32x4_t v, int i) { float f[4]; vst1q_f32(f, v); return f[i]; };
	const auto quad = [](float x, float y, float z, float w) { const float f[4] = {x, y, z, w}; return vld1q_f32(f); };
	k[0] = quad(lane(s.vf[18], 3), 1.0f / 124, lane(s.vf[19], 3), 16);
	k[1] = quad(lane(s.vf[16], 0), lane(s.vf[16], 1), 0, static_cast<float>(Word(s.vf[17], 3) & 0xFF));
	for(int j = 0; j < 4; j++) k[2 + j] = vmlaq_lane_f32(vmulq_f32(s.vf[4 + j], s.vf[2]), s.vf[3], vget_high_f32(s.vf[4 + j]), 1);
	for(int j = 0; j < 3; j++) k[6 + j] = s.vf[8 + j];
	for(int j = 0; j < 4; j++) k[9 + j] = s.vf[11 + j];
	k[13] = s.vf[15];
	for(int j = 14; j < SCENE_CONSTANTS; j++) k[j] = vdupq_n_f32(0);
}
