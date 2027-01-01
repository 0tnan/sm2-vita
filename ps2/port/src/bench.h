// Test runs without anybody at the console (banc.sh, on the computer): the folder banc/ holds everything such a run reads and
// writes, the player's own log, options and saves are left alone. banc/go.txt starts one and is taken away at once: the
// next launch is an ordinary one.
#pragma once
#include <string>
#include <vector>
#include <cstdint>

struct BENCH
{
	struct PAD
	{
		uint32_t at, buttons; // vertical blanks of the PS2 since the state was loaded; SCE_CTRL_*
		uint8_t axes[4];      // left x, y, right x, y
	};
	bool on = false;
	int seconds = 60, skip = 5;  // measured once the state has run for `skip` s
	std::vector<PAD> pad;
	struct PLACE { float x, z; };
	std::vector<PLACE> tour;     // but=x z: see BenchTour
	float side = 1;              // cote=-1: the camera's row 0 looks to the left
	std::vector<int> photos;     // seconds since the state was loaded: the screen to photo-<n>.raw
	std::vector<uint32_t> images; // image=n: the nth one shown since the state was loaded, to photo-i<n>.raw: with vblanks= (and reserve=0) the same one in two builds
	uint32_t shown = 0;
	uint32_t from = 0;           // vertical blank at which the state was loaded
	bool running = false;
	int profile = 0; // 1 + the thread whose stack is kept
	// vblanks=a b: measured from one vertical blank of the PS2 to another instead (with avance=0, bonus=0, limite=0 nothing
	// depends on the time any more: the same work each time, two programs can be compared by the time that they take)
	struct MARK
	{
		uint64_t us, busy, flips, run[7];
	};
	uint32_t first = 0, last = 0;
	MARK mark[2] = {};
	volatile int marked = 0;
};
extern BENCH g_bench;
extern std::string g_dataDir; // ux0:data/sm2vita, or its folder banc
void BenchLoad();
const BENCH::PAD* BenchPad(uint32_t vblanks);
const BENCH::PAD* BenchTour(const uint8_t* ram, uint32_t vblanks);
void BenchPhoto(int second);
void BenchShown(const void* pixels); // by the thread that shows the images
void BenchVBlank(uint32_t vblanks); // by the emulator's thread, at each of them
extern const int* g_benchThreads;
extern int g_benchWatch; // the thread that watches the others, for the log
void BenchReport();
// when each image was asked by the game (value: its time, in 1/4500 s), given to the GPU, and seen: pas.bin, for py/pace119.py
enum { PACE_ASKED, PACE_GIVEN, PACE_SEEN };
void BenchPace(uint32_t what, uint32_t value);
void BenchPaceSave();
// profile.cpp
void ProfileStart(const int* threads); // emu, vif1, gs, vif2, spu as Sm2Probe.h numbers them
void ProfileEnd();
void ProfileCalls();
