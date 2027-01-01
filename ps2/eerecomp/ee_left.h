/* When the program is left in the middle of its calls (end of the time slice, instruction for the emulator), and when
 * it goes on from there. To be included once, by the file that enters translated code (after ee_rt.h).
 *
 * Translated functions keep s0-s7, fp, ra and f20-f31 in local variables across their calls, and do not write in the
 * stack of the game the values that they have to give back: nobody reads them there (eesaved.py). But the emulator, or
 * another thread, needs the real thing. So on the way out each function leaves a note (struct ee_left): the values that
 * it had in these registers when it called, and where its frame has room for those of its caller. ee_unwind() then puts
 * everything where the MIPS code would have it. */
uint32_t ee_at;
int32_t ee_rest;
void __attribute__((noinline)) ee_go(uint32_t pc)
{
	ee_at = pc;
	ee_rest = ee_quota;
	ee_quota = INT32_MIN;
}

struct ee_left ee_left_first[2048], *ee_lefts = ee_left_first;
const struct ee_frame ee_no_frame = {0, 0, 0, {}};
struct ee_regs ee_given; /* what the function that ee_enter() calls has to give back */
static const uint8_t ee_left_n[10] = {16, 17, 18, 19, 20, 21, 22, 23, 30, 31};
#define EE_LEFT_N 22

EE_INLINE char* ee_left_home(ee_state* s, unsigned k)
{
	return k < 10 ? (char*)&s->gpr[ee_left_n[k]] : (char*)&s->fpr[20 + k - 10];
}

EE_INLINE void ee_left_put(char* p, const struct ee_regs* v, unsigned k)
{
	if(k < 10) *(ee_u64a*)p = v->r[k];
	else *(ee_u32a*)p = v->f[k - 10];
}

EE_INLINE void ee_left_get(struct ee_regs* v, const char* p, unsigned k)
{
	if(k < 10) v->r[k] = *(const ee_u64a*)p;
	else v->f[k - 10] = *(const ee_u32a*)p;
}

/* the function goes on from the middle: its frame has the values of its caller */
void ee_back(const struct ee_frame* d)
{
	const char* sp = ee_rb + ee_s->gpr[29].w[0] + d->size;
	const int16_t* o = d->off;
	for(uint32_t m = d->saved; m; m &= m - 1) ee_left_get(&ee_given, sp + *o++, (unsigned)__builtin_ctz(m));
}

static __attribute__((noinline)) void ee_unwind(ee_state* s)
{
	char* at[EE_LEFT_N];
	struct { char* p; unsigned k; } more[EE_LEFT_N * 2];
	unsigned n = 0;
	const char* sp = ee_rb + s->gpr[29].w[0];
	for(unsigned k = 0; k < EE_LEFT_N; k++) at[k] = ee_left_home(s, k);
	for(struct ee_left* e = ee_left_first; e < ee_lefts; e++)
	{
		const struct ee_frame* d = e->d;
		const int16_t* o = d->off;
		sp += d->size;
		for(uint32_t m = e->live | d->saved; m; m &= m - 1)
		{
			unsigned k = (unsigned)__builtin_ctz(m), i, j;
			if(e->live >> k & 1) ee_left_put(at[k], &e->v, k);
			if(!(d->both >> k & 1) || e->live >> k & 1)
			{
				for(i = j = 0; i < n; i++)
					if(more[i].k != k) more[j++] = more[i];
					else if(e->live >> k & 1) ee_left_put(more[i].p, &e->v, k);
				n = j;
			}
			if(!(d->saved >> k & 1)) continue;
			char* p = (char*)sp + *o++;
			if(d->both >> k & 1 && n < EE_LEFT_N * 2) more[n].p = p, more[n++].k = k;
			else at[k] = p;
		}
	}
	for(unsigned k = 0; k < EE_LEFT_N; k++) ee_left_put(at[k], &ee_given, k);
	for(unsigned i = 0; i < n; i++) ee_left_put(more[i].p, &ee_given, more[i].k);
	ee_lefts = ee_left_first;
}

/* f from what is in ee_state */
EE_INLINE void ee_start(ee_state* s, ee_fn f, uint32_t kind)
{
	uint32_t v[3] = {0, 0, 0}, n = 0;
	for(unsigned k = 0; k < 3; k++) if(kind & EE_ARGS << k) v[n++] = s->gpr[4 + k].w[0];
	uint32_t r = f(v[0], v[1], v[2]);
	if(ee_quota >= EE_OUT && kind & EE_GIVES) s->gpr[2].sd[0] = (int32_t)r;
}

/* Calls f, from its start (at 0) or from the middle (at: where), with everything in ee_state; everything is there
 * again afterwards. Returns the place where the program goes on; *ended: it is where f had to return */
EE_INLINE uint32_t ee_enter(ee_state* s, ee_fn f, uint32_t at, uint32_t kind, int* ended)
{
	for(unsigned k = 0; k < EE_LEFT_N; k++) ee_left_get(&ee_given, ee_left_home(s, k), k);
	if(at) ee_go(at);
	ee_start(s, f, kind);
	*ended = ee_quota >= EE_OUT;
	if(!*ended)
	{
		ee_quota = ee_rest;
		ee_unwind(s);
		return ee_at;
	}
	for(unsigned k = 0; k < EE_LEFT_N; k++) ee_left_put(ee_left_home(s, k), &ee_given, k);
	return (uint32_t)ee_given.r[9];
}

#ifdef EE_POISON
void ee_dead(ee_state* s, uint32_t g, uint32_t f, uint32_t x)
{
	for(int n = 1; n < 32; n++) if(g >> n & 1) s->gpr[n].w[0] = 0x5A5A5A51, s->gpr[n].w[1] = n == 31 ? 0 : 0x5A5A5A5A;
	for(int n = 0; n < 32; n++) if(f >> n & 1) s->fpr[n] = 0x7E123456;
	if(x & 1) s->hi[0] = s->hi[1] = 0x5A5A5A51;
	if(x & 2) s->lo[0] = s->lo[1] = 0x5A5A5A51;
	if(x & 4) s->hi1[0] = s->hi1[1] = 0x5A5A5A51;
	if(x & 8) s->lo1[0] = s->lo1[1] = 0x5A5A5A51;
	if(x & 16) s->fpacc = 0x7E123456;
	if(x & 32) s->fcsr ^= 0x800000;
}
#endif
