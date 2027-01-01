// What the translated blocks of the IOP use (iop2c.py)
#pragma once
#include "MIPS.h"
#include "COP_SCU.h"
#include "MemoryUtils.h"

typedef uint32 (*IopBlockFunction)(CMIPS*, uint32 pc);
struct IOP_BLOCK
{
	uint32 begin, count, words;
	IopBlockFunction function;
};

extern "C" uint32 LWL_Proxy(uint32, uint32, CMIPS*);
extern "C" uint32 LWR_Proxy(uint32, uint32, CMIPS*);
extern "C" void SWL_Proxy(uint32, uint32, CMIPS*);
extern "C" void SWR_Proxy(uint32, uint32, CMIPS*);

#define G(i) c->m_State.nGPR[i].nV[0]
// An address that is not a multiple of the size is an error for the PS2. The JIT rounds it down; so does the test (test.cpp)
#ifdef IOP_ALIGN_DOWN
#define LD(type, host, offset) (*reinterpret_cast<type*>(reinterpret_cast<uintptr_t>((host) + (offset)) & ~static_cast<uintptr_t>(sizeof(type) - 1)))
#define SLOW(address, size) (c->m_pageLookup[(address) >> 12] ? (address) & ~((size) - 1u) : (address))
#else
#define LD(type, host, offset) (*reinterpret_cast<type*>((host) + (offset)))
#define SLOW(address, size) (address)
#endif
enum : uint32 { IOP_RAM_BYTES = 0x200000 };

static inline char* Ram(CMIPS* c) { return static_cast<char*>(c->m_pageLookup[0]); }

// Where the PS2's address is, when all the bytes from lo to hi around it are in the RAM (not in its mirrors)
static inline char* Host(char* ram, uint32 base, int lo, int hi)
{
	return ((base + lo) | (base + hi)) < IOP_RAM_BYTES ? ram + static_cast<int32>(base) : nullptr; // signed: the same on 64 bits
}

static __attribute__((noinline, cold)) uint32 GetByte(CMIPS* c, uint32 a) { return MemoryUtils_GetByteProxy(c, a); }
extern uint32 (*g_hostIopReadSpu2)(uint32);
static __attribute__((noinline)) uint32 GetHalf(CMIPS* c, uint32 a)
{
	if(((a & 0x1FFFF801) == 0x1F900000) && g_hostIopReadSpu2) return g_hostIopReadSpu2(a & 0x1FFFFFFF);
	return MemoryUtils_GetHalfProxy(c, SLOW(a, 2));
}
static __attribute__((noinline, cold)) uint32 GetWord(CMIPS* c, uint32 a) { return MemoryUtils_GetWordProxy(c, SLOW(a, 4)); }
static __attribute__((noinline, cold)) void SetByte(CMIPS* c, uint32 v, uint32 a) { MemoryUtils_SetByteProxy(c, v, a); }
static __attribute__((noinline, cold)) void SetHalf(CMIPS* c, uint32 v, uint32 a) { MemoryUtils_SetHalfProxy(c, v, SLOW(a, 2)); }
static __attribute__((noinline, cold)) void SetWord(CMIPS* c, uint32 v, uint32 a) { MemoryUtils_SetWordProxy(c, v, SLOW(a, 4)); }

static __attribute__((noinline)) void Syscall(CMIPS* c, uint32 at)
{
	c->m_State.nCOP0[CCOP_SCU::EPC] = at;
	c->m_State.nHasException = MIPS_EXCEPTION_SYSCALL;
}
static __attribute__((noinline)) void DivS(CMIPS* c, uint32 a, uint32 b)
{
	uint32 lo, hi;
	if(b == 0) lo = static_cast<int32>(a) < 0 ? 1 : ~0u, hi = a;
	else if(a == 0x80000000 && b == 0xFFFFFFFF) lo = 0x80000000, hi = 0;
	else lo = static_cast<int32>(a) / static_cast<int32>(b), hi = static_cast<int32>(a) % static_cast<int32>(b);
	c->m_State.nLO[0] = lo, c->m_State.nHI[0] = hi;
}
static __attribute__((noinline)) void DivU(CMIPS* c, uint32 a, uint32 b)
{
	uint32 lo = b ? a / b : ~0u, hi = b ? a % b : a;
	c->m_State.nLO[0] = lo, c->m_State.nHI[0] = hi;
}
