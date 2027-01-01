// The upright boxes that the GPU draws from what is kept in its memory (vu1_box.cpp, GS_BOX_VS): facades and street furniture,
// program 0298 of VU1 (hand0298.c). Here: what the renderer needs to know of them.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

struct BOX_DATA // for each box, as the game has it
{
	float x, z;
	uint16_t y, height, sine, cosine;
	uint8_t width, depth, start[2]; // of the texture, on the faces of b and of a
};
static_assert(sizeof(BOX_DATA) == 20);

struct BOX_CORNER // the same ones for all the boxes: two faces, then the top, four corners each, as the program sends them
{
	int8_t corner[4]; // along a, along b (0 on the face that looks that way: BOX_SIDES says which of the two), 1: at the top, 1: of the top
	int8_t pick[4];   // which of the numbers for the texture make S
	int8_t normal[4]; // 1: on the face of a, 1: of b, 0, 0
};
struct BOX_SIDES // for each box too, but for each image: what it shows
{
	int8_t a, b; // 1 or -1: the side that the eye is on
	int8_t near; // 1: with the depth of what is near
	int8_t shown;
};
enum
{
	BOX_CORNERS = 12,
	BOX_INDICES = 18, // six triangles. The console reads the same ones again for each box
	BOX_CODES = 8,    // what a box can show, from 1 on (four bits each in the stream; 0: nothing)
	BOX_CONSTANTS = 18,
};

struct BOX_TABLES
{
	BOX_CORNER corners[BOX_CORNERS];
	uint16_t indices[BOX_INDICES];
	BOX_SIDES sides[16]; // by code
};
constexpr BOX_TABLES MakeBoxTables()
{
	BOX_TABLES t = {};
	for(int k = 0; k < 4; k++)
	{
		const int8_t first = k < 2 ? 1 : -1, second = k & 1 ? 1 : -1, top = k & 1, from = k < 2 ? 0 : 1;
		t.corners[k] = {{0, first, top, 0}, {0, from, 0, 1}, {1, 0, 0, 0}};
		t.corners[4 + k] = {{(int8_t)-first, 0, top, 0}, {from, 0, 1, 0}, {0, 1, 0, 0}};
		t.corners[8 + k] = {{second, first, 1, 1}, {0, 0, 0, 0}, {0, 0, 0, 0}};
	}
	for(int i = 0; i < BOX_INDICES; i++) t.indices[i] = (uint16_t)(i / 6 * 4 + i % 6 / 3 + i % 3);
	for(int code = 1; code <= BOX_CODES; code++) t.sides[code] = {(int8_t)((code - 1) & 1 ? -1 : 1), (int8_t)((code - 1) & 2 ? -1 : 1), (int8_t)((code - 1) >> 2), 1};
	return t;
}
inline constexpr BOX_TABLES g_boxTables = MakeBoxTables();

// The same as GS_BOX_VS, for whoever has to do it on the CPU. place: x, y (12.4) and z; color: 0 to 255; stq: before the division
struct BOX_POINT
{
	float place[3], color[4], stq[3], w;
};
static inline BOX_POINT BoxPoint(const BOX_DATA& box, const BOX_CORNER& v, const BOX_SIDES& sides, const float (*k)[4])
{
	BOX_POINT o;
	const float normal[2] = {(float)(v.normal[0] * sides.a), (float)(v.normal[1] * sides.b)};
	const float sine = box.sine * k[0][0] - 1, cosine = box.cosine * k[0][0] - 1, a = (v.corner[0] + normal[0]) * box.width * 0.5f, b = (v.corner[1] + normal[1]) * box.depth * 0.5f;
	const float p[3] = {box.x + a * cosine - b * sine, (float)box.y + v.corner[2] * (float)box.height, box.z + a * sine + b * cosine};
	float cl[4], L[4];
	for(int i = 0; i < 4; i++) cl[i] = k[2][i] * p[0] + k[3][i] * p[1] + k[4][i] * p[2] + k[5][i];
	const float n[2] = {normal[0] * cosine - normal[1] * sine, normal[0] * sine + normal[1] * cosine}, q = 1 / cl[3];
	for(int i = 0; i < 4; i++) L[i] = std::max(k[6][i] * n[0] + k[7][i] * n[1], 0.0f);
	const float away[3] = {k[14][0] - box.x, k[14][1] - box.y, k[14][2] - box.z};
	const float far = sqrtf(fabsf(away[0] * away[0] + away[1] * away[1] + k[14][3] * away[2] * away[2]));
	const float fog = std::min(std::max((far - k[15][0]) * k[15][1], 0.0f), k[15][2]) * std::max(normal[0], 0.0f);
	for(int i = 0; i < 3; i++)
	{
		float c = k[8][i] + k[9][i] * std::min(p[1], k[8][3]) + k[10][i] * L[0] + k[11][i] * L[1] + k[12][i] * L[2] + k[13][i] * L[3];
		c += (k[16][i] - c) * fog;
		o.color[i] = v.corner[3] ? k[17][i] : floorf(std::min(std::max(c, 0.0f), 255.0f));
	}
	o.color[3] = v.corner[3] ? k[17][3] : k[9][3];
	o.stq[0] = v.pick[0] * box.width * k[1][0] + v.pick[1] * box.depth * k[1][1] + v.pick[2] * box.start[0] * k[1][2] + v.pick[3] * box.start[1] * k[1][3];
	o.stq[1] = v.corner[3] ? 0 : k[0][1] + v.corner[2] * (float)box.height * k[0][2];
	o.stq[2] = q, o.w = cl[3];
	o.place[0] = floorf(cl[0] * q * 16), o.place[1] = floorf(cl[1] * q * 16), o.place[2] = floorf(cl[2] * q * (k[0][3] + sides.near * k[15][3]));
	return o;
}
