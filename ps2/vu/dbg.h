#include <stdint.h>
extern uint16_t g_writer[1024];
extern uint32_t g_trace[1 << 16], g_ntrace;
#define VU_NOTE_ST(pc, a) (g_writer[(a) & 0x3FF] = (pc), g_trace[g_ntrace++ & 0xFFFF] = 0x80000000u | ((uint32_t)(pc) << 12) | ((a) & 0x3FF))
extern uint64_t g_pccount[2048];
#define VU_TRACE(pc) (g_trace[g_ntrace++ & 0xFFFF] = (pc), g_pccount[(pc) >> 3]++)
