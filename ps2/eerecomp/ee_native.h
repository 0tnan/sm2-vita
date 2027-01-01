/* Interface between translated EE code (ee2c.py + ee_host.c, built as one
 * library) and the emulator that hosts it (Play!, ps2/patches/0003).
 * Plain C so the library does not depend on the emulator's C++ ABI; the
 * emulator copy lives in Play!'s Source/ee/ee_native.h (keep them equal).
 *
 * The host: gets the API with ee_native_get(), checks that the game's .text
 * in guest RAM hashes to text_hash, fills tab (one entry per 4 KB guest page:
 * host page address minus guest page address, 0 for the slow path), gives
 * its slow-path memory handlers with set_host, then calls run(state, pc)
 * from its dispatch loop whenever has(pc). The state is the host's MIPS
 * state (Play!'s MIPSSTATE layout, see ee_rt.h). */
#ifndef EE_NATIVE_H
#define EE_NATIVE_H
#include <stdint.h>

#define EE_NATIVE_VERSION 6

#ifdef __cplusplus
extern "C" {
#endif

struct ee_host
{
	uint32_t (*r8)(void* state, uint32_t addr);
	uint32_t (*r16)(void* state, uint32_t addr);
	uint32_t (*r32)(void* state, uint32_t addr);
	uint64_t (*r64)(void* state, uint32_t addr);
	void (*r128)(void* state, uint32_t addr, void* out16);
	void (*w8)(void* state, uint32_t addr, uint32_t v);
	void (*w16)(void* state, uint32_t addr, uint32_t v);
	void (*w32)(void* state, uint32_t addr, uint32_t v);
	void (*w64)(void* state, uint32_t addr, uint64_t v);
	void (*w128)(void* state, uint32_t addr, const void* in16);
	/* VU0: its memories; set to 0 when the code in micro memory changes; runs a program in the host's own way */
	const uint32_t* vu0_mem;
	const void* vu0_micro;
	uint8_t* vu0_known;
	void (*vu0_run)(void* state, uint32_t entry);
	/* run() goes on at the place where a function ends, as the host's loop would, except when one of these says no:
	 * not 0 (the game's code was written to), and an address that the host must run its own way */
	const volatile uint32_t* stop;
	const uint32_t* skip_pc;
	/* The time slice is over, left (0 or less) is what there is of it. The host does what comes before the next one and
	 * returns its length, for the code to go on where it is. 0: run() has to return, the host needs the registers */
	int32_t (*next_slice)(int32_t left);
	/* syscall, or ei, at pc: does it if the code can go on after it, left is what there is of the slice once it is
	 * counted. Returns what the slice is then; 0: refused, nothing is done; less: done, but run() has to return */
	int32_t (*ask)(uint32_t pc, int ei, int32_t left);
	/* The game's display lists. list_wait(1): it is about to wait for the end of one, and has built the next; (0): it has
	 * waited. list_told is not 0 while the game believes that a list is done and the host still reads its memory:
	 * list_end() returns once it is over */
	void (*list_wait)(int on);
	const volatile uint32_t* list_told;
	void (*list_end)(void);
	/* meanwhile, the game is about to free the block at that address: returns once the host does not read it any more */
	void (*list_free)(uint32_t address);
	/* the main loop has read its clock, and is about to take the time that went by since the turn before */
	void (*main_step)(void);
};

struct ee_native_stats
{
	uint64_t runs;       /* run() calls that entered native code */
	uint64_t bails;      /* guards that found a 64-bit value: host runs that code */
	uint64_t bad_resume; /* resume address unknown to the function (should be 0) */
	uint64_t left_call;  /* indirect calls/jumps to code that is not translated */
	uint32_t first_bail, first_bad, first_left, pad;
};

enum
{
	EE_RUN_NONE = 0, /* no native entry at pc */
	EE_RUN_OK = 1,   /* ran; state->pc is where the host goes on */
	EE_RUN_BAIL = 2, /* a guard refused, or an instruction that is not translated: the host must run its own code at state->pc */
};

struct ee_native_api
{
	uint32_t version;
	uint32_t state_size; /* bytes of the host state the code uses */
	uint32_t text_lo, text_hi;
	uint64_t text_hash; /* ee_text_hash() of the guest words in [text_lo, text_hi) */
	uintptr_t* tab;     /* 1 << 20 entries */
	uint32_t nfuncs, nentries;
	void (*set_host)(const struct ee_host* host);
	int (*has)(uint32_t pc);
	int (*run)(void* state, uint32_t pc);
	struct ee_native_stats* stats;
};

typedef const struct ee_native_api* (*ee_native_get_fn)(void);
const struct ee_native_api* ee_native_get(void);

/* FNV-1a over 32-bit words (the generator computes the same in Python) */
static inline uint64_t ee_text_hash(const uint32_t* w, uint32_t n)
{
	uint64_t h = 0xcbf29ce484222325ull;
	for(uint32_t i = 0; i < n; i++)
	{
		h ^= w[i];
		h *= 0x100000001b3ull;
	}
	return h;
}

#ifdef __cplusplus
}
#endif
#endif
