/*
 * Spider-Man 2 (Xbox) - host entry point for macOS / Linux.
 *
 * Same boot order as XboxRecomp's templates/new-game/src/main.c (WinMain),
 * with the POSIX pieces from docs/runtime/README.md: a SIGSEGV/SIGBUS handler
 * that hands trapped hardware registers to xbox_PosixMmioFault, and
 * xbox_HostWindowMain so the framebuffer window lives on the main thread.
 *
 * XBE: "Spider-Man 2", title ID 0x4156002B, XDK 5849, built 2004-05-18.
 * Base 0x00010000, entry 0x00390910, 13 sections, 120 kernel imports.
 */

#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE

#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "kernel/kernel.h"
#include "kernel/xbox_memory_layout.h"
#include "usb/ohci.h"
#include "video/video_player.h"

#define SM2_ENTRY_POINT 0x00390910u
#define SM2_XBE_PATH    "game/default.xbe"
#define SM2_GAME_DIR    "game"
#define SM2_SAVE_DIR    "save"

extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
extern RECOMP_TLS uint32_t g_ebx, g_esi, g_edi;
extern ptrdiff_t g_xbox_mem_offset;
extern volatile uint32_t g_icall_trace[16];
extern volatile uint32_t g_icall_trace_idx;

typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;

extern int recomp_dispatch_init(void);
extern void xbe_entry_point(void);

/* ---- crash report ------------------------------------------------------ */

/* Async-signal-unsafe on purpose: this only runs on a real crash, right
 * before the process dies, and the report is the whole point. */
static void report_crash(int sig, siginfo_t *si, void *ucv)
{
    uintptr_t fault = (uintptr_t)si->si_addr;
    Dl_info info;
    void *pc = NULL;

#if defined(__APPLE__) && defined(__aarch64__)
    pc = (void *)((ucontext_t *)ucv)->uc_mcontext->__ss.__pc;
#elif defined(__linux__) && defined(__aarch64__)
    pc = (void *)((ucontext_t *)ucv)->uc_mcontext.pc;
#elif defined(__linux__) && defined(__x86_64__)
    pc = (void *)((ucontext_t *)ucv)->uc_mcontext.gregs[REG_RIP];
#else
    (void)ucv;
#endif

    fprintf(stderr, "[CRASH] signal %d at pc=%p, fault addr=%p\n",
            sig, pc, (void *)fault);
    if (pc && dladdr(pc, &info) && info.dli_sname)
        fprintf(stderr, "  in %s+0x%lX\n", info.dli_sname,
                (unsigned long)((uintptr_t)pc - (uintptr_t)info.dli_saddr));
    if (g_xbox_mem_offset)
        fprintf(stderr, "  guest VA of fault: 0x%08X\n",
                (uint32_t)(fault - (uintptr_t)g_xbox_mem_offset));
    fprintf(stderr, "  guest regs: eax=%08X ecx=%08X edx=%08X esp=%08X\n",
            g_eax, g_ecx, g_edx, g_esp);
    fprintf(stderr, "              ebx=%08X esi=%08X edi=%08X\n",
            g_ebx, g_esi, g_edi);

    if (g_xbox_mem_offset && g_esp) {
        const uint32_t *sp =
            (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
        int i, shown = 0;
        fprintf(stderr, "  guest stack (return addresses, innermost first):\n");
        for (i = 0; i < 256 && shown < 24; i++) {
            uint32_t v = sp[i];
            if (v > g_xbox_code_lo && v < g_xbox_code_hi) {
                fprintf(stderr, "    [esp+%-4d] 0x%08X\n", i * 4, v);
                shown++;
            }
        }
        if (!shown)
            fprintf(stderr, "    (no return addresses in range)\n");
    }
    fprintf(stderr, "  recent ICALL targets:");
    for (unsigned k = 0; k < 16; k++)
        fprintf(stderr, " %08X", g_icall_trace[(g_icall_trace_idx + k) & 15]);
    fprintf(stderr, "\n");
    fflush(stderr);
}

static void on_fault(int sig, siginfo_t *si, void *ucv)
{
    if (xbox_PosixMmioFault(ucv, (uintptr_t)si->si_addr))
        return; /* trapped register serviced, pc advanced */
    report_crash(sig, si, ucv);
    signal(sig, SIG_DFL); /* re-fault and die with the default action */
}

/* ---- executed-instruction counters ------------------------------------- */

/* The build made from src/recomp/gen_icount (tools/icount_instrument.py)
 * advances, at every basic block, the x86 instruction count of that block in
 * the running host thread's slot -- `spin` for busy-wait loops, `insns` for
 * everything else. A thread gets its slot the first time it runs guest code;
 * first_va (the first function it ran) tells the threads apart. Slots are
 * `rep` adds the elements moved by rep movs/stos, which the block counts
 * as one instruction each. Slots are
 * written only by their own thread; the sampler's reads may be a few counts
 * stale, which is noise next to millions per frame. Unused in the normal build. */
struct sm2_ic { uint64_t insns, spin, rep; };

#define SM2_IC_MAX 64
static struct sm2_ic g_ic[SM2_IC_MAX];
static uint32_t g_ic_first_va[SM2_IC_MAX];
static uint64_t g_ic_tid[SM2_IC_MAX];
static int g_ic_n;
static struct sm2_ic g_ic_overflow;
static pthread_mutex_t g_ic_lock = PTHREAD_MUTEX_INITIALIZER;
_Thread_local struct sm2_ic *t_sm2_ic;

struct sm2_ic *sm2_ic_register(uint32_t first_va)
{
    struct sm2_ic *slot = &g_ic_overflow;
    uint64_t tid = 0;

    pthread_threadid_np(NULL, &tid);
    pthread_mutex_lock(&g_ic_lock);
    if (g_ic_n < SM2_IC_MAX) {
        g_ic_first_va[g_ic_n] = first_va;
        g_ic_tid[g_ic_n] = tid;
        slot = &g_ic[g_ic_n++];
    }
    pthread_mutex_unlock(&g_ic_lock);
    t_sm2_ic = slot;
    fprintf(stderr, "[ICOUNT] thread %llu starts guest code at 0x%08X (slot %d)\n",
            (unsigned long long)tid, first_va, (int)(slot - g_ic));
    return slot;
}

/* Per-block execution counts, defined by gen_icount/sm2_bb.c (map in
 * gen_icount/blocks.tsv). The weak stand-ins keep the normal build linking. */
__attribute__((weak)) uint64_t g_sm2_bb[1];
__attribute__((weak)) uint32_t g_sm2_bb_n;

/* Write a snapshot of the block counts next to the trigger file. */
static void bb_dump(const char *trigger, uint64_t t_ms)
{
    char path[1024];
    FILE *f;

    snprintf(path, sizeof path, "%s.%llu.bin", trigger, (unsigned long long)t_ms);
    f = fopen(path, "wb");
    if (f) {
        fwrite(g_sm2_bb, sizeof g_sm2_bb[0], g_sm2_bb_n, f);
        fclose(f);
    }
    unlink(trigger);
    fprintf(stderr, "[ICOUNT] %u block counts -> %s\n", g_sm2_bb_n, path);
}

extern uint32_t nv2a_pb_exec_flip_count(void);
extern volatile int g_nv2a_skip_draws;
extern void nv2a_pb_exec_set_flip_pacing(int mode);

/* SM2_ICOUNT_MS=N: every N ms print the executor's flips and, per thread,
 * the counters. While the file named by SM2_NODRAW_FILE exists, the executor
 * skips draws, so frames cost only the guest's own work and the title runs
 * at its real pace instead of the CPU rasteriser's. While the file named by
 * SM2_PACE_FILE exists, flips are held to the vblank as D3D does ("edge"),
 * so frames come at the title's own cadence (30 or 60 Hz) rather than as
 * fast as the host allows; menus are easier to drive with it off. Creating
 * the file named by SM2_BBDUMP_FILE writes the per-block counts beside it. */
static void *icount_sampler(void *arg)
{
    unsigned ms = (unsigned)(uintptr_t)arg;
    const char *nodraw = getenv("SM2_NODRAW_FILE");
    const char *pace = getenv("SM2_PACE_FILE");
    const char *bbdump = getenv("SM2_BBDUMP_FILE");
    int paced = 0;
    uint64_t t0 = 0;
    struct timespec ts;
    int i, n;

    for (;;) {
        if (nodraw) {
            int skip = access(nodraw, F_OK) == 0;
            if (skip != g_nv2a_skip_draws) {
                g_nv2a_skip_draws = skip;
                fprintf(stderr, "[ICOUNT] draws %s\n", skip ? "skipped" : "on");
            }
        }
        if (pace && (access(pace, F_OK) == 0) != paced) {
            paced = !paced;
            nv2a_pb_exec_set_flip_pacing(paced ? 2 : 0);
        }
        clock_gettime(CLOCK_MONOTONIC, &ts);
        uint64_t now = (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
        if (!t0)
            t0 = now;
        if (bbdump && g_sm2_bb_n && access(bbdump, F_OK) == 0)
            bb_dump(bbdump, now - t0);
        n = g_ic_n;
        fprintf(stderr, "[ICOUNT] t=%llu flips=%u nodraw=%d paced=%d",
                (unsigned long long)(now - t0), nv2a_pb_exec_flip_count(),
                g_nv2a_skip_draws, paced);
        for (i = 0; i < n; i++)
            fprintf(stderr, " | %08X %llu %llu %llu", g_ic_first_va[i],
                    (unsigned long long)g_ic[i].insns,
                    (unsigned long long)g_ic[i].spin,
                    (unsigned long long)g_ic[i].rep);
        fprintf(stderr, "\n");
        usleep(ms * 1000u);
    }
    return NULL;
}

/* ---- boot -------------------------------------------------------------- */

static int load_file(const char *path, void **out, size_t *out_size)
{
    FILE *f = fopen(path, "rb");
    long n;
    void *buf;

    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || !(buf = malloc((size_t)n))) {
        fclose(f);
        return 0;
    }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return 0;
    }
    fclose(f);
    *out = buf;
    *out_size = (size_t)n;
    return 1;
}

static int boot_and_run(void)
{
    void *xbe = NULL;
    size_t xbe_size = 0;

    printf("=== Spider-Man 2 - static recompilation ===\n");

    if (!load_file(SM2_XBE_PATH, &xbe, &xbe_size)) {
        fprintf(stderr, "Cannot read %s (run from the sm2recomp folder)\n",
                SM2_XBE_PATH);
        return 1;
    }
    printf("XBE loaded: %zu bytes\n", xbe_size);

    if (!xbox_MemoryLayoutInit(xbe, xbe_size)) {
        fprintf(stderr, "xbox_MemoryLayoutInit failed\n");
        return 1;
    }
    g_xbox_mem_offset = xbox_GetMemoryOffset();
    printf("Guest memory mapped, offset 0x%llX\n",
           (unsigned long long)g_xbox_mem_offset);

    if (getenv("RECOMP_AC97_READY")) {
        g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
        fprintf(stderr, "[BOOT] emulated APU %s\n",
                g_apu_state ? "up" : "FAILED to initialise");
    }

    /* The XPP (pad) driver is statically linked and talks to the MCPX OHCI
     * controllers directly, so a pad only exists if they are modelled.
     * Opt-in inside: does nothing unless RECOMP_USB is set. */
    xbox_OhciInit();

    xbox_kernel_init();
    /* File I/O completion routines run at the next alertable wait, as on the
     * console, not inline inside NtReadFile. The pack streamer that reads
     * AMALGA_XB.PAK (read issued from 0x0038FFD7 with NtUserIoApcDispatcher)
     * otherwise sees its completion before it marked the request pending and
     * polls its mutex forever. RECOMP_INLINE_IO_APC=1 restores the old way. */
    if (!getenv("RECOMP_INLINE_IO_APC"))
        xbox_SetDeferredIoApc(1);
    xbox_path_init(SM2_GAME_DIR, SM2_SAVE_DIR);
    xbox_kernel_bridge_init();

    g_esp = XBOX_STACK_TOP;

    if (!recomp_dispatch_init())
        fprintf(stderr, "[BOOT] flat dispatch unavailable; "
                        "indirect calls will use the binary search\n");
    xbox_WatchdogStart();

    {
        const char *ms = getenv("SM2_ICOUNT_MS");
        pthread_t th;
        if (ms && atoi(ms) > 0 &&
            pthread_create(&th, NULL, icount_sampler,
                           (void *)(uintptr_t)atoi(ms)) == 0)
            pthread_detach(th);
    }

    printf("Entry 0x%08X, esp 0x%08X - starting game\n", SM2_ENTRY_POINT, g_esp);
    fflush(stdout);

    xbe_entry_point();

    printf("Game returned.\n");
    xbox_kernel_shutdown();
    xbox_MemoryLayoutShutdown();
    free(xbe);
    return 0;
}

int main(void)
{
    struct sigaction sa;

    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);

    return xbox_HostWindowMain(boot_and_run);
}
