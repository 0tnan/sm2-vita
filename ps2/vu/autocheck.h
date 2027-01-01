/* forced include for vuauto.py: says which computed jumps are not translated yet */
#include <stdio.h>
#define VU2C_JR_MISS(x) fprintf(stderr, "JRMISS %x\n", (unsigned)(x))
#include <stdint.h>
static inline __attribute__((unused)) uint32_t Sm2PacketHash(const void* memory, uint32_t address)
{ // of the GIF packet at address (qwords), in the 22 bits above the address
	const uint32_t* m = (const uint32_t*)memory;
	uint32_t h = 0x811C9DC5, a = address & 0x3FF, n = 0;
	for(int tags = 0; tags < 64; tags++)
	{
		const uint32_t* t = m + a * 4;
		uint32_t loops = t[0] & 0x7FFF, regs = t[1] >> 28 ? t[1] >> 28 : 16, flg = t[1] >> 26 & 3;
		uint32_t size = 1 + (flg == 0 ? loops * regs : flg == 1 ? (loops * regs + 1) / 2 : loops);
		for(uint32_t q = 0; q < size && n < 1024; q++, n++, a = (a + 1) & 0x3FF)
			for(int k = 0; k < 4; k++) h = (h ^ m[a * 4 + k]) * 0x01000193;
		if(t[0] & 0x8000) break;
	}
	return (address & 0x3FF) | (h ^ h >> 11) << 10;
}
