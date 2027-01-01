/* The webs of the game are ropes of a few points. To know which walls a web touches, the game asks for all the scenery in
 * the sphere around the whole web (3D0948), then tries each point against all of it (3D1B10), but it only wants what is
 * within 10 cm of the point. Here, when the sphere is large: for each point, the scenery right around it, then the game's
 * own test. The walls further away could not have answered anything. In the generated file of 3C2204 (ee2c.py: CALLS). */
__attribute__((weak)) float ee_webs_far = 12.0f;   /* m: with a smaller sphere, the game's own way */
__attribute__((weak)) float ee_webs_least = 0.0f;  /* tests: every sphere is at least that large */
__attribute__((weak)) int ee_webs_check = 0;       /* tests: the game's own way as well, and both compared. 2: and only its time is counted, as if nothing had changed */
__attribute__((weak)) uint32_t ee_webs_count[6];   /* points tried, those that touch, differences, left on the way, webs that found the reserves low, the longest list */
__attribute__((weak)) uint32_t ee_webs_flags;      /* not static: a function that was left goes on in another file (ee2c.py, split) */
__attribute__((weak)) int ee_webs_on;

__attribute__((weak)) uint32_t ee_webs_where[4];   /* the first time that something left: in the search (1) or the test (2), where */

/* The cells of the lists come from a reserve of the game, by blocks of 128: {-, first free}, and each cell starts with the
 * next one. Once empty, the search asks the system for memory, which leaves the translated code: not something to do in the
 * middle of a point. What is right around one takes a few cells */
static int ee_web_cells(void)
{
	int n = 0;
	for(uint32_t a = ee_hlw(EE_R(0x005E402Cu)); a && a < EE_RAM_END && n < 64; a = ee_hlw(EE_R(0) + a)) n++;
	return n == 64;
}

static uint32_t ee_web_search(uint32_t flags)
{
	float r = ee_f(ee_s->fpr[12]);
	if(r < ee_webs_least) r = ee_webs_least, ee_s->fpr[12] = ee_b(r);
	ee_webs_on = !(r < ee_webs_far); /* and not >=: what is no number is a web gone very far */
	if(ee_webs_on && !ee_web_cells()) ee_webs_on = 0, ee_webs_count[4]++;
	ee_webs_flags = flags;
	return ee_webs_on && !ee_webs_check ? 0 : f_003D0948(flags);
}

/* list: of the game, only to compare. a3 (where the normal goes) and f12 (how near) are in the state */
static uint32_t ee_web_contact(uint32_t list, uint32_t point, uint32_t place)
{
	if(ee_webs_on && ee_webs_check && !ee_web_cells()) ee_webs_on = 0, ee_webs_count[4]++; /* the game's list has taken them */
	if(!ee_webs_on) return f_003D1B10(list, point, place);
	const int32_t plenty = 0x10000000, left = ee_quota; /* no end of slice in here: nobody could come back to the middle of this */
	const uint32_t normal = ee_s->gpr[7].w[0], near = ee_s->fpr[12];
	char* mine = ee_hsp(ee_s->gpr[29].w[0]) + 208;      /* where the game keeps its list: 3D0DB0 gives back what is there */
	uint32_t v = 0, found;
	int32_t own = 0;
	ee_quota = plenty;
	ee_s->gpr[4].sd[0] = (int32_t)point;
	ee_s->fpr[12] = ee_b(ee_f(near) + 0.4f);
	found = f_003D0948(ee_webs_flags);
	if(ee_quota < EE_OUT && !ee_webs_where[0]) ee_webs_where[0] = 1, ee_webs_where[1] = ee_at, ee_webs_where[2] = ee_rest, ee_webs_where[3] = left;
	if(found)
	{
		uint32_t n = 0;
		for(uint32_t c = found; ee_webs_check && c && n < 1000; c = ee_hlw(EE_R(0) + c)) n++;
		if(n > ee_webs_count[5]) ee_webs_count[5] = n;
		ee_s->gpr[7].sd[0] = (int32_t)normal, ee_s->fpr[12] = near;
		ee_s->gpr[16].sd[0] = (int32_t)point; /* its code looks up s0 before it has a use for it: an address, as in the game */
		v = f_003D1B10(found, point, place);
		if(ee_quota < EE_OUT && !ee_webs_where[0]) ee_webs_where[0] = 2, ee_webs_where[1] = ee_at, ee_webs_where[2] = ee_rest, ee_webs_where[3] = left;
		ee_hsw(mine, found);
		f_003D0DB0(ee_s->gpr[29].w[0] + 208);
		ee_hsw(mine, list);
	}
	if(ee_webs_check)
	{
		ee_s->gpr[16].sd[0] = (int32_t)point;
		uint32_t a[6], b[6];
		memcpy(a, ee_hsp(place), 12), memcpy(a + 3, ee_hsp(normal), 12);
		ee_s->gpr[7].sd[0] = (int32_t)normal, ee_s->fpr[12] = near;
		own = ee_quota;
		const uint32_t w = f_003D1B10(list, point, place);
		own -= ee_quota;
		memcpy(b, ee_hsp(place), 12), memcpy(b + 3, ee_hsp(normal), 12);
		if(!v != !w || (v && memcmp(a, b, 24))) ee_webs_count[2]++;
		v = w;
	}
	ee_webs_count[0]++, ee_webs_count[1] += v != 0;
	if(__builtin_expect(ee_quota < EE_OUT, 0)) ee_webs_count[3]++;
	else ee_quota = left - (ee_webs_check == 2 ? own : plenty - ee_quota);
	return v;
}
