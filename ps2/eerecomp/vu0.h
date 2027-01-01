/* VU0 programs called by the game's code (vcallms), see vu0gen.py */
#pragma once
#include <stdint.h>
/* runs the program at this address on the registers of s */
void ee_vu0_run(ee_state* s, const uint32_t* mem, uint32_t entry);
/* is this the micro memory the programs come from? */
int ee_vu0_same(const void* micro);
