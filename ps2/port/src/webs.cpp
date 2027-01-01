// The webs of the game: each one is a rope of 6 points, that stays a while after the hero has let it go. At each step the game
// looks for the walls around each of them: here, what it costs and how large they are (the search itself: eerecomp/ee_webs.h)
#include "settings.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <psp2/kernel/processmgr.h>

void HostLog(const char*, ...);

namespace
{
	struct
	{
		uint32_t webs, far;          // far: with a sphere of more than 30 m
		uint64_t time;
		uint32_t mostTime;
		float radius, mostRadius;
	} g_now = {};
	uint64_t g_from = 0;
	float g_radius = 0;
}

// 1: the search starts, with the radius of the sphere. 0: the points have been tried.
extern "C" void ee_rope(int on, float radius)
{
	if(on)
	{
		g_radius = radius, g_from = sceKernelGetProcessTimeWide();
		return;
	}
	if(!g_from) return;
	const uint32_t time = static_cast<uint32_t>(sceKernelGetProcessTimeWide() - g_from);
	g_from = 0;
	g_now.webs++, g_now.time += time, g_now.radius += g_radius, g_now.far += g_radius > 30;
	g_now.mostTime = std::max(g_now.mostTime, time), g_now.mostRadius = std::max(g_now.mostRadius, g_radius);
}

void WebsLog()
{
	const auto s = g_now;
	g_now = {};
	uint32_t c[6];
	memcpy(c, ee_webs_count, sizeof(c)), memset(ee_webs_count, 0, sizeof(ee_webs_count));
	if(ee_webs_where[0]) HostLog("[WEBS] left in %u at %08X, %d instructions left, %d before", ee_webs_where[0], ee_webs_where[1], (int)ee_webs_where[2], (int)ee_webs_where[3]), ee_webs_where[0] = 0;
	if(s.webs)
		HostLog("[WEBS] %u webs tried against the walls, %.1f ms in all, %.2f ms each, %.2f ms at most | sphere of %.1f m, %.1f m at most, %u over 30 m | point by point: %u, %u touch, %u differences, %u left, %u with low reserves, %u in a list at most", s.webs, s.time / 1000.0,
		        s.time / 1000.0 / s.webs, s.mostTime / 1000.0, s.radius / s.webs, s.mostRadius, s.far, c[0], c[1], c[2], c[3], c[4], c[5]);
}
