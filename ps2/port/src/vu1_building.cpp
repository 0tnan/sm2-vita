// Program 0000a of VU1 (../../vu/hand0000a.c, ../../vu/prog0000a.c for all of it) makes a building from some thirty numbers: its
// middle, two axes, its height, how its walls are divided. They are the same in every image; what changes is the camera. Here
// the four faces are made once, as the program would; after that only the faces that show and the constants go to the GPU.
//
// In its order: the mirrors (flag 20: a plain face with the sky in it) or the plaster (flag 10), the walls by floors of 15
// units, two textures by turns; then what is around the building: under the roof (4), at the bottom (2), at some heights
// (memory 86 and on), and the bases under the ground floor, each with its texture (memory 62 and on).
//
// Left to the program: a building that goes behind the camera, or that is very wide on the screen.
#include <cmath>
#include <cstring>
#include "vu1_building.h"

enum // quadwords of the memory
{
	VIEW = 3, // to the camera, without its perspective
	CLIP = 11,
	SCALE = 15,
	TAG = 19,
	FRAME = 22,
	LIGHT = 30,
	SHADE = 38,
	MIDDLE = 42,
	AXES = 43,
	OPACITY = 45,
	COLOR = 46,
	NUMBERS = 47, // height, flags, bases, bands
	SECTIONS = 48,
	HIDDEN = 50,
	BANDS = 85,
	TALLER = 93,
};
enum // flags
{
	RAISED = 0x2,
	ROOF = 0x4,
	WIDE = 0x8,
	PLASTER = 0x10,
	MIRRORS = 0x20,
	NO_WALLS = 0x40,
	NOTHING_AROUND = 0x80,
};
enum { MIRROR_TEXTURE = 60, PLASTER_TEXTURE = 58, WALL_TEXTURE = 52, AROUND_TEXTURE = 56, BASE_TEXTURE = 62 };

static inline const float* Floats(const uint32* memory, uint32 place) { return reinterpret_cast<const float*>(memory + place * 4); }
static inline const uint32* Words(const uint32* memory, uint32 place) { return memory + place * 4; }
static inline float32x4_t Quad(const uint32* memory, uint32 place) { return vld1q_f32(Floats(memory, place)); }

bool BuildingKey(const uint32* memory, uint32 (&key)[BUILDING::KEY], uint32& words)
{
	const uint32 *numbers = Words(memory, NUMBERS), *sections = Words(memory, SECTIONS);
	const uint32 bases = numbers[2], bands = numbers[3];
	if((numbers[1] & NO_WALLS) || bases > 6 || bands > 7) return false;
	vst1q_u32(key, vld1q_u32(Words(memory, MIDDLE)));
	key[3] = numbers[1] & 0xFFFF;
	vst1q_u32(key + 4, vld1q_u32(Words(memory, AXES))), vst1q_u32(key + 8, vld1q_u32(Words(memory, AXES + 1)));
	vst1q_u32(key + 12, vld1q_u32(numbers)), vst1q_u32(key + 16, vld1q_u32(sections));
	key[20] = Words(memory, HIDDEN)[1] & 15, key[21] = Words(memory, TALLER)[1] & 0x80;
	uint32 n = 22;
	for(int i = 0; i < 4; i += 2)
	{
		const uint32 from = sections[i], count = sections[i + 1];
		if(!count || count > 4 || from < 94 || from > 200) return false;
		for(uint32 k = 0; k < count; k++) memcpy(key + n, Words(memory, from + k), 8), key[n + 2] = Words(memory, from + k)[3] & 3, n += 3;
	}
	for(uint32 i = 0; i < bands; i++) key[n++] = Words(memory, BANDS + 1 + i)[1] & 0xFF;
	words = n;
	static_assert(22 + 8 * 3 + 7 <= BUILDING::KEY);
	return true;
}

bool BuildingRead(const uint32* memory, BUILDING& b, std::vector<BUILDING_VERTEX>& out)
{
	const float *middle = Floats(memory, MIDDLE), *axisA = Floats(memory, AXES), *axisB = Floats(memory, AXES + 1);
	const uint32 *numbers = Words(memory, NUMBERS), *sections = Words(memory, SECTIONS);
	const uint32 flags = numbers[1], bases = numbers[2], bands = numbers[3], hidden = Words(memory, HIDDEN)[1];
	const bool taller = Words(memory, TALLER)[1] & 0x80;
	float height = Floats(memory, NUMBERS)[0];
	if((flags & ROOF) && taller) height -= 1;
	if(!(height >= 0 && height < 1200)) return false; // 0: only what is under it and around
	float corner[5][3];
	for(int a = 0; a < 3; a++)
	{
		const float A = axisA[a] * axisA[3], B = axisB[a] * axisB[3];
		corner[0][a] = (middle[a] - A) - B, corner[1][a] = (middle[a] + A) - B, corner[2][a] = (middle[a] + A) + B, corner[3][a] = (middle[a] - A) + B;
		corner[4][a] = corner[0][a];
	}
	out.clear(), b.faces.clear(), b.parts = 0;
	const auto start = [&](uint32 texture, bool mirror, bool base) { b.part[b.parts++] = {static_cast<uint16>(b.faces.size()), 0, static_cast<uint8>(texture), mirror, base}; };
	const auto end = [&]() {
		auto& part = b.part[b.parts - 1];
		part.count = static_cast<uint16>(b.faces.size() - part.first);
	};
	// between two corners of a face, both with their texture; the order is that of a strip, for the two triangles that the program's fan has
	const auto add = [&](uint32 face, uint32 depth, bool plain, const float* p, const float* q, float y0, float y1, float s0, float t0, float s1, float t1) {
		const auto put = [&](const float* at, float y, float s, float t) { out.push_back({{at[0], y, at[2]}, {s, t}, static_cast<uint8>(face), static_cast<uint8>(depth), plain, 0}); };
		put(q, y0, s1, t0), put(q, y1, s1, t1), put(p, y0, s0, t0), put(p, y1, s0, t1);
		b.faces.push_back(static_cast<uint8>(face));
	};
	enum { FARTHER = 198, SAME = 200, NEARER = 201 }; // two hundredths of the depth

	// what is under the walls, but where the ground hides it
	const float under = bases * 5.0f, below = under + ((flags & RAISED) ? 2.0f : 0.0f);
	const auto lowest = [&](uint32 face) { return (hidden >> face & 1) ? below - under : below; };
	if(flags & MIRRORS)
	{
		start(MIRROR_TEXTURE, true, false);
		for(uint32 i = 0; i < BUILDING_FACES; i++) add(i, SAME, false, corner[i], corner[i + 1], corner[i][1] - lowest(i), corner[i][1] + height, 0, 0, 0, 0);
		end();
	}
	if(flags & PLASTER)
	{
		const float across = (flags & WIDE) ? 0.08f : 0.04f, up = -0.02f;
		start(PLASTER_TEXTURE, false, false);
		for(uint32 i = 0; i < BUILDING_FACES; i++)
			add(i, FARTHER, true, corner[i], corner[i + 1], corner[i][1] - lowest(i), corner[i + 1][1] + height, 0, 0.02f - up * lowest(i), across * ((i & 1) ? axisB : axisA)[3], up * height + 0.02f);
		end();
	}
	const float across = (flags & WIDE) ? 0.4f : 0.2f, up = -0.2f;
	struct SECTION { float from[3], to[3], s0, s1; uint32 texture; };
	const auto section = [&](uint32 face, uint32 k) {
		const float* range = Floats(memory, sections[(face & 1) * 2] + k);
		const uint32 kind = Words(memory, sections[(face & 1) * 2] + k)[3];
		SECTION s;
		for(int a = 0; a < 3; a++)
		{
			s.from[a] = corner[face][a] * range[0] + corner[face + 1][a] * (1 - range[0]);
			s.to[a] = corner[face][a] * range[1] + corner[face + 1][a] * (1 - range[1]);
		}
		const float length = across * ((range[1] - range[0]) * ((face & 1) ? axisB : axisA)[3]);
		s.s0 = (kind & 2) ? length : 0, s.s1 = (kind & 2) ? 0 : length, s.texture = kind & 1;
		return s;
	};
	const auto count = [&](uint32 face) { return sections[(face & 1) * 2 + 1]; };
	for(uint32 texture = 0; texture < 2 && height > 0; texture++)
	{
		start(WALL_TEXTURE + texture * 2, false, false);
		for(uint32 i = 0; i < BUILDING_FACES; i++)
			for(uint32 k = 0; k < count(i); k++)
			{
				const auto s = section(i, k);
				if(s.texture != texture) continue;
				float left = height, y = s.from[1], t = 0.2f;
				for(;;)
				{
					const float floor = std::min(left, 15.0f), t0 = t - truncf(t), t1 = up * floor + t0, y1 = floor + y;
					if(b.faces.size() >= BUILDING::MOST_QUADS) return false;
					add(i, SAME, false, s.from, s.to, y, y1, s.s0, t0, s.s1, t1);
					left -= floor, y = y1, t = t1;
					if(!(left > 0)) break;
				}
			}
		end();
	}
	if(!(flags & NOTHING_AROUND))
	{
		const auto around = [&](float y, float size, uint32 depth) {
			for(uint32 i = 0; i < BUILDING_FACES; i++)
				for(uint32 k = 0; k < count(i); k++)
				{
					const auto s = section(i, k);
					add(i, depth, false, s.from, s.to, y, y + size, s.s0, 1, s.s1, 0);
				}
		};
		start(AROUND_TEXTURE, false, false);
		if(flags & ROOF) around(middle[1] + height, taller ? 3.0f : 2.0f, SAME);
		if(flags & RAISED) around(middle[1] - 2, 2, SAME);
		for(uint32 i = bands; i > 0; i--)
		{
			const uint32 where = Words(memory, BANDS + i)[1];
			const bool more = where & 0x80;
			around((more ? middle[1] + 2 : middle[1]) + (where & 0x7F) * 5.0f, more ? 3.0f : 2.0f, NEARER);
		}
		end();
		float y = (flags & RAISED) ? middle[1] - 2 : middle[1];
		const float size = (flags & WIDE) ? 2.0f : 5.0f;
		for(uint32 i = 0; i < bases; i++)
		{
			start(BASE_TEXTURE + i * 2, false, true);
			y -= size;
			around(y, size, NEARER);
			end();
		}
	}
	if(b.faces.size() > BUILDING::MOST_QUADS) return false;
	b.quads = static_cast<uint32>(b.faces.size());
	float low[3] = {1e30f, 1e30f, 1e30f}, high[3] = {-1e30f, -1e30f, -1e30f};
	for(const auto& v : out)
		for(int a = 0; a < 3; a++) low[a] = std::min(low[a], v.place[a]), high[a] = std::max(high[a], v.place[a]);
	for(int a = 0; a < 3; a++)
	{
		b.center[a] = (low[a] + high[a]) * 0.5f, b.half[a] = (high[a] - low[a]) * 0.5f;
		if(!(std::fabs(b.center[a]) < 1e6f) || !(b.half[a] < 1e5f)) return false;
	}
	return true;
}

BUILDING_VIEW BuildingLook(const uint32* memory, const BUILDING& b)
{
	// for each plane, how far above it the middle is, and how much the rest can be lower
	float32x4x4_t rows; // by columns: x, y, z and w of the four rows of the matrix
	{
		float f[16];
		for(int i = 0; i < 4; i++) vst1q_f32(f + i * 4, Quad(memory, CLIP + i));
		rows = vld4q_f32(f);
	}
	const float32x4_t c = {b.center[0], b.center[1], b.center[2], 1}, h = {b.half[0], b.half[1], b.half[2], 0};
	const auto least = [&](float32x4_t plane, bool most) {
		const float32x4_t at = vmulq_f32(plane, c), around = vmulq_f32(vabsq_f32(plane), h), all = most ? vaddq_f32(at, around) : vsubq_f32(at, around);
		const float32x2_t two = vpadd_f32(vget_low_f32(all), vget_high_f32(all));
		return vget_lane_f32(vpadd_f32(two, two), 0);
	};
	BUILDING_VIEW view = {};
	const float32x4_t w = rows.val[3];
	view.near = !(least(w, false) > std::max(0.5f, Floats(memory, HIDDEN)[2] + 0.01f));
	for(int a = 0; a < 2 && !view.near; a++)
	{
		const float32x4_t side = vmulq_n_f32(rows.val[a], 4), wide = vmulq_n_f32(w, 8); // the screen goes to a quarter of w
		view.away |= least(vaddq_f32(w, side), true) < 0 || least(vsubq_f32(w, side), true) < 0;
		if(!view.away) view.near = !(least(vaddq_f32(wide, rows.val[a]), false) > 0 && least(vsubq_f32(wide, rows.val[a]), false) > 0);
	}
	if(view.near && !view.away) return view;
	view.near = false;

	const float *X = Floats(memory, VIEW), *Y = Floats(memory, VIEW + 1), *Z = Floats(memory, VIEW + 2), *T = Floats(memory, VIEW + 3);
	const float eye[3] = {-(X[0] * T[0] + X[1] * T[1] + X[2] * T[2]), -(Y[0] * T[0] + Y[1] * T[1] + Y[2] * T[2]), -(Z[0] * T[0] + Z[1] * T[1] + Z[2] * T[2])};
	const float *middle = Floats(memory, MIDDLE), *A = Floats(memory, AXES), *B = Floats(memory, AXES + 1);
	float a1 = 0, b1 = 0, a3 = 0, b3 = 0;
	for(int k = 0; k < 3; k++)
	{
		const float a = A[k] * A[3], b2 = B[k] * B[3], one = eye[k] - ((middle[k] + a) - b2), three = eye[k] - ((middle[k] - a) + b2);
		a1 += a * one, b1 += b2 * one, a3 += a * three, b3 += b2 * three;
	}
	view.hidden = !(b1 < 0) | !(0 - a1 < 0) << 1 | !(0 - b3 < 0) << 2 | !(a3 < 0) << 3;
	return view;
}

static inline void Matrix(const uint32* memory, float32x4_t* k)
{
	const float32x4_t scale = Quad(memory, SCALE), middle = Quad(memory, SCALE + 1);
	for(int i = 0; i < 4; i++)
	{
		const float32x4_t row = Quad(memory, CLIP + i);
		k[i] = vmlaq_f32(vmulq_lane_f32(middle, vget_high_f32(row), 1), scale, row);
	}
}

void BuildingConstants(const uint32* memory, float32x4_t* k)
{
	Matrix(memory, k);
	const float32x4_t low = Quad(memory, SHADE), next = Quad(memory, SHADE + 1), last = Quad(memory, SHADE + 2), shape = Quad(memory, SHADE + 3);
	const float opacity = Floats(memory, OPACITY)[3];
	k[4] = vsetq_lane_f32(vgetq_lane_f32(shape, 0), vmulq_n_f32(low, 128), 3);
	k[5] = vsetq_lane_f32(vgetq_lane_f32(shape, 1), vmulq_n_f32(vmulq_lane_f32(vsubq_f32(next, low), vget_high_f32(shape), 0), 128), 3);
	k[6] = vsetq_lane_f32(0, vmulq_n_f32(vmulq_lane_f32(vsubq_f32(last, next), vget_high_f32(shape), 1), 128), 3);
	const float *A = Floats(memory, AXES), *B = Floats(memory, AXES + 1);
	const float32x4_t limit = vdupq_n_f32(255), zero = vdupq_n_f32(0);
	for(int i = 0; i < BUILDING_FACES; i++)
	{
		const float* n = (i & 1) ? A : B;
		const float way = (i == 0 || i == 3) ? -1.0f : 1.0f;
		const float32x4_t L = vmaxq_f32(vmlaq_n_f32(vmulq_n_f32(Quad(memory, LIGHT), way * n[0]), Quad(memory, LIGHT + 2), way * n[2]), zero);
		float32x4_t color = vmulq_lane_f32(Quad(memory, LIGHT + 4), vget_low_f32(L), 0);
		color = vmlaq_lane_f32(color, Quad(memory, LIGHT + 5), vget_low_f32(L), 1);
		color = vmlaq_lane_f32(color, Quad(memory, LIGHT + 6), vget_high_f32(L), 0);
		color = vmlaq_lane_f32(color, Quad(memory, LIGHT + 7), vget_high_f32(L), 1);
		color = vminq_f32(vmulq_n_f32(vaddq_f32(color, Quad(memory, LIGHT + 3)), 128), limit);
		k[7 + i] = vsetq_lane_f32(std::min(opacity * 128, 255.0f), color, 3);
	}
	const float32x4_t color = Quad(memory, COLOR);
	k[11] = vmulq_n_f32(vsetq_lane_f32(vgetq_lane_f32(color, 3) * opacity * opacity * opacity, color, 3), 128);
	k[11] = vcvtq_f32_s32(vcvtq_s32_f32(k[11]));
}

void MirrorConstants(const uint32* memory, float32x4_t* k)
{
	Matrix(memory, k);
	for(int i = 0; i < 4; i++) k[4 + i] = vsetq_lane_f32(0, Quad(memory, VIEW + i), 3);
	k[4] = vsetq_lane_f32(vu_f(0x3F7CED91) * 16, k[4], 3);
	const float *A = Floats(memory, AXES), *B = Floats(memory, AXES + 1);
	for(int i = 0; i < BUILDING_FACES; i++)
	{
		const float* n = (i & 1) ? A : B;
		const float way = (i == 0 || i == 3) ? -1.0f : 1.0f;
		k[8 + i] = vsetq_lane_f32(0, vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(k[4], way * n[0]), k[5], way * n[1]), k[6], way * n[2]), 3);
	}
	const float opacity = Floats(memory, OPACITY)[3], square = opacity * opacity;
	k[12] = vcvtq_f32_s32(vcvtq_s32_f32(vmulq_n_f32(vsetq_lane_f32(square * square, Quad(memory, COLOR), 3), 128)));
}

static inline void Tag(const uint32* memory, uint32 count, uint32* packet)
{
	packet[0] = 0x8000 | count;
	memcpy(packet + 1, Words(memory, TAG) + 1, 12);
}
static inline void Register(uint32* at, uint32 low, uint32 high, uint32 reg) { at[0] = low, at[1] = high, at[2] = reg, at[3] = 0; }

uint32 BuildingFirstPacket(const uint32* memory, uint32* packet)
{
	Register(packet + 4, 0x58, 0, 0x1B); // PRMODE: Gouraud, textured, blended
	Register(packet + 8, 0x44, 0, 0x42); // ALPHA
	Register(packet + 12, 0x50000, 0, 0x47); // TEST
	Register(packet + 16, 0, 0, 0x08); // CLAMP
	uint32 count = 4;
	if(!(Floats(memory, OPACITY)[3] - 1 < 0))
	{
		const uint32* frame = Words(memory, FRAME);
		Register(packet + 20, frame[0], 0, frame[2]);
		count++;
	}
	Tag(memory, count, packet);
	return 1 + count;
}

void BuildingTexturePacket(const uint32* memory, uint32 texture, uint32* packet)
{
	const uint32 *a = Words(memory, texture), *b = Words(memory, texture + 1);
	Tag(memory, 4, packet);
	Register(packet + 4, a[0], a[1], 0x06), Register(packet + 8, a[2], a[3], 0x14); // TEX0, TEX1
	Register(packet + 12, b[0], b[1], 0x34), Register(packet + 16, b[2], b[3], 0x36); // MIPTBP1, MIPTBP2
}

void BuildingLastPacket(const uint32* memory, uint32* packet)
{
	Tag(memory, 1, packet);
	memcpy(packet + 4, Words(memory, FRAME), 16);
}
