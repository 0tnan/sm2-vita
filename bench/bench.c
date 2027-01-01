/* Native vs lifted timing for the kernels in kernels.c.
 *
 * Guest memory is one arena; guest address A lives at arena + A
 * (g_xbox_mem_offset = arena). Native kernels get host pointers into a
 * separate copy of the same data, so both sides start from identical inputs
 * and the results can be compared. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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

extern int g_unimpl_count;

#define N 4096
#define NBYTES 65536
#define ARENA (32u << 20)
#define STACK_TOP 0x01F00000u
/* guest layout */
enum { G_PARAMS = 0x0F0000, G_QUERY = 0x0F0100, G_MAT = 0x0F0200,
       G_PART = 0x100000, G_BOX = 0x200000, G_PTS = 0x300000, G_OUT = 0x340000,
       G_NODE = 0x400000, G_BYTES = 0x500000 };

static uint8_t *guest, *host;          /* lifted side, native side */
#define GP(base, a) ((void *)((base) + (a)))

static uint32_t call_lifted(void (*fn)(void), int nargs, const uint32_t *args)
{
    g_esp = STACK_TOP;
    for (int i = nargs - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = args[i]; }
    g_esp -= 4; MEM32(g_esp) = 0xDEAD0000u;      /* return address */
    fn();
    return g_eax;
}

static void fill(uint8_t *m)
{
    srand(1234);
    SimParams *s = GP(m, G_PARAMS);
    *s = (SimParams){ 0.0f, -9.81f, 0.0f, 1.0f / 60.0f, 0.0f, 0.6f };
    Particle *p = GP(m, G_PART);
    for (int i = 0; i < N; i++) {
        p[i].pos = (V3){ rand() % 100 - 50.0f, rand() % 50 + 1.0f, rand() % 100 - 50.0f };
        p[i].vel = (V3){ (rand() % 200 - 100) / 10.0f, (rand() % 200) / 10.0f, (rand() % 200 - 100) / 10.0f };
        p[i].life = (i % 7) ? 1e6f : -1.0f;
        p[i].flags = 0;
    }
    Box *b = GP(m, G_BOX);
    for (int i = 0; i < N; i++)
        for (int k = 0; k < 3; k++) {
            b[i].min[k] = rand() % 1000 - 500.0f;
            b[i].max[k] = b[i].min[k] + rand() % 100;
        }
    Box *q = GP(m, G_QUERY);
    for (int k = 0; k < 3; k++) { q->min[k] = -200.0f; q->max[k] = 200.0f; }
    float *mat = GP(m, G_MAT);
    for (int i = 0; i < 16; i++) mat[i] = (i % 5 == 0) ? 1.0f : (i * 0.25f - 1.0f);
    V3 *pts = GP(m, G_PTS);
    for (int i = 0; i < N; i++) pts[i] = (V3){ rand() % 100 * 0.5f, rand() % 100 * 0.25f, rand() % 100 * 0.125f };
    Node *nd = GP(m, G_NODE);
    int perm[N];
    for (int i = 0; i < N; i++) perm[i] = i;
    for (int i = N - 1; i > 0; i--) { int j = rand() % (i + 1), t = perm[i]; perm[i] = perm[j]; perm[j] = t; }
    for (int i = 0; i < N; i++) {
        nd[perm[i]].next = (i + 1 < N) ? perm[i + 1] : -1;
        nd[perm[i]].value = rand();
        nd[perm[i]].kind = rand();
    }
    *(int *)GP(m, G_NODE - 16) = perm[0];      /* head */
    uint8_t *bytes = GP(m, G_BYTES);
    for (int i = 0; i < NBYTES; i++) bytes[i] = (uint8_t)rand();
}

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

/* ---- one entry per kernel: run native or lifted once on its memory ---- */
static uint32_t run_native(int k)
{
    uint8_t *m = host;
    switch (k) {
    case 0: return particles_update(GP(m, G_PART), N, GP(m, G_PARAMS));
    case 1: return boxes_overlap_count(GP(m, G_BOX), N, GP(m, G_QUERY));
    case 2: transform_points(GP(m, G_MAT), GP(m, G_PTS), GP(m, G_OUT), N); return 0;
    case 3: return list_walk(GP(m, G_NODE), *(int *)GP(m, G_NODE - 16));
    default: return hash_bytes(GP(m, G_BYTES), NBYTES);
    }
}

static void (*const lifted_x87[5])(void) = { lx87_particles_update, lx87_boxes_overlap_count,
    lx87_transform_points, lx87_list_walk, lx87_hash_bytes };
static void (*const lifted_sse[5])(void) = { lsse_particles_update, lsse_boxes_overlap_count,
    lsse_transform_points, lsse_list_walk, lsse_hash_bytes };

static uint32_t run_lifted(void (*const *tab)(void), int k)
{
    uint32_t a[4];
    g_fp_top = 0;
    switch (k) {
    case 0: a[0] = G_PART; a[1] = N; a[2] = G_PARAMS; return call_lifted(tab[0], 3, a);
    case 1: a[0] = G_BOX; a[1] = N; a[2] = G_QUERY; return call_lifted(tab[1], 3, a);
    case 2: a[0] = G_MAT; a[1] = G_PTS; a[2] = G_OUT; a[3] = N; call_lifted(tab[2], 4, a); return 0;
    case 3: a[0] = G_NODE; a[1] = *(uint32_t *)GP(guest, G_NODE - 16); return call_lifted(tab[3], 2, a);
    default: a[0] = G_BYTES; a[1] = NBYTES; return call_lifted(tab[4], 2, a);
    }
}

static int compare_floats(const char *what, const float *a, const float *b, int n)
{
    for (int i = 0; i < n; i++) {
        float d = fabsf(a[i] - b[i]), s = fmaxf(1.0f, fmaxf(fabsf(a[i]), fabsf(b[i])));
        if (!(d <= 1e-5f * s)) {
            printf("  MISMATCH %s[%d]: native %.9g lifted %.9g\n", what, i, a[i], b[i]);
            return 1;
        }
    }
    return 0;
}

static const char *names[5] = { "particles_update", "boxes_overlap", "transform_points",
                                "list_walk", "hash_bytes" };

int main(int argc, char **argv)
{
    int reps = argc > 1 ? atoi(argv[1]) : 200;
    guest = aligned_alloc(4096, ARENA);
    host = aligned_alloc(4096, ARENA);
    memset(guest, 0, ARENA); memset(host, 0, ARENA);
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)guest;

    int bad = 0;
    for (int v = 0; v < 2; v++) {
        void (*const *tab)(void) = v ? lifted_sse : lifted_x87;
        fill(guest); fill(host);
        for (int k = 0; k < 5; k++) {
            uint32_t rn = run_native(k), rl = run_lifted(tab, k);
            if (rn != rl) { printf("  MISMATCH %s/%s: native %u lifted %u\n", v ? "sse" : "x87", names[k], rn, rl); bad++; }
        }
        bad += compare_floats("particles", GP(host, G_PART), GP(guest, G_PART), N * 8);
        bad += compare_floats("transform", GP(host, G_OUT), GP(guest, G_OUT), N * 4);
    }
    printf("correctness: %s (unimpl hits %d)\n", bad ? "FAIL" : "native == lifted", g_unimpl_count);

    printf("%-18s %12s %12s %12s %8s %8s\n", "kernel", "native ns", "x87 ns", "sse ns", "x87 /", "sse /");
    double gn = 0, gx = 0, gs = 0;
    for (int k = 0; k < 5; k++) {
        double best[3] = { 1e9, 1e9, 1e9 };
        for (int trial = 0; trial < 5; trial++)
            for (int side = 0; side < 3; side++) {
                fill(side ? guest : host);
                double t0 = now();
                for (int r = 0; r < reps; r++)
                    side ? run_lifted(side == 1 ? lifted_x87 : lifted_sse, k) : run_native(k);
                double t = (now() - t0) / reps;
                if (t < best[side]) best[side] = t;
            }
        printf("%-18s %12.0f %12.0f %12.0f %7.1fx %7.1fx\n", names[k], best[0] * 1e9, best[1] * 1e9,
               best[2] * 1e9, best[1] / best[0], best[2] / best[0]);
        gn += log(best[0]); gx += log(best[1]); gs += log(best[2]);
    }
    printf("%-18s %12s %12s %12s %7.1fx %7.1fx\n", "geomean", "", "", "", exp((gx - gn) / 5), exp((gs - gn) / 5));
    return bad != 0;
}
