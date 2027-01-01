/* The vertex shader bodies (vs_light.inc, vs_copy.inc) as C++ functions, for
 * the Mac checks (refcheck.cpp, rastcheck.cpp). */
#pragma once
#include <cmath>
#include "pack.h"

/* the few Cg types and functions the shader bodies use */
struct float2
{
	float x, y;
	float2(float a = 0, float b = 0) : x(a), y(b) {}
};
struct float3
{
	float x, y, z;
	float3(float a = 0, float b = 0, float c = 0) : x(a), y(b), z(c) {}
};
struct float4
{
	float x, y, z, w;
	float4(float a = 0, float b = 0, float c = 0, float d = 0) : x(a), y(b), z(c), w(d) {}
};
static float3 operator*(float3 a, float s) { return float3(a.x * s, a.y * s, a.z * s); }
static float3 operator*(float3 a, float3 b) { return float3(a.x * b.x, a.y * b.y, a.z * b.z); }
static float3 operator-(float3 a, float s) { return float3(a.x - s, a.y - s, a.z - s); }
static float4 operator*(float4 a, float s) { return float4(a.x * s, a.y * s, a.z * s, a.w * s); }
static float4 operator/(float4 a, float s) { return float4(a.x / s, a.y / s, a.z / s, a.w / s); }
static float4 operator+(float4 a, float4 b) { return float4(a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w); }
static float min(float a, float b) { return a < b ? a : b; }
static float max(float a, float b) { return a > b ? a : b; }
static float3 min(float3 a, float3 b) { return float3(min(a.x, b.x), min(a.y, b.y), min(a.z, b.z)); }
static float3 max(float3 a, float3 b) { return float3(max(a.x, b.x), max(a.y, b.y), max(a.z, b.z)); }
static float4 max(float4 a, float4 b) { return float4(max(a.x, b.x), max(a.y, b.y), max(a.z, b.z), max(a.w, b.w)); }
/* for vs_box.inc */
static float3 operator+(float3 a, float3 b) { return float3(a.x + b.x, a.y + b.y, a.z + b.z); }
static float3 operator-(float3 a, float3 b) { return float3(a.x - b.x, a.y - b.y, a.z - b.z); }
static float4 operator-(float4 a, float4 b) { return float4(a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w); }
static float4 operator-(float4 a) { return float4(-a.x, -a.y, -a.z, -a.w); }
static float4 operator*(float4 a, float4 b) { return float4(a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w); }
static float4 min(float4 a, float4 b) { return float4(min(a.x, b.x), min(a.y, b.y), min(a.z, b.z), min(a.w, b.w)); }

static void vs_light(float3 aPos, float2 aST, float3 aNrm, float3 aCol, const float4* K, float4& oPos, float4& oCol, float3& oSTQ)
{
#include "vs_light.inc"
}
static void vs_copy(float3 aXYZ, float3 aSTQ, float4 aCol, const float4* K, float4& oPos, float4& oCol, float3& oSTQ)
{
#include "vs_copy.inc"
}
