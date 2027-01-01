// GS pixel pipeline as Cg, compiled on the console (gxm_core.cpp). One vertex
// program; fragment programs are variants of one source, selected by defines.
//
// Colours follow the GS: 0..255 per channel, 128 = 1.0 for texture modulation
// and for alpha. Blending is done in the shader (the target's colour is read
// with FRAGCOLOR), so every (A - B) * C + D formula works, FIX included, and
// the alpha written stays the GS's own.
//
// Should the console's compiler refuse FRAGCOLOR, "fixed" programs leave the
// blending to GXM: they give Cs times its share, and C in the alpha when the
// target's share depends on it (the alpha written is then not the GS's).
#pragma once
#include <string>

// Two kinds of vertices: made by the CPU (VTX: uPlace = 1, 0, 0, 0, uFogs = 1, 0, 1, 0), or as the GS has them
// (GPU_VERTEX: 12.4 coordinates before the offset, y in the third place, the depth in two halves, one fog for all)
static const char GS_VS[] = R"(
void main(
	float3 aPos,
	float2 aDepth,
	float4 aCol,
	float3 aStq,
	float4 aFog,
	uniform float4 uScale,
	uniform float4 uDepth,
	uniform float4 uPlace,
	uniform float4 uFogs,
	float4 out oPos : POSITION,
	float4 out oCol : COLOR,
	float4 out oStq : TEXCOORD0)
{
	float2 at = float2(aPos.x, aPos.y * uFogs.z + aPos.z * uFogs.w) * uPlace.xx - uPlace.yz;
	oPos = float4(at.x * uScale.x + uScale.y, at.y * uScale.z + uScale.w, (aDepth.x + aDepth.y * uPlace.w) * uDepth.x, 1.0);
	oCol = aCol;
	oStq = float4(aStq.xy, aFog.x * uFogs.x + uFogs.y, aStq.z);
}
)";

// A program of VU1 done by the GPU: hand0338.c (../../vu), lit triangle strips, the buildings' for the most part. The
// vertices are what the program receives (MESH_VERTEX), uMesh is MESH_CONSTANTS as vu1_mesh.cpp fills it:
//   0      scale of the positions, of ST, of the normals, of the depth
//   1      bounds of the height gradient, offset of the height, greatest colour
//   2..5   projection to the screen of the GS     6..8   normals to the space of the lights
//   9..11  four lights' directions, by component  12..14 height gradient
//   15..18 the lights' colours                    19     ambient light, alpha
// The rest (scale, offset, depth, fog) as in GS_VS. The GS gets S * q, T * q and q, and coordinates in 12.4: w = 1 and
// those roundings, or the edges, the depths and the textures are not the same (measured on the console: ../../gpu).
static const char GS_MESH_VS[] = R"(
void main(
	float3 aPos,
	float2 aNormal,
	float2 aSt,
	float4 aCol,
	uniform float4 uScale,
	uniform float4 uDepth,
	uniform float4 uPlace,
	uniform float4 uFogs,
	uniform float4 uMesh[22],
	float4 out oPos : POSITION,
	float4 out oCol : COLOR,
	float4 out oStq : TEXCOORD0)
{
	float3 p = aPos * uMesh[0].x;
	float y = p.y + uMesh[1].z;
	float t0 = min(y, uMesh[1].x);
	float t1 = min(max(y, uMesh[1].x), uMesh[1].y) - uMesh[1].x;
	float4 cl = uMesh[2] * p.x + uMesh[3] * p.y + uMesh[4] * p.z + uMesh[5];
	float3 n = float3(aCol.w, aNormal.x, aNormal.y) * uMesh[0].z - 1.0;
	float4 N = uMesh[6] * n.x + uMesh[7] * n.y + uMesh[8] * n.z;
	float4 L = max(uMesh[9] * N.x + uMesh[10] * N.y + uMesh[11] * N.z, float4(0.0, 0.0, 0.0, 0.0));
	float4 c = uMesh[12] + uMesh[13] * t0 + uMesh[14] * t1 + uMesh[15] * L.x + uMesh[16] * L.y + uMesh[17] * L.z + uMesh[18] * L.w + uMesh[19];
	float3 rgb = min(max(c.xyz * aCol.xyz, float3(0.0, 0.0, 0.0)), uMesh[1].www);
	float2 away = float2(p.x - uMesh[20].x, p.z - uMesh[20].y);
	float fade = min(max((sqrt(away.x * away.x + away.y * away.y) - uMesh[20].z) * uMesh[20].w, 0.0), uMesh[21].x);
	oCol = float4(floor(rgb), uMesh[19].w + floor(fade)) / 255.0;
	float q = 1.0 / cl.w;
	oStq = float4(aSt.x * uMesh[0].y * q, aSt.y * uMesh[0].y * q, uFogs.y, q);
	float2 at = floor(cl.xy * q * 16.0) * uPlace.x - uPlace.yz;
	oPos = float4(at.x * uScale.x + uScale.y, at.y * uScale.z + uScale.w, floor(cl.z * q * uMesh[0].w) * uDepth.x, 1.0);
}
)";

// The same for the fixed scenery (vu1_scene.cpp), whose programs do less: a colour times a constant, plus another one. uMesh:
// 0: scale of the positions, of ST, of the normals, of Z; 1: added to ST, weight of what is around, most of a colour; 2 to 5:
// matrix to the screen; 6 to 8: ST from the place; 9 to 12: matrix for what is around (12 is never zero); 13, 14: the colours;
// 15: the middle of the model, in whole numbers; 16: colour of the light that comes back from above: 9 to 12 then give the place
// seen from the eye. The program of VU1 has the cosine between "up" and the half vector to the eighth power: ((1 - y) / 2) to the fourth.
// The two drawings of an object have the same places to the last bit: one program for both.
static const char GS_SCENE_VS[] = R"(
void main(
	float3 aPos,
	float2 aNormal,
	float2 aSt,
	float4 aCol,
	uniform float4 uScale,
	uniform float4 uDepth,
	uniform float4 uPlace,
	uniform float4 uFogs,
	uniform float4 uMesh[17],
	float4 out oPos : POSITION,
	float4 out oCol : COLOR,
	float4 out oStq : TEXCOORD0)
{
	float3 p = (aPos + uMesh[15].xyz) * uMesh[0].x;
	float4 cl = uMesh[2] * p.x + uMesh[3] * p.y + uMesh[4] * p.z + uMesh[5];
	float q = 1.0 / cl.w;
	float3 v = uMesh[9].xyz * p.x + uMesh[10].xyz * p.y + uMesh[11].xyz * p.z + uMesh[12].xyz;
	v = v * (1.0 / sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
	float3 n = float3(aCol.w, aNormal.x, aNormal.y) * uMesh[0].z - 1.0;
	float3 N = uMesh[9].xyz * n.x + uMesh[10].xyz * n.y + uMesh[11].xyz * n.z;
	float2 around = v.xy - N.xy * ((v.x * N.x + v.y * N.y + v.z * N.z) * 2.0);
	float2 st = aSt * uMesh[0].y + uMesh[1].xy + uMesh[6].xy * p.x + uMesh[7].xy * p.y + uMesh[8].xy * p.z + around * uMesh[1].z;
	float up = 0.5 - v.y * 0.5;
	up = up * up;
	oCol = (floor(min(max(aCol * uMesh[13] + uMesh[16] * (up * up), float4(0.0, 0.0, 0.0, 0.0)), uMesh[1].wwww)) + uMesh[14]) / 255.0;
	oStq = float4(st.x * q, st.y * q, uFogs.y, q);
	float2 at = floor(cl.xy * q * 16.0) * uPlace.x - uPlace.yz;
	oPos = float4(at.x * uScale.x + uScale.y, at.y * uScale.z + uScale.w, floor(cl.z * q * uMesh[0].w) * uDepth.x, 1.0);
}
)";
enum { SCENE_USED = 17, BOX_USED = 18 }; // of the constants

// The upright boxes of the scenery (vu1_box.cpp): one drawing for many of them. aBase, aSize and aTex are of the box: x and z;
// y, height, sine and cosine; width, depth and where the texture starts on its two faces. The others are of the corner, see
// BOX_CORNER. uMesh: 0: scale of the sine, texture's top, its height, scale of Z; 1: scales of aTex; 2 to 5: matrix to the
// screen; 6, 7: the normal to the lights; 8, 9: colour at the bottom (w: height where it stops), what it gains with the
// height (w: alpha of the faces); 10 to 13: the lights; 14: the eye (w: weight of z); 15: fog: start, scale, most, added to
// the scale of Z for what is near; 16: its colour; 17: colour of the top.
static const char GS_BOX_VS[] = R"(
void main(
	float2 aBase,
	float4 aSize,
	float4 aTex,
	float4 aCorner,
	float4 aPick,
	float4 aNormal,
	float4 aSide,
	uniform float4 uScale,
	uniform float4 uDepth,
	uniform float4 uPlace,
	uniform float4 uFogs,
	uniform float4 uMesh[18],
	float4 out oPos : POSITION,
	float4 out oCol : COLOR,
	float4 out oStq : TEXCOORD0)
{
	float2 sc = aSize.zw * uMesh[0].x - 1.0;
	float2 to = aNormal.xy * aSide.xy;
	float2 way = (aCorner.xy + to) * aTex.xy * 0.5;
	float3 p = float3(aBase.x + way.x * sc.y - way.y * sc.x, aSize.x + aCorner.z * aSize.y, aBase.y + way.x * sc.x + way.y * sc.y);
	float4 cl = (uMesh[2] * p.x + uMesh[3] * p.y + uMesh[4] * p.z + uMesh[5]) * aSide.w + float4(0.0, 0.0, 0.0, 1.0 - aSide.w);
	float q = 1.0 / cl.w;
	float2 n = float2(to.x * sc.y - to.y * sc.x, to.x * sc.x + to.y * sc.y);
	float4 L = max(uMesh[6] * n.x + uMesh[7] * n.y, float4(0.0, 0.0, 0.0, 0.0));
	float3 c = uMesh[8].xyz + uMesh[9].xyz * min(p.y, uMesh[8].w) + uMesh[10].xyz * L.x + uMesh[11].xyz * L.y + uMesh[12].xyz * L.z + uMesh[13].xyz * L.w;
	float3 away = float3(uMesh[14].x - aBase.x, uMesh[14].y - aSize.x, uMesh[14].z - aBase.y);
	float far = sqrt(abs(away.x * away.x + away.y * away.y + uMesh[14].w * away.z * away.z));
	float fog = min(max((far - uMesh[15].x) * uMesh[15].y, 0.0), uMesh[15].z) * max(to.x, 0.0);
	c = c + (uMesh[16].xyz - c) * fog;
	float side = 1.0 - aCorner.w;
	oCol = (float4(floor(min(max(c, float3(0.0, 0.0, 0.0)), float3(255.0, 255.0, 255.0))), uMesh[9].w) * side + uMesh[17] * aCorner.w) / 255.0;
	float4 st = aPick * aTex * uMesh[1];
	oStq = float4((st.x + st.y + st.z + st.w) * q, (uMesh[0].y + aCorner.z * aSize.y * uMesh[0].z) * side * q, uFogs.y, q);
	float2 at = floor(cl.xy * q * 16.0) * uPlace.x - uPlace.yz;
	oPos = float4(at.x * uScale.x + uScale.y, at.y * uScale.z + uScale.w, floor(cl.z * q * (uMesh[0].w + aSide.z * uMesh[15].w)) * uDepth.x, 1.0);
}
)";

// The people in the streets (vu1_people.cpp), whose vertices each follow one bone. uBones: four quadwords for each bone, as the
// program of VU1 has them: where x, y and z go, and the place. aCol: the bone's first quadword, two not used, the normal's x.
// uMesh: 0: scale of the positions, of the normals, of ST, of Z; 1: added to ST, alpha; 2 to 5: matrix to the screen; 6 to 8:
// four lights' directions, by component; 9 to 12: their colours; 13: the ambient light.
static const char GS_PEOPLE_VS[] = R"(
void main(
	float3 aPos,
	float2 aNormal,
	float2 aSt,
	float4 aCol,
	uniform float4 uScale,
	uniform float4 uDepth,
	uniform float4 uPlace,
	uniform float4 uFogs,
	uniform float4 uMesh[14],
	uniform float4 uBones[88] : BUFFER[0],
	float4 out oPos : POSITION,
	float4 out oCol : COLOR,
	float4 out oStq : TEXCOORD0)
{
	int b = (int)aCol.x;
	float3 x = uBones[b].xyz;
	float3 y = uBones[b + 1].xyz;
	float3 z = uBones[b + 2].xyz;
	float3 p = aPos * uMesh[0].x;
	float3 n = float3(aCol.w, aNormal.x, aNormal.y) * uMesh[0].y - 1.0;
	float3 P = x * p.x + y * p.y + z * p.z + uBones[b + 3].xyz;
	float3 N = x * n.x + y * n.y + z * n.z;
	float4 cl = uMesh[2] * P.x + uMesh[3] * P.y + uMesh[4] * P.z + uMesh[5];
	float4 L = max(uMesh[6] * N.x + uMesh[7] * N.y + uMesh[8] * N.z, float4(0.0, 0.0, 0.0, 0.0));
	float3 rgb = uMesh[9].xyz * L.x + uMesh[10].xyz * L.y + uMesh[11].xyz * L.z + uMesh[12].xyz * L.w + uMesh[13].xyz;
	oCol = float4(floor(min(max(rgb, float3(0.0, 0.0, 0.0)), float3(255.0, 255.0, 255.0))), uMesh[1].w) / 255.0;
	float q = 1.0 / cl.w;
	oStq = float4((aSt.x * uMesh[0].z + uMesh[1].x) * q, (aSt.y * uMesh[0].z + uMesh[1].y) * q, uFogs.y, q);
	float2 at = floor(cl.xy * q * 16.0) * uPlace.x - uPlace.yz;
	oPos = float4(at.x * uScale.x + uScale.y, at.y * uScale.z + uScale.w, floor(cl.z * q * uMesh[0].w) * uDepth.x, 1.0);
}
)";
// The walls of a building (vu1_building.cpp). aCol: its face, its depth in two hundredths, 1 for the plain colour. uMesh: 0 to 3:
// matrix to the screen; 4 to 6: the shade by height, at the bottom, and by unit up to a height (4.w), then up to another (5.w);
// 7 to 10: the light on each face, and alpha; 11: the plain colour.
static const char GS_BUILDING_VS[] = R"(
void main(
	float3 aPos,
	float2 aSt,
	float4 aCol,
	uniform float4 uScale,
	uniform float4 uDepth,
	uniform float4 uPlace,
	uniform float4 uFogs,
	uniform float4 uMesh[12],
	float4 out oPos : POSITION,
	float4 out oCol : COLOR,
	float4 out oStq : TEXCOORD0)
{
	float4 cl = uMesh[0] * aPos.x + uMesh[1] * aPos.y + uMesh[2] * aPos.z + uMesh[3];
	float q = 1.0 / cl.w;
	int face = (int)aCol.x + 7;
	float4 side = uMesh[face];
	float low = min(aPos.y, uMesh[4].w);
	float high = min(max(aPos.y, uMesh[4].w), uMesh[5].w) - uMesh[4].w;
	float3 c = uMesh[4].xyz + uMesh[5].xyz * low + uMesh[6].xyz * high + side.xyz;
	float4 lit = float4(floor(min(max(c, float3(0.0, 0.0, 0.0)), float3(255.0, 255.0, 255.0))), side.w);
	oCol = (lit + (uMesh[11] - lit) * aCol.z) / 255.0;
	oStq = float4(aSt.x * q, aSt.y * q, uFogs.y, q);
	float2 at = floor(cl.xy * q * 16.0) * uPlace.x - uPlace.yz;
	oPos = float4(at.x * uScale.x + uScale.y, at.y * uScale.z + uScale.w, floor(cl.z * q * (aCol.y * 0.08)) * uDepth.x, 1.0);
}
)";

// The same, for the faces with the sky in them. uMesh: 0 to 3: matrix to the screen; 4 to 7: to the camera (4.w: scale of Z);
// 8 to 11: where each face looks, for the camera; 12: colour.
static const char GS_MIRROR_VS[] = R"(
void main(
	float3 aPos,
	float4 aCol,
	uniform float4 uScale,
	uniform float4 uDepth,
	uniform float4 uPlace,
	uniform float4 uFogs,
	uniform float4 uMesh[13],
	float4 out oPos : POSITION,
	float4 out oCol : COLOR,
	float4 out oStq : TEXCOORD0)
{
	float4 cl = uMesh[0] * aPos.x + uMesh[1] * aPos.y + uMesh[2] * aPos.z + uMesh[3];
	float q = 1.0 / cl.w;
	float3 P = uMesh[4].xyz * aPos.x + uMesh[5].xyz * aPos.y + uMesh[6].xyz * aPos.z + uMesh[7].xyz;
	P = P * (1.0 / sqrt(P.x * P.x + P.y * P.y + P.z * P.z));
	int face = (int)aCol.x + 8;
	float3 N = uMesh[face].xyz;
	float twice = (P.x * N.x + P.y * N.y + P.z * N.z) * 2.0;
	float2 st = (P.xy - N.xy * twice) * 0.5 + 0.5;
	oCol = uMesh[12] / 255.0;
	oStq = float4(st.x * q, st.y * q, uFogs.y, q);
	float2 at = floor(cl.xy * q * 16.0) * uPlace.x - uPlace.yz;
	oPos = float4(at.x * uScale.x + uScale.y, at.y * uScale.z + uScale.w, floor(cl.z * q * uMesh[4].w) * uDepth.x, 1.0);
}
)";
enum { BUILDING_USED = 12, MIRROR_USED = 13 }; // of the constants
enum { PEOPLE_USED = 14, PEOPLE_BONES = 88 }; // of the constants; quadwords of the bones

// fullscreen copy of a target to the screen
static const char PRESENT_VS[] = R"(
void main(float3 aPos, float4 aCol, float3 aStq, float4 out oPos : POSITION, float2 out oUv : TEXCOORD0)
{
	oPos = float4(aPos.xy, 0.5, 1.0);
	oUv = aStq.xy;
}
)";
static const char PRESENT_FS[] = R"(
float4 main(float2 vUv : TEXCOORD0, uniform sampler2D tex : TEXUNIT0) : COLOR
{
	return float4(tex2D(tex, vUv).rgb, 1.0);
}
)";

// The shadows of the buildings (CGSH_Gxm::ShadowPass), in a picture of 256x256. SHADOW_DEPTH_FS: the depths of the image, one
// pixel out of two each way, turned over as the game does (0xFFFFFF - z), then divided by 2^32: the volumes' depths go further
// than 24 bits, and GXM would cut a triangle where its depth is past 1. Nothing in the picture yet.
static const char SHADOW_DEPTH_FS[] = R"(
void main(float2 vUv : TEXCOORD0, uniform sampler2D tex : TEXUNIT0, float4 out oCol : COLOR, float out oDepth : DEPTH)
{
	float z = tex2D(tex, vUv).x;
	oCol = float4(0.0, 0.0, 0.0, 0.0);
	oDepth = max((0.999999940395355224609375 - z) * 0.00390625, 0.0);
}
)";
// The faces of the volumes that count one more (their colour is 1), or one less (255): the others go to one place out of sight.
// Only for the stencil: no colour. A quarter of a pixel further: the image's pixel 2x was drawn at 2x + 0.5, which is x + 0.25 here,
// and GXM takes the middle, x + 0.5.
#define SHADOW_VS(TEST) "\n\
void main(float3 aPos, float2 aDepth, float4 aCol, float4 out oPos : POSITION)\n\
{\n\
	float4 at = float4(aPos.x * 0.0078125 - 0.998046875, 0.998046875 - aPos.y * 0.0078125, aDepth.x * 0.00000000023283064365386962890625, 1.0);\n\
	oPos = aCol.x " TEST " 0.5 ? at : float4(-3.0, -3.0, 0.5, 1.0);\n\
}\n"
static const char SHADOW_MORE_VS[] = SHADOW_VS("<");
static const char SHADOW_LESS_VS[] = SHADOW_VS(">=");
// The same places from VOLUME_VERTEX, whose triangles turn one way or the other. uPlace: XYOFFSET, with the quarter of a pixel
static const char SHADOW_VOLUME_VS[] = R"(
void main(float2 aPos, float aDepth, uniform float4 uPlace, float4 out oPos : POSITION)
{
	oPos = float4(aPos.x * 0.00048828125 - uPlace.x, uPlace.y - aPos.y * 0.00048828125, aDepth * 0.00000000023283064365386962890625, 1.0);
}
)";
// where the count is not zero: the game's 0x80
static const char SHADOW_MASK_FS[] = R"(
float4 main() : COLOR
{
	return float4(0.501960784, 0.501960784, 0.501960784, 0.501960784);
}
)";
// The game draws the picture on itself four times, one pixel to the left, up, left, up, three quarters of the new for one of the
// old: about 1/16, 6/16 and 9/16 of three pixels in a row, each way. Two reads each way are enough, between two pixels. Their
// places and weights are those that come closest to the GS, whose filter has fractions of 4 bits: 1 % of the pixels by more than 4
// levels out of 128, 18 at most.
static const char SHADOW_SOFT_FS[] = R"(
float4 main(float2 vUv : TEXCOORD0, uniform sampler2D tex : TEXUNIT0) : COLOR
{
	float2 one = vUv + 0.000625;
	float2 two = vUv + 0.00607421875;
	float a = tex2D(tex, one).a * 0.018225 + (tex2D(tex, float2(two.x, one.y)).a + tex2D(tex, float2(one.x, two.y)).a) * 0.116775 + tex2D(tex, two).a * 0.748225;
	return float4(a, a, a, a);
}
)";

// the settings page (menu.cpp), over the image
static const char MENU_FS[] = R"(
float4 main(float2 vUv : TEXCOORD0, uniform sampler2D tex : TEXUNIT0) : COLOR
{
	return tex2D(tex, vUv);
}
)";

struct GS_FS_KEY
{
	enum
	{
		CLAMP_NATIVE = 0, // repeat / clamp by the texture unit
		CLAMP_SHADER = 1, // region clamp, region repeat
	};
	unsigned tex : 1;
	unsigned function : 2; // modulate, decal, highlight, highlight2
	unsigned texAlpha : 1; // TCC: alpha comes from the texture
	unsigned rgb24 : 1;    // texture without alpha: TEXA.TA0
	unsigned clampS : 2;   // 0 native, 1 region clamp, 2 region repeat
	unsigned clampT : 2;
	unsigned fog : 1;
	unsigned blend : 1;
	unsigned atst : 3; // ALPHA_TEST_METHOD, 1 (always) = no test
	unsigned atstInverse : 1;
	unsigned scissor : 1; // pixel-exact scissor (region clip works by 32x32 tiles)
	unsigned fixed : 1;   // with blend: GXM's blending instead of FRAGCOLOR

	unsigned Value() const
	{
		return tex | function << 1 | texAlpha << 3 | rgb24 << 4 | clampS << 5 | clampT << 7 | fog << 9 | blend << 10 |
		       atst << 11 | atstInverse << 14 | scissor << 15 | fixed << 16;
	}
};

// A pixel costs what the program has of instructions, and nothing else does (gpu_bench.inl: a square of 512x448 takes 2.05 ms with 30,
// 0.65 with 7, 0.38 with 3, whatever the texture's format, its size or the number of samples). Hence half precision, and no saturate()
// before the end: the colour is limited to 0..1 when it becomes 8 bits.

// Smoke, fire, halos: tens of layers of them, each as large as the picture sometimes. The same as GsFragmentSource for a texture that
// multiplies the colour, blended by its alpha: (Cs - Cd or 0) * As + Cd, written for that case alone, with half precision, and with
// the blending left to GXM: 3 instructions for a pixel instead of 21, or 30 with the alpha test. (0x80 is 1 for the GS's alpha: hence twice the constant.)
static const char* const GS_SMOKE_FS = R"(half4 main(half4 vCol : COLOR_CENTROID, float4 vStq : TEXCOORD0_CENTROID, uniform sampler2D tex : TEXUNIT0) : COLOR
{
	return tex2Dproj(tex, vStq.xyw) * vCol * half4(1.9921875, 1.9921875, 1.9921875, 3.96875);
}
)";

// The same without the pixels that have no alpha, for the draws that write the depth or the alpha too (test: alpha > 0): 7 instructions
static const char* const GS_SMOKE_TEST_FS = R"(half4 main(half4 vCol : COLOR_CENTROID, float4 vStq : TEXCOORD0_CENTROID, uniform sampler2D tex : TEXUNIT0) : COLOR
{
	half4 c = tex2Dproj(tex, vStq.xyw) * vCol * half4(1.9921875, 1.9921875, 1.9921875, 3.96875);
	if(c.a < 0.00392) discard;
	return c;
}
)";

// uMisc.y for the alpha test: the program compares c.a itself, not the GS's integer (floor(c.a * 255 + 0.5)), and it may be over 1
static inline float GsAlphaLimit(unsigned method, unsigned ref)
{
	switch(method)
	{
	case 2: case 5: return (ref - 0.5f) / 255; // <, >=
	case 3: case 6: return ref >= 255 ? 1000 : (ref + 0.5f) / 255; // <=, >
	}
	return ref;
}

static inline std::string GsFragmentSource(const GS_FS_KEY& k)
{
	std::string s;
	// What is not blended with GXM's help needs half precision only for its colours, and is shorter with it (00801: 5 instructions instead
	// of 8, 00809: 6 instead of 12); the others are not, their constants keep them long.
	const std::string half = k.blend ? "float" : "half";
	const bool limit = k.blend || k.fog || k.atst == 4 || k.atst == 7; // something comes after that needs 0..1
	const std::string in = limit ? "saturate(" : "(";
	// (centroid: with several samples for a pixel (option lissage), one on an edge has its colour and its texture taken inside of the
	// triangle; at its middle, that may be outside, the texture gave dots of what is next to the piece that the triangle uses)
	s += half + "4 main(" + half + "4 vCol : COLOR_CENTROID, float4 vStq : TEXCOORD0_CENTROID";
	if(k.blend && !k.fixed) s += ", float4 dst : FRAGCOLOR";
	if(k.scissor) s += ", float4 wpos : WPOS";
	if(k.tex) s += ", uniform sampler2D tex : TEXUNIT0";
	s += ",\n\tuniform float4 uTexSize, uniform float4 uClamp, uniform float4 uMisc, uniform float4 uFog,\n"
	     "\tuniform float4 uBlendAB, uniform float4 uBlendCD, uniform float4 uScissor, uniform float4 uMask) : COLOR\n{\n";
	if(k.scissor) s += "\tif(wpos.x < uScissor.x || wpos.y < uScissor.y || wpos.x >= uScissor.z || wpos.y >= uScissor.w) discard;\n";
	s += "\t" + half + "4 c = vCol;\n";
	if(k.tex)
	{
		// S, T, Q are interpolated without the GPU's perspective correction
		// (w = 1) and divided for each pixel, as the GS does. Q is the fourth: that is where the GPU can divide by it
		// and read the texture before the program starts, much faster than a read at a place the program computes
		const bool ahead = !k.clampS && !k.clampT; // then uMisc.zw = 1 (see Flush)
		if(!ahead) s += "\tfloat2 uv = vStq.xy / vStq.w;\n";
		static const char* axis[2] = {"x", "y"};
		static const char* hi[2] = {"z", "w"};
		for(int i = 0; i < 2; i++)
		{
			unsigned mode = i ? k.clampT : k.clampS;
			std::string a = axis[i], h = hi[i];
			if(mode == 1)
				s += "\tuv." + a + " = clamp(uv." + a + " * uTexSize." + a + ", uClamp." + a + " + 0.5, uClamp." + h + " + 0.5) * uTexSize." + h + ";\n";
			else if(mode == 2) // (u & mask) | fix, mask + 1 a power of two: uClamp = (mask + 1, fix)
				s += "\tuv." + a + " = (fmod(fmod(floor(uv." + a + " * uTexSize." + a + "), uClamp." + a + ") + uClamp." + a + ", uClamp." + a + ") + uClamp." + h + " + 0.5) * uTexSize." + h + ";\n";
		}
		s += "\t" + half + (ahead ? "4 t = tex2Dproj(tex, vStq.xyw);\n" : "4 t = tex2D(tex, uv * uMisc.zw);\n");
		if(k.rgb24) s += "\tt.a = uMisc.x;\n";
		switch(k.function)
		{
		case 0: // MODULATE
			s += k.texAlpha ? "\tc = " + in + "t * vCol * 1.9921875);\n" : "\tc.rgb = " + in + "t.rgb * vCol.rgb * 1.9921875);\n";
			break;
		case 1: // DECAL
			s += "\tc.rgb = t.rgb;\n";
			s += k.texAlpha ? "\tc.a = t.a;\n" : "";
			break;
		case 2: // HIGHLIGHT
			s += "\tc.rgb = " + in + "t.rgb * vCol.rgb * 1.9921875 + vCol.a);\n";
			s += k.texAlpha ? "\tc.a = " + in + "t.a + vCol.a);\n" : "";
			break;
		case 3: // HIGHLIGHT2
			s += "\tc.rgb = " + in + "t.rgb * vCol.rgb * 1.9921875 + vCol.a);\n";
			s += k.texAlpha ? "\tc.a = t.a;\n" : "";
			break;
		}
	}
	if(k.atst != 1)
	{
		// uMisc.y = GsAlphaLimit(k.atst, AREF)
		static const char* keep[8] = {"false", "true", "c.a < uMisc.y", "c.a < uMisc.y", "floor(c.a * 255.0 + 0.5) == uMisc.y", "c.a >= uMisc.y", "c.a >= uMisc.y", "floor(c.a * 255.0 + 0.5) != uMisc.y"};
		s += std::string("\tif(") + (k.atstInverse ? "" : "!") + "(" + keep[k.atst] + ")) discard;\n";
	}
	if(k.fog) s += "\tc.rgb = lerp(c.rgb, " + half + "3(uFog.rgb), " + half + "(vStq.z));\n";
	if(k.blend && k.fixed)
	{
		// uBlendCD = (C: As, -, FIX; -), uBlendAB = Cs * (x + y * C), z: C goes to the alpha
		s += "\tfloat f = c.a * uBlendCD.x * 1.9921875 + uBlendCD.z;\n"
		     "\tc.rgb = saturate(c.rgb * saturate(uBlendAB.x + uBlendAB.y * f));\n"
		     "\tc.a = lerp(c.a, saturate(f), uBlendAB.z);\n";
	}
	else if(k.blend)
	{
		// uBlendAB = (A: Cs, Cd; B: Cs, Cd), uBlendCD = (C: As, Ad, FIX; D: Cs), uFog.w = D: Cd
		s += "\tfloat f = (c.a * uBlendCD.x + dst.a * uBlendCD.y) * 1.9921875 + uBlendCD.z;\n"
		     "\tfloat3 ab = c.rgb * (uBlendAB.x - uBlendAB.z) + dst.rgb * (uBlendAB.y - uBlendAB.w);\n"
		     "\tc.rgb = saturate(ab * f + c.rgb * uBlendCD.w + dst.rgb * uFog.w);\n"
		     "\tc = lerp(dst, c, uMask);\n"; // a program that reads the target masks its own channels
	}
	s += "\treturn c;\n}\n";
	return s;
}
