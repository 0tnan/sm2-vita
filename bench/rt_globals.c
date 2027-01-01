/* Minimal runtime state for lifted kernels: the register file and the few
 * helpers the generated code links against. Same definitions as XboxRecomp's
 * tools/conformance/harness.py preamble. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "recomp_types.h"

RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi;
RECOMP_TLS uint32_t g_seh_ebp, g_ebp;
RECOMP_TLS int g_df;
RECOMP_TLS uint32_t g_eflags;
RECOMP_TLS uint32_t g_fs_base;
RECOMP_TLS double g_fp_stack[8];
RECOMP_TLS int g_fp_top;
RECOMP_TLS uint16_t g_fp_control_word = 0x027F;
RECOMP_TLS uint32_t g_mxcsr = 0x1F80;
RECOMP_TLS int g_fp_cmp;
RECOMP_TLS uint16_t g_fp_cc = 0x4000;
RECOMP_TLS RecompXmm g_xmm0, g_xmm1, g_xmm2, g_xmm3, g_xmm4, g_xmm5, g_xmm6, g_xmm7;
volatile uint32_t g_icall_trace[16];
volatile uint32_t g_icall_trace_idx;
volatile uint64_t g_icall_count;
ptrdiff_t g_xbox_mem_offset;
int g_unimpl_count;

void recomp_icall_fail_log(uint32_t va) { (void)va; }
void recomp_unimpl(const char *text, uint32_t va) { (void)text; (void)va; g_unimpl_count++; }
