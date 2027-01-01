#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// Code made by the JIT, kept from one run to the next. The compiler is slow
// (over a minute for a first image of the city): what this very executable has
// compiled once is read back instead. Two files: jit.bin of the package, made
// on the computer, and ux0:data/sm2vita/jit.bin with what was met since.
struct BLOCK_CACHE_ENTRY
{
	uint32_t magic;
	uint32_t key[4]; // instructions, address, compiler settings (CBasicBlock::Compile)
	uint32_t sum;    // of the code
	uint32_t flags;
	uint32_t links[2];
	uint32_t codeSize; // the code follows, padded to 4 bytes
	uint32_t refs;     // then this many places holding addresses of the executable
};

// Addresses of the executable are stored relative to it, since the console may
// load it anywhere: a word, or with this flag a movw/movt pair.
static const uint32_t BLOCK_CACHE_REF_MOVW = 0x80000000;

const BLOCK_CACHE_ENTRY* HostBlockFind(const uint32_t key[4]);
// one that has to be compiled now (kind: 0 IOP, 1 VU0, 2 VU1, 3 EE and GetCacheExtra() << 4): kept in blocs-neufs.bin as ../blocs/blocs.bin has them
void HostBlockMissed(uint32_t kind, uint32_t address, uint32_t hints, const uint32_t* code, size_t count);
void HostBlockAdd(const uint32_t key[4], uint32_t flags, const uint32_t links[2], const void* code, size_t size, const std::vector<uint32_t>& refs);
const void* HostBlockCode(const BLOCK_CACHE_ENTRY&, std::vector<uint32_t>& buffer); // for this address of the executable

void HostBlockLoad();  // at start, before the first block
void HostBlockFlush(); // now and then, outside of the emulation thread
struct BLOCK_CACHE_STATS
{
	unsigned loaded, found, added;
};
BLOCK_CACHE_STATS HostBlockStats();
