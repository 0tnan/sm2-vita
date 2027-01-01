/* Runs ../vu/hand0298.c on a captured state (Mac check and Vita bench);
 * build hand0298.c with -DHAND_ON_KICK to catch each box's packet. */
#include <string.h>
#include "vu_rt.h"

void vu_hand0298(vu_state*, uint32_t*, uint32_t);

void run_hand0298(const uint32_t vf[32][4], const uint32_t vi[16], uint32_t* mem, uint32_t addr)
{
	static vu_state s __attribute__((aligned(16)));
	memset(&s, 0, sizeof(s));
	memcpy(s.vf, vf, sizeof(s.vf));
	for(int k = 0; k < 16; k++) s.vi[k] = (int16_t)vi[k];
	vu_hand0298(&s, mem, addr);
}
