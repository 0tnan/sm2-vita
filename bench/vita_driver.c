/* Freestanding driver for counting ARMv7 instructions under Unicorn.
 *
 * Built with the Vita toolchain (arm-vita-eabi-gcc, Cortex-A9, Thumb-2) and
 * linked at fixed addresses; emu_count.py loads it and calls bench_init()
 * then bench_run(). The guest arena sits at GUEST (g_xbox_mem_offset), the
 * native copy at HOST. Same layout and data as bench.c, smaller sizes so the
 * emulation stays quick. */
#include <stdint.h>
#include <stddef.h>
#include "recomp_types.h"

typedef struct { float x, y, z; } V3;
typedef struct { V3 pos, vel; float life; int flags; } Particle;
typedef struct { float gx, gy, gz, dt, floor_y, bounce; } SimParams;
typedef struct { float min[3], max[3]; } Box;
typedef struct { int next, value, kind, pad; } Node;

int particles_update(Particle *p, int n, const SimParams *s);
int boxes_overlap_count(const Box *b, int n, const Box *q);
void transform_points(const float *m, const V3 *in, float *out, int n);
int list_walk(const Node *nodes, int head);
unsigned hash_bytes(const unsigned char *s, int n);

#define DECL(p) void p##_particles_update(void); void p##_boxes_overlap_count(void); \
    void p##_transform_points(void); void p##_list_walk(void); void p##_hash_bytes(void);
DECL(lx87)
DECL(lsse)

#define N 512
#define NBYTES 8192
#define STACK_TOP 0x01F00000u
#define GUEST ((uint8_t *)0x90000000u)
#define HOST  ((uint8_t *)0x92000000u)
enum { G_PARAMS = 0x0F0000, G_QUERY = 0x0F0100, G_MAT = 0x0F0200,
       G_PART = 0x100000, G_BOX = 0x200000, G_PTS = 0x300000, G_OUT = 0x340000,
       G_NODE = 0x400000, G_BYTES = 0x500000 };
#define GP(base, a) ((void *)((base) + (a)))

/* freestanding libc bits the compiler may call */
void *memcpy(void *d, const void *s, size_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, size_t n) { uint8_t *a = d; while (n--) *a++ = (uint8_t)c; return d; }
/* Only reached by the x87 80-bit load/store helpers, never in the hot loops. */
double frexp(double x, int *e)
{
    union { double d; uint64_t u; } v = { x };
    int ex = (int)((v.u >> 52) & 0x7ff);
    if (ex == 0 || ex == 0x7ff) { *e = 0; return x; }
    *e = ex - 1022;
    v.u = (v.u & ~(0x7ffull << 52)) | (1022ull << 52);
    return v.d;
}
double ldexp(double x, int e)
{
    while (e > 0) { x *= 2.0; e--; }
    while (e < 0) { x *= 0.5; e++; }
    return x;
}

static unsigned lcg = 1234;
static int rnd(void) { lcg = lcg * 1103515245u + 12345u; return (int)((lcg >> 16) & 0x7fff); }

static void fill(uint8_t *m)
{
    lcg = 1234;
    SimParams *s = GP(m, G_PARAMS);
    s->gx = 0.0f; s->gy = -9.81f; s->gz = 0.0f; s->dt = 1.0f / 60.0f; s->floor_y = 0.0f; s->bounce = 0.6f;
    Particle *p = GP(m, G_PART);
    for (int i = 0; i < N; i++) {
        p[i].pos.x = rnd() % 100 - 50.0f; p[i].pos.y = rnd() % 50 + 1.0f; p[i].pos.z = rnd() % 100 - 50.0f;
        p[i].vel.x = (rnd() % 200 - 100) / 10.0f; p[i].vel.y = (rnd() % 200) / 10.0f; p[i].vel.z = (rnd() % 200 - 100) / 10.0f;
        p[i].life = (i % 7) ? 1e6f : -1.0f;
        p[i].flags = 0;
    }
    Box *b = GP(m, G_BOX);
    for (int i = 0; i < N; i++)
        for (int k = 0; k < 3; k++) { b[i].min[k] = rnd() % 1000 - 500.0f; b[i].max[k] = b[i].min[k] + rnd() % 100; }
    Box *q = GP(m, G_QUERY);
    for (int k = 0; k < 3; k++) { q->min[k] = -200.0f; q->max[k] = 200.0f; }
    float *mat = GP(m, G_MAT);
    for (int i = 0; i < 16; i++) mat[i] = (i % 5 == 0) ? 1.0f : (i * 0.25f - 1.0f);
    V3 *pts = GP(m, G_PTS);
    for (int i = 0; i < N; i++) { pts[i].x = rnd() % 100 * 0.5f; pts[i].y = rnd() % 100 * 0.25f; pts[i].z = rnd() % 100 * 0.125f; }
    Node *nd = GP(m, G_NODE);
    static int perm[N];
    for (int i = 0; i < N; i++) perm[i] = i;
    for (int i = N - 1; i > 0; i--) { int j = rnd() % (i + 1), t = perm[i]; perm[i] = perm[j]; perm[j] = t; }
    for (int i = 0; i < N; i++) {
        nd[perm[i]].next = (i + 1 < N) ? perm[i + 1] : -1;
        nd[perm[i]].value = rnd();
        nd[perm[i]].kind = rnd();
    }
    *(int *)GP(m, G_NODE - 16) = perm[0];
    uint8_t *bytes = GP(m, G_BYTES);
    for (int i = 0; i < NBYTES; i++) bytes[i] = (uint8_t)rnd();
}

void bench_init(void)
{
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)GUEST;
    fill(GUEST);
    fill(HOST);
}

static uint32_t call_lifted(void (*fn)(void), int nargs, const uint32_t *args)
{
    g_esp = STACK_TOP;
    for (int i = nargs - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = args[i]; }
    g_esp -= 4; MEM32(g_esp) = 0xDEAD0000u;
    g_fp_top = 0;
    fn();
    return g_eax;
}

static void (*const tabs[2][5])(void) = {
    { lx87_particles_update, lx87_boxes_overlap_count, lx87_transform_points, lx87_list_walk, lx87_hash_bytes },
    { lsse_particles_update, lsse_boxes_overlap_count, lsse_transform_points, lsse_list_walk, lsse_hash_bytes },
};

/* which: 0 native, 1 lifted x87, 2 lifted sse */
uint32_t bench_run(int which, int k)
{
    if (which == 0) {
        uint8_t *m = HOST;
        switch (k) {
        case 0: return particles_update(GP(m, G_PART), N, GP(m, G_PARAMS));
        case 1: return boxes_overlap_count(GP(m, G_BOX), N, GP(m, G_QUERY));
        case 2: transform_points(GP(m, G_MAT), GP(m, G_PTS), GP(m, G_OUT), N); return 0;
        case 3: return list_walk(GP(m, G_NODE), *(int *)GP(m, G_NODE - 16));
        default: return hash_bytes(GP(m, G_BYTES), NBYTES);
        }
    }
    uint32_t a[4];
    void (*const *t)(void) = tabs[which - 1];
    switch (k) {
    case 0: a[0] = G_PART; a[1] = N; a[2] = G_PARAMS; return call_lifted(t[0], 3, a);
    case 1: a[0] = G_BOX; a[1] = N; a[2] = G_QUERY; return call_lifted(t[1], 3, a);
    case 2: a[0] = G_MAT; a[1] = G_PTS; a[2] = G_OUT; a[3] = N; call_lifted(t[2], 4, a); return 0;
    case 3: a[0] = G_NODE; a[1] = *(uint32_t *)GP(GUEST, G_NODE - 16); return call_lifted(t[3], 2, a);
    default: a[0] = G_BYTES; a[1] = NBYTES; return call_lifted(t[4], 2, a);
    }
}
