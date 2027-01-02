// Disc image on the memory card: 64-bit offsets (the C library's stop at
// 2 GB, the game's image is 4.1 GB) and read-ahead.
#pragma once
#include <memory>
#include <vector>
#include "Stream.h"
std::unique_ptr<Framework::CStream> OpenDiscStream(const char* path);
struct DISC_PIECE; // languages.h
// From now on, for the discs that are opened: these parts come from another file
void DiscPieces(const char* other, std::vector<DISC_PIECE> pieces);

// time spent waiting for the memory card, since the last [STAT] line
struct DISC_STATS
{
	uint32 reads = 0, bytes = 0, asked = 0;
	uint32 ahead = 0; // blocks read by the other thread, before they were wanted
	uint32 voices = 0; // bytes that came from the other file (languages.h)
	uint32 soon = 0; // the same, for what the game had just asked for
	uint32 time = 0, longest = 0; // microseconds
};
extern DISC_STATS g_discStats;
