// The models made of boxes (vu1_box.cpp): for vu1_mesh.cpp and ../../vu/boxcheck.cpp.
#pragma once
#include <arm_neon.h>
#include <vector>
#include "ee/HostModel.h"
#include "vu1_box.h"
extern "C"
{
#include "../vu1/vu_rt.h"
}

enum
{
	BOX_START = 0x0018,   // where the piece starts: the constants
	BOX_PROGRAM = 0x0298, // where it goes on, each time there are boxes in the memory
};

// Reads the piece of list. false: it is not as expected. The boxes are for the GPU, starting where BoxModelRoom says they fit.
bool BoxModelRead(HOST_MODEL&, const uint8* start, uint32 size, std::vector<BOX_DATA>& boxes);
// What there is to draw of it, once the program at BOX_START has run: codes (four bits for each box). false: nothing
bool BoxModelLook(const HOST_MODEL&, const vu_state&, const uint32* memory, std::vector<uint32>& codes);
void BoxModelConstants(const vu_state&, const uint32* memory, float32x4_t* constants);
// The registers as the program leaves them
void BoxModelLeave(const HOST_MODEL&, vu_state&, const std::vector<uint32>& codes);
