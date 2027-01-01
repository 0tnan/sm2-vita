/* Game-like kernels used to measure the cost of x86 -> C static recompilation.
 *
 * Original code written for this benchmark. Every function is a leaf with
 * pointer arguments only: no globals, no float literals other than 0, no calls,
 * so the i386 object has no relocations and its bytes can be lifted as-is.
 * Pointers inside data are 32-bit indices, so the same data layout works for
 * the 32-bit guest and a 64-bit host. */

typedef struct { float x, y, z; } V3;
typedef struct { V3 pos, vel; float life; int flags; } Particle;   /* 32 bytes */
typedef struct { float gx, gy, gz, dt, floor_y, bounce; } SimParams;
typedef struct { float min[3], max[3]; } Box;
typedef struct { int next, value, kind, pad; } Node;

int particles_update(Particle *p, int n, const SimParams *s)
{
    int alive = 0;
    for (int i = 0; i < n; i++) {
        Particle *q = &p[i];
        if (q->life <= 0.0f)
            continue;
        q->vel.x += s->gx * s->dt;
        q->vel.y += s->gy * s->dt;
        q->vel.z += s->gz * s->dt;
        q->pos.x += q->vel.x * s->dt;
        q->pos.y += q->vel.y * s->dt;
        q->pos.z += q->vel.z * s->dt;
        if (q->pos.y < s->floor_y) {
            q->pos.y = s->floor_y;
            q->vel.y = -q->vel.y * s->bounce;
            q->flags |= 1;
        }
        q->life -= s->dt;
        alive++;
    }
    return alive;
}

int boxes_overlap_count(const Box *b, int n, const Box *q)
{
    int count = 0;
    for (int i = 0; i < n; i++) {
        if (b[i].max[0] < q->min[0] || b[i].min[0] > q->max[0]) continue;
        if (b[i].max[1] < q->min[1] || b[i].min[1] > q->max[1]) continue;
        if (b[i].max[2] < q->min[2] || b[i].min[2] > q->max[2]) continue;
        count++;
    }
    return count;
}

void transform_points(const float *m, const V3 *in, float *out, int n)
{
    for (int i = 0; i < n; i++) {
        float x = in[i].x, y = in[i].y, z = in[i].z;
        out[4 * i + 0] = m[0] * x + m[4] * y + m[8]  * z + m[12];
        out[4 * i + 1] = m[1] * x + m[5] * y + m[9]  * z + m[13];
        out[4 * i + 2] = m[2] * x + m[6] * y + m[10] * z + m[14];
        out[4 * i + 3] = m[3] * x + m[7] * y + m[11] * z + m[15];
    }
}

int list_walk(const Node *nodes, int head)
{
    int sum = 0;
    while (head >= 0) {
        const Node *nd = &nodes[head];
        if (nd->kind & 1)
            sum += nd->value;
        else
            sum ^= nd->value << 1;
        head = nd->next;
    }
    return sum;
}

unsigned hash_bytes(const unsigned char *s, int n)
{
    unsigned h = 2166136261u;
    for (int i = 0; i < n; i++)
        h = (h ^ s[i]) * 16777619u;
    return h;
}
