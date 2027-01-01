// Once at the start, for the log: what the memory of this console costs. A quarter of the main thread's time goes, on the
// bench, to code that is not in the caches; the bench only supposes how long that takes, and whether asking for it ahead helps.
// Less than half a second.
#include <arm_neon.h>
#include <cstdint>
#include <cstdlib>
#include "gxm_core.h"
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>

enum
{
	LINE = 32,
};
// Four pieces of code: one line after the other, or every third one; and the same, asking for the lines eight (or two) ahead
asm(R"(
	.text
	.arm
	.align 5
memory_test_row:
	.rept 4096
	.rept 8
	mov r1, r1
	.endr
	.endr
	bx lr
	.align 5
memory_test_row_ahead:
	.rept 1024
	pld [pc, #248]
	pld [pc, #276]
	pld [pc, #304]
	pld [pc, #332]
	.rept 28
	mov r1, r1
	.endr
	.endr
	bx lr
	.align 5
	.space 512
	.align 5
memory_test_jumps:
	.rept 1365
	.rept 7
	mov r1, r1
	.endr
	b . + 68
	.space 64
	.endr
	bx lr
	.align 5
memory_test_jumps_ahead:
	.rept 1365
	pld [pc, #184]
	.rept 6
	mov r1, r1
	.endr
	b . + 68
	.space 64
	.endr
	bx lr
	.align 5
	.space 512
	.thumb
	.text
)");
extern "C" void memory_test_row(), memory_test_row_ahead(), memory_test_jumps(), memory_test_jumps_ahead();

static uint32_t Now() { return sceKernelGetProcessTimeLow(); }

void HostMemoryTest()
{
	enum { BYTES = 4 << 20, LINES = BYTES / LINE, STEPS = 16384 };
	auto memory = static_cast<uint8_t*>(aligned_alloc(4096, BYTES));
	if(!memory) return;
	const double clock = scePowerGetArmClockFrequency(); // cycles in a microsecond
	auto next = [memory](uint32_t line) -> uint32_t& { return *reinterpret_cast<uint32_t*>(memory + line * LINE); };
	// a tour of the first lines, in no order
	const auto shuffle = [&](uint32_t lines) {
		for(uint32_t i = 0; i < lines; i++) next(i) = i;
		uint32_t seed = 12345;
		for(uint32_t i = lines - 1; i > 0; i--)
		{
			seed = seed * 1664525 + 1013904223;
			const uint32_t k = (seed >> 8) % i;
			std::swap(next(i), next(k));
		}
	};
	uint32_t sink = 0;
	const auto chase = [&](uint32_t steps) {
		uint32_t at = 0;
		const uint32_t start = Now();
		for(uint32_t i = 0; i < steps; i++) at = next(at);
		const double time = Now() - start;
		sink += at;
		return time * clock / steps;
	};
	const auto read = [&](uint32_t ahead) { // all of it in order: the caches have nothing of the code after that
		uint32x4_t sum = vdupq_n_u32(0);
		const uint32_t start = Now();
		for(uint32_t i = 0; i < BYTES; i += LINE)
		{
			if(ahead) __builtin_prefetch(memory + i + ahead);
			sum = vaddq_u32(sum, vld1q_u32(reinterpret_cast<uint32_t*>(memory + i)));
		}
		const double time = Now() - start;
		sink += vgetq_lane_u32(sum, 0);
		return time * clock / LINES;
	};
	shuffle(LINES);
	const double far = chase(STEPS);
	// two at the same time
	double two;
	{
		uint32_t a = 0, b = next(LINES / 2);
		const uint32_t start = Now();
		for(uint32_t i = 0; i < STEPS; i++) a = next(a), b = next(b);
		two = (Now() - start) * clock / STEPS;
		sink += a + b;
	}
	const double row = read(0), rowAhead = read(256);
	shuffle(128 * 1024 / LINE); // more than the first cache, less than the second
	chase(8192);
	const double close = chase(STEPS);
	double code[4] = {1e9, 1e9, 1e9, 1e9};
	void (*const run[4])() = {memory_test_row, memory_test_row_ahead, memory_test_jumps, memory_test_jumps_ahead};
	for(int turn = 0; turn < 3; turn++)
		for(int i = 0; i < 4; i++)
		{
			read(0);
			const uint32_t start = Now();
			run[i]();
			code[i] = std::min(code[i], (Now() - start) * clock / (i < 2 ? 4096 : 1365));
		}
	free(memory);
	HostLog("[HOST] memory, in cycles at %.0f MHz: data far away %.0f, two at once %.0f, in the second cache %.0f, in a row %.1f a line (asked ahead %.1f) | code a line of 8: in a row %.0f (asked ahead %.0f), every third line %.0f (asked ahead %.0f) [%u]",
	        clock, far, two, close, row, rowAhead, code[0], code[1], code[2], code[3], sink & 1);
}
