/* The bench's test texture: a 256x256 facade (bricks, windows), as an
 * 8-bit palette image and the same in 32 bits (A8B8G8R8, alpha 0x80 = 1.0
 * for the GS). Shared by gpubench.c and the Mac replay (rastcheck.cpp). */
#pragma once
#include <stdint.h>

static uint32_t hash32(uint32_t x)
{
	x ^= x >> 16, x *= 0x7feb352d, x ^= x >> 15, x *= 0x846ca68b, x ^= x >> 16;
	return x;
}
static void facade_fill(uint8_t* p8 /* 256x256 */, uint32_t* pal /* 256 */, uint32_t* rgba /* 256x256 */)
{
	for(int i = 0; i < 256; i++)
	{
		int r, g, b;
		if(i < 16) /* mortar */
			r = g = b = 150 + 3 * i;
		else if(i < 128) /* bricks */
		{
			int k = i - 16;
			r = 120 + k % 60, g = 60 + k % 37, b = 40 + k % 23;
		}
		else if(i < 192) /* window glass, darker at the bottom */
		{
			int k = i - 128;
			r = 70 - k / 2, g = 100 - k / 2, b = 140 - k;
		}
		else /* window frames */
			r = g = b = 200 - (i - 192) / 2;
		pal[i] = 0x80000000u | (uint32_t)b << 16 | (uint32_t)g << 8 | (uint32_t)r;
	}
	for(int y = 0; y < 256; y++)
		for(int x = 0; x < 256; x++)
		{
			int cx = x & 31, cy = y & 31, idx;
			if(cx >= 6 && cx < 26 && cy >= 4 && cy < 28)
				idx = (cx == 6 || cx == 25 || cy == 4 || cy == 27 || cx == 15) ? 192 + (int)(hash32(x * 977 + y) & 63) : 128 + (cy - 4) * 63 / 23;
			else
			{
				int row = y >> 3, off = (row & 1) << 3;
				if((y & 7) == 0 || ((x + off) & 15) == 0)
					idx = (int)(hash32(x + 256 * y) & 15);
				else
					idx = 16 + (int)(hash32(((x + off) >> 4) * 131 + row * 7919) % 100) + (int)(hash32(x * 31 + y * 17) & 7);
			}
			p8[y * 256 + x] = (uint8_t)idx;
			rgba[y * 256 + x] = pal[idx];
		}
}
