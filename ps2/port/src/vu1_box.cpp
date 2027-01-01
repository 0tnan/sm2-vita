// Program 0298 (see ../vu1/hand0298.c), for the pieces of list that never change: a start (0018), then up to eleven boxes at a
// time, each group with its own CLAMP. All of them do. What is left to the CPU is which of its faces a box shows, four boxes
// at a time; the GPU does the corners from the 20 bytes of the box (GS_BOX_VS).
//
// One difference: when the last box of a group is too near to be drawn, the program goes on with whatever is after it in the
// memory, up to a box that it can draw. Not here.
#include <cstring>
#include "vu1_box_model.h"

#define INLINE inline __attribute__((always_inline))

enum
{
	FIRST_BUFFER = 0x3A, // quadwords: the groups go to one and the other
	SECOND_BUFFER = 0x68,
	MOST_BOXES = 11, // in a group
	ALIGNMENT = 8,   // boxes: the codes of a drawing start with a word
};

bool BoxModelRead(HOST_MODEL& model, const uint8* start, uint32 size, std::vector<BOX_DATA>& boxes)
{
	auto w = reinterpret_cast<const uint32*>(start);
	const auto end = w + size / 4;
	const auto next = [&]() { while(w != end && !*w) w++; return w != end ? *w++ : 0; };
	boxes.clear(), model.groups.clear(), model.boxes.clear();
	model.runs = 0, model.lastBoxes = 0;
	if(next() != 0x01000104 || next() != 0x17000000) return false; // STCYCL 1, 4; MSCNT
	for(;;)
	{
		const uint32 header = next();
		if(!header) break;
		const uint32 to = model.runs & 1 ? SECOND_BUFFER : FIRST_BUFFER;
		if(header != (0x68010000 | to) || end - w < 3 + 1) return false; // V3-32
		const uint64 clamp = w[0] | static_cast<uint64>(w[1]) << 32;
		const uint32 count = w[2];
		w += 3;
		if(!count || count > MOST_BOXES || end - w < static_cast<ptrdiff_t>(1 + count * 2 + 1 + count * 2 + 1 + count)) return false;
		if(*w++ != (0x64004000 | count << 16 | (to + 1))) return false; // V2-32
		auto place = reinterpret_cast<const float*>(w);
		w += count * 2;
		if(*w++ != (0x6D004000 | count << 16 | (to + 2))) return false; // V4-16
		auto raw = reinterpret_cast<const uint16*>(w);
		w += count * 2;
		if(*w++ != (0x6E004000 | count << 16 | (to + 4))) return false; // V4-8
		auto bytes = reinterpret_cast<const uint8*>(w);
		w += count;
		if(next() != 0x17000000) return false;
		if(model.groups.empty() || model.groups.back().clamp != clamp)
		{
			while(boxes.size() % ALIGNMENT) boxes.push_back(BOX_DATA{});
			model.groups.push_back({clamp, static_cast<uint32>(boxes.size()), 0});
		}
		for(uint32 i = 0; i < count; i++)
			boxes.push_back({place[i * 2], place[i * 2 + 1], raw[i * 4], raw[i * 4 + 1], raw[i * 4 + 2], raw[i * 4 + 3], bytes[i * 4], bytes[i * 4 + 1], {bytes[i * 4 + 2], bytes[i * 4 + 3]}});
		model.groups.back().count += count;
		model.runs++, model.lastBoxes = count;
	}
	if(!model.runs) return false;
	while(boxes.size() % ALIGNMENT) boxes.push_back(BOX_DATA{});

	// for the CPU: the same, four by four, and a box around them all
	model.boxes.resize(boxes.size() / 4);
	for(uint32 i = 0; i < boxes.size(); i++)
	{
		auto& four = model.boxes[i / 4];
		const auto& box = boxes[i];
		const uint32 k = i % 4;
		four.x[k] = box.x, four.z[k] = box.z, four.y[k] = box.y, four.height[k] = box.height, four.sine[k] = box.sine, four.cosine[k] = box.cosine, four.width[k] = box.width, four.depth[k] = box.depth;
	}
	float low[3] = {1e30f, 1e30f, 1e30f}, high[3] = {-1e30f, -1e30f, -1e30f};
	for(const auto& group : model.groups)
		for(uint32 i = group.first; i < group.first + group.count; i++)
		{
			const auto& box = boxes[i];
			const float around = (box.width + box.depth) * 0.5f; // more than its corners need
			low[0] = std::min(low[0], box.x - around), high[0] = std::max(high[0], box.x + around);
			low[1] = std::min<float>(low[1], box.y), high[1] = std::max<float>(high[1], static_cast<float>(box.y) + box.height);
			low[2] = std::min(low[2], box.z - around), high[2] = std::max(high[2], box.z + around);
		}
	for(int a = 0; a < 3; a++) model.center[a] = (low[a] + high[a]) * 0.5f, model.half[a] = (high[a] - low[a]) * 0.5f;
	for(int a = 0; a < 3; a++) if(!(std::fabs(model.center[a]) < 1e6f) || !(model.half[a] < 1e6f)) return false;
	return true;
}

static INLINE float32x4_t Memory(const uint32* memory, uint32 place) { return vld1q_f32(reinterpret_cast<const float*>(memory + place * 4)); }
static INLINE float Number(uint32 bits) { float f; memcpy(&f, &bits, 4); return f; }

void BoxModelConstants(const vu_state& s, const uint32* memory, float32x4_t* k)
{
	const auto put = [k](int i, float x, float y, float z, float w) { const float f[4] = {x, y, z, w}; k[i] = vld1q_f32(f); };
	const auto lane = [](float32x4_t v, int i) { float f[4]; vst1q_f32(f, v); return f[i]; };
	const auto word = [memory](uint32 place, uint32 i) { return Number(memory[place * 4 + i]); };
	put(0, Number(0x38000080), Number(0xBE4CCCCD), lane(s.vf[8], 1), 16);
	put(1, lane(s.vf[8], 0), lane(s.vf[8], 2), word(1017, 3), word(1017, 3));
	const float32x4_t scale = Memory(memory, 16), offset = Memory(memory, 1012);
	for(uint32 i = 0; i < 4; i++)
	{
		const float32x4_t row = Memory(memory, 1013 + i);
		k[2 + i] = vmlaq_f32(vmulq_lane_f32(scale, vget_high_f32(row), 1), offset, row);
	}
	k[6] = Memory(memory, 30), k[7] = Memory(memory, 32);
	k[8] = Memory(memory, 1018);
	k[9] = vsetq_lane_f32(128, Memory(memory, 1017), 3); // the program leaves what was there before
	for(uint32 i = 0; i < 4; i++) k[10 + i] = s.vf[4 + i];
	k[14] = vsetq_lane_f32(lane(s.vf[2], 0), s.vf[9], 3);
	put(15, word(47, 0), word(47, 1), word(47, 3), 16 * (word(48, 2) - 1));
	k[16] = s.vf[3];
	k[17] = vcvtq_f32_u32(vandq_u32(vreinterpretq_u32_f32(s.vf[10]), vdupq_n_u32(0xFF)));
}

bool BoxModelLook(const HOST_MODEL& model, const vu_state& s, const uint32* memory, std::vector<uint32>& codes)
{
	const float32x4_t eye = s.vf[9];
	const float nearest = Number(memory[48 * 4]), near = vgetq_lane_f32(s.vf[1], 1);
	// the volume that a box has to be in, all of it: for each of its planes, how far above it a place is
	float32x4_t planes[6]; // x, y and z of the place, and what is added
	{
		float32x4x4_t m; // by columns
		float f[16];
		for(int i = 0; i < 4; i++) vst1q_f32(f + i * 4, Memory(memory, 1013 + i));
		m = vld4q_f32(f);
		for(int i = 0; i < 3; i++) planes[i * 2] = vaddq_f32(m.val[3], m.val[i]), planes[i * 2 + 1] = vsubq_f32(m.val[3], m.val[i]);
	}
	// what is so for all of the boxes: most of the planes have them all on their good side
	uint32 cutting = 0;
	for(const auto plane : planes)
	{
		float p[4];
		vst1q_f32(p, plane);
		const float at = p[0] * model.center[0] + p[1] * model.center[1] + p[2] * model.center[2] + p[3], around = std::fabs(p[0]) * model.half[0] + std::fabs(p[1]) * model.half[1] + std::fabs(p[2]) * model.half[2];
		if(at + around < 0) return false;
		if(at - around < 0) planes[cutting++] = plane; // written over one already read
	}
	const bool inside = !cutting;
	float least = 0, most = 0; // squares of the distances
	float e[4];
	vst1q_f32(e, eye);
	for(int a = 0; a < 3; a++)
	{
		const float d = std::fabs(e[a] - model.center[a]), l = std::max(d - model.half[a], 0.0f), m = d + model.half[a];
		least += l * l, most += m * m;
	}
	if(most < nearest) return false;
	const bool measured = least < nearest || (least < near && most >= near);
	const uint32x4_t allNear = vdupq_n_u32(most < near ? 4 : 0);

	const float32x4_t ex = vdupq_n_f32(e[0]), ey = vdupq_n_f32(e[1]), ez = vdupq_n_f32(e[2]), one = vdupq_n_f32(1), zero = vdupq_n_f32(0), half = vdupq_n_f32(0.5f);
	const float32x2_t scale = vdup_n_f32(Number(0x38000080));
	static const uint16 weights[4] = {1, 16, 256, 4096};
	const uint16x4_t weight = vld1_u16(weights);
	codes.resize(model.boxes.size() / 2);
	auto out = reinterpret_cast<uint16*>(codes.data());
	uint32x4_t any = vdupq_n_u32(0);
	for(const auto& four : model.boxes)
	{
		__builtin_prefetch(&four + 3), __builtin_prefetch(reinterpret_cast<const uint8*>(&four + 3) + 48);
		const float32x4_t x = vld1q_f32(four.x), z = vld1q_f32(four.z);
		const float32x4_t sine = vsubq_f32(vmulq_lane_f32(vcvtq_f32_u32(vmovl_u16(vld1_u16(four.sine))), scale, 0), one);
		const float32x4_t cosine = vsubq_f32(vmulq_lane_f32(vcvtq_f32_u32(vmovl_u16(vld1_u16(four.cosine))), scale, 0), one);
		const float32x4_t dx = vsubq_f32(ex, x), dz = vsubq_f32(ez, z);
		// the sides that the eye is on
		const float32x4_t a = vmlaq_f32(vmulq_f32(dx, cosine), dz, sine), b = vmlsq_f32(vmulq_f32(dz, cosine), dx, sine);
		uint32x4_t code = vorrq_u32(vbicq_u32(vdupq_n_u32(1), vcgtq_f32(a, zero)), vbicq_u32(vdupq_n_u32(2), vcgtq_f32(b, zero)));
		code = vaddq_u32(code, vdupq_n_u32(1));
		if(!measured) code = vaddq_u32(code, allNear);
		if(measured || !inside)
		{
			const float32x4_t y = vcvtq_f32_u32(vmovl_u16(vld1_u16(four.y))), height = vcvtq_f32_u32(vmovl_u16(vld1_u16(four.height)));
			if(measured)
			{
				const float32x4_t dy = vsubq_f32(ey, y), above = vmaxq_f32(vsubq_f32(dy, height), zero), below = vmaxq_f32(vnegq_f32(dy), zero);
				const float32x4_t d = vaddq_f32(vaddq_f32(vmlaq_f32(vmulq_f32(dx, dx), dz, dz), vmulq_f32(above, above)), vmulq_f32(below, below));
				code = vaddq_u32(code, vandq_u32(vcltq_f32(d, vdupq_n_f32(near)), vdupq_n_u32(4)));
				code = vbicq_u32(code, vcltq_f32(d, vdupq_n_f32(nearest)));
			}
			if(!inside)
			{
				const uint16x4_t sizes = vget_low_u16(vmovl_u8(vld1_u8(four.width))), sizes2 = vget_high_u16(vmovl_u8(vld1_u8(four.width)));
				const float32x4_t width = vmulq_f32(vcvtq_f32_u32(vmovl_u16(sizes)), half), depth = vmulq_f32(vcvtq_f32_u32(vmovl_u16(sizes2)), half), up = vmulq_f32(height, half), cy = vaddq_f32(y, up);
				const float32x4_t ax = vmulq_f32(cosine, width), az = vmulq_f32(sine, width), bx = vmulq_f32(sine, depth), bz = vmulq_f32(cosine, depth);
				uint32x4_t beyond = vdupq_n_u32(0);
				for(uint32 i = 0; i < cutting; i++)
				{
					const float32x4_t p = planes[i];
					const float32x2_t xy = vget_low_f32(p), zw = vget_high_f32(p);
					const float32x4_t at = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vdupq_lane_f32(zw, 1), x, xy, 0), cy, xy, 1), z, zw, 0);
					const float32x4_t alongA = vabsq_f32(vmlaq_lane_f32(vmulq_lane_f32(ax, xy, 0), az, zw, 0)), alongB = vabsq_f32(vmlsq_lane_f32(vmulq_lane_f32(bz, zw, 0), bx, xy, 0));
					const float32x4_t around = vmlaq_lane_f32(vaddq_f32(alongA, alongB), up, vabs_f32(xy), 1);
					beyond = vorrq_u32(beyond, vcltq_f32(at, around));
				}
				code = vbicq_u32(code, beyond);
			}
		}
		any = vorrq_u32(any, code);
		uint16x4_t sum = vmul_u16(vmovn_u32(code), weight);
		sum = vpadd_u16(sum, sum), sum = vpadd_u16(sum, sum);
		vst1_lane_u16(out++, sum, 0);
	}
	const uint32x2_t some = vorr_u32(vget_low_u32(any), vget_high_u32(any));
	if(!vget_lane_u64(vreinterpret_u64_u32(some), 0)) return false;
	// the places between two groups hold nothing
	uint32 left = 0;
	for(uint32 i = 0; i < model.groups.size(); i++)
	{
		const auto& group = model.groups[i];
		const uint32 last = group.first + group.count;
		if(last % 8) codes[last / 8] &= (1u << (last % 8 * 4)) - 1;
		for(uint32 word = group.first / 8; word * 8 < last; word++) left |= codes[word];
	}
	return left != 0;
}

void BoxModelLeave(const HOST_MODEL& model, vu_state& s, const std::vector<uint32>& codes)
{
	uint32 drawn = 0;
	for(auto word : codes)
	{
		word |= word >> 1, word |= word >> 2, word &= 0x11111111;
		drawn += word * 0x11111111 >> 28; // eight at most
	}
	const bool oddRuns = model.runs & 1, oddBoxes = drawn & 1;
	s.vi[2] = oddRuns ? SECOND_BUFFER : FIRST_BUFFER, s.vi[3] = oddRuns ? FIRST_BUFFER : SECOND_BUFFER;
	s.vi[4] = oddBoxes ? 0xBB : 0x96, s.vi[5] = oddBoxes ? 0x96 : 0xBB;
	s.vi[1] = s.vi[8] = s.vi[9] = s.vi[5];
	s.vi[6] = 0;
	s.vi[7] = s.vi[3] + 1 + model.lastBoxes * 4;
	s.vi[10] = 0x8000;
}
