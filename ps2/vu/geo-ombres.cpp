// The volumes of the microprogram against plain geometry: random points of the world; in the shadow if the way to the sun meets a
// box; and the count of the faces that are behind the point, as the GS does it. geo <caps> [picture's half width in pixels]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <random>
extern "C" {
#include "vu_rt.h"
void vu_prog(vu_state*, uint32_t*, uint32_t);
uint32_t vu_slow2941(vu_state*, uint32_t*, uint32_t);
void kicked(vu_state*, uint32_t*, uint32_t);
}
typedef struct { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; } cap_regs;
typedef struct { uint32_t addr, nkick, cycles, pad; uint32_t kicks[60]; cap_regs in, out; uint8_t micro[16384], memIn[16384], memOut[16384]; } cap_t;
struct V { double x, y, z; int add; };
struct T { V v[3]; };
static std::vector<T> tris;
static int packets, others;
int g_tell = 0;
void kicked(vu_state*, uint32_t* mem, uint32_t addr)
{
	for(uint32_t at = addr, guard = 0; guard < 64; guard++)
	{
		const uint32_t* t = mem + (at & 1023) * 4;
		uint32_t loops = t[0] & 0x7FFF, eop = t[0] >> 15 & 1, prim = t[1] >> 15 & 0x7FF, nreg = t[1] >> 28, flg = t[1] >> 26 & 3;
		if(!nreg) nreg = 16;
		const uint64_t regs = t[2] | (uint64_t)t[3] << 32;
		if(g_tell) printf("kick %03X: loops %u eop %u prim %03X nreg %u flg %u regs %llX\n", at & 1023, loops, eop, prim, nreg, flg, (unsigned long long)regs);
		at++;
		if(flg) { others++; at += flg == 1 ? (loops * nreg + 1) / 2 : loops; if(eop) break; continue; }
		packets++;
		std::vector<V> v; int color = 0;
		for(uint32_t i = 0; i < loops * nreg; i++, at++)
		{
			const uint32_t* p = mem + (at & 1023) * 4;
			const int reg = regs >> (i % nreg * 4) & 15;
			if(reg == 1) color = p[0] & 255;
			if(reg != 5) { if(reg != 1) others++; continue; }
			const int m = v.size(); const bool adc = p[3] >> 15 & 1;
			v.push_back({(p[0] & 0xFFFF) / 16.0, (p[1] & 0xFFFF) / 16.0, (double)p[2], color});
			if(m < 2 || adc) continue;
			if((prim & 7) == 5) tris.push_back({v[0], v[m - 1], v[m]}); else if((prim & 7) == 4) tris.push_back({v[m - 2], v[m - 1], v[m]}); else others++;
		}
		if(eop) break;
	}
}
int main(int n, char** a)
{
	uint64_t fpcr; __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr)); fpcr |= 1u << 24; __asm__ volatile("msr fpcr, %0" ::"r"(fpcr));
	FILE* f = fopen(a[1], "rb");
	static cap_t c; static uint32_t mem[4096];
	long k[2][2][2] = {}; int kinds[2] = {}, run = 0; // [a cap was left out][in the shadow][right]
	std::mt19937 r(7);
	auto u = [&](double lo, double hi) { return lo + (hi - lo) * (r() / 4294967296.0); };
	for(; fread(&c, sizeof(c), 1, f) == 1; run++)
	for(uint32_t which = 0; which < ((uint32_t*)c.memIn)[44 * 4]; which++) // each box on its own
	{
		vu_state s;
		auto set = [&]() { memset(&s, 0, sizeof(s)); memcpy(s.vf, c.in.vf, sizeof(c.in.vf)); memcpy(&s.acc, c.in.acc, 16); for(int k = 0; k < 16; k++) s.vi[k] = (int16_t)c.in.vi[k]; memcpy(&s.q, &c.in.q, 4); memcpy(&s.i, &c.in.i, 4); memcpy(&s.p, &c.in.p, 4); s.mac = c.in.mac; s.clip = c.in.clip; memcpy(mem, c.memIn, 16384); mem[44 * 4] = 1; memmove(mem + 45 * 4, mem + (45 + which * 4) * 4, 64); };
		set(); vu_slow2941(&s, mem, 0); // the setup: stops at the first box
		double M[4][4], S3[4], S4[4], L[3], b[12];
		for(int i = 0; i < 4; i++) { for(int k = 0; k < 4; k++) M[i][k] = ((float*)&s.vf[5 + i])[k]; S3[i] = ((float*)&s.vf[3])[i], S4[i] = ((float*)&s.vf[4])[i]; }
		for(int k = 0; k < 3; k++) L[k] = ((float*)&s.vf[11])[k];
		for(int q = 0; q < 4; q++) for(int k = 0; k < 3; k++) b[q * 3 + k] = ((float*)mem)[(45 + q) * 4 + k];
		set(); tris.clear(); vu_prog(&s, mem, 0);
		const uint32_t* flags = mem + 179 * 4;
		const int left = (flags[0] | flags[2]) & 1; kinds[left]++;
		const uint32_t fl[4] = {flags[0], flags[1], flags[2], flags[3]}; long good = 0, bad = 0, badY = 0; double exY = 0, exT = 0; int sums = 0; static int listed = 0;
		for(int t = 0; t < 20000; t++)
		{
			const double e = u(0.2, 1.6), p1 = u(-e, e), p2 = u(-e, e), p3 = u(-e, e), down = u(0, 1.2);
			double P[3]; for(int k = 0; k < 3; k++) P[k] = b[k] + b[3 + k] * p1 + b[6 + k] * p2 + b[9 + k] * p3;
			const double y = P[1] + (-1.95 - P[1]) * down; if(y < -1.95) continue;
			const double t0 = P[1] - y; for(int k = 0; k < 3; k++) P[k] -= L[k] * t0;
			double C[4], Q[4]; for(int k = 0; k < 4; k++) C[k] = M[0][k] * P[0] + M[1][k] * P[1] + M[2][k] * P[2] + M[3][k];
			if(C[3] < 0.5 || fabs(C[0]) * 4 > C[3] || fabs(C[1]) * 4 > C[3] || fabs(C[2]) > C[3]) continue;
			for(int k = 0; k < 4; k++) Q[k] = S4[k] * C[3] + S3[k] * C[k];
			const double x = Q[0] / Q[3], sy = Q[1] / Q[3], z = Q[2] / Q[3] * 16;
			double lo = 0, hi = 1e30; bool edge = false;
			const double* ax[3] = {b + 3, b + 6, b + 9};
			for(int i = 0; i < 3; i++)
			{
				const double *p = ax[(i + 1) % 3], *q = ax[(i + 2) % 3];
				const double nx = p[1] * q[2] - p[2] * q[1], ny = p[2] * q[0] - p[0] * q[2], nz = p[0] * q[1] - p[1] * q[0];
				const double w = nx * ax[i][0] + ny * ax[i][1] + nz * ax[i][2];
				const double d0 = (nx * (P[0] - b[0]) + ny * (P[1] - b[1]) + nz * (P[2] - b[2])) / w, d1 = (nx * L[0] + ny * L[1] + nz * L[2]) / w;
				if(fabs(d1) < 1e-12) { if(fabs(d0) > 1) hi = -1; if(fabs(fabs(d0) - 1) < 0.02) edge = true; continue; }
				double t1 = (-1 - d0) / d1, t2 = (1 - d0) / d1; if(t1 > t2) std::swap(t1, t2);
				lo = std::max(lo, t1), hi = std::min(hi, t2);
			}
			const bool inside = hi > lo;
			if(edge || fabs(hi - lo) < 0.15) continue;
			if(inside && lo == 0) continue; // in the building itself
			int sum = 0; bool near = false;
			for(auto& t : tris)
			{
				const V &p = t.v[0], &q = t.v[1], &w = t.v[2];
				const double area = (q.x - p.x) * (w.y - p.y) - (w.x - p.x) * (q.y - p.y); if(!area) continue;
				const double g = ((q.x - x) * (w.y - sy) - (w.x - x) * (q.y - sy)) / area, h = ((w.x - x) * (p.y - sy) - (p.x - x) * (w.y - sy)) / area, k = 1 - g - h;
				if(std::min({g, h, k}) * fabs(area) < 0 ) { const double len = std::max({hypot(q.x - p.x, q.y - p.y), hypot(w.x - q.x, w.y - q.y), hypot(p.x - w.x, p.y - w.y)}); if(std::min({g, h, k}) * fabs(area) > -0.25 * len) near = true; continue; } // a quarter of a pixel from a side
				const double zz = g * p.z + h * q.z + k * w.z, slope = (std::max({p.z, q.z, w.z}) - std::min({p.z, q.z, w.z})) * std::max({hypot(q.x - p.x, q.y - p.y), hypot(w.x - q.x, w.y - q.y), hypot(p.x - w.x, p.y - w.y)}) / fabs(area); // depth for a pixel
				if(fabs(zz - z) < 3 + slope * 0.25) near = true;
				if(zz >= z) sum += w.add;
			}
			if(near) continue;
			k[left][inside][((sum & 255) != 0) == inside]++;
			if(inside) { if(sum & 255) good++; else bad++, exT += lo; }
		}
		if(!left && good + bad > 100 && listed++ < 0) { static int hist[2][12]; hist[(fl[1] | fl[3]) & 1][(int)(bad * 10 / (good + bad))]++; static int l2 = 0; if(bad * 10 > good && l2++ < 16) printf("run %d box %d: flags %u %u %u %u, %zu triangles, %ld right %ld wrong, mean way to the box %.2f, axes %.2f %.2f %.2f y %.2f, w %.0f\n", run, which, fl[0], fl[1], fl[2], fl[3], tris.size(), good, bad, exT / std::max(1L, bad), hypot(b[3], b[5]), b[7], hypot(b[9], b[11]), b[1], M[0][3] * b[0] + M[1][3] * b[1] + M[2][3] * b[2] + M[3][3]);
			if(run == 39 || run == 38) { static int o = 0; if(!o++) for(int h = 0; h < 2; h++) { printf("%s, boxes by tenths of wrong points:", h ? "clipped" : "all in view"); for(int q = 0; q < 11; q++) printf(" %d", hist[h][q]); printf("\n"); } } }
	}
	for(int l = 0; l < 2; l++) printf("%s: %d boxes; in the shadow: %ld right, %ld wrong; in the light: %ld right, %ld wrong\n", l ? "a cap left out by the game" : "whole volumes", kinds[l], k[l][1][1], k[l][1][0], k[l][0][1], k[l][0][0]);
}
