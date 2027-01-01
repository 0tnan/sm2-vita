// Plays what SM2_PIECES recorded of the people in the streets through ../port/src/vu1_people.cpp, and compares what the program of
// the GPU will make of each vertex with what the program of VU1 sent: places, colours, textures, triangles; and what
// PeopleAreInside says.       ./peoplegpu.sh files...
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include "../port/src/vu1_people.cpp"
struct REGS { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; };
static void Load(vu_state* s, const REGS* r)
{
	memset(static_cast<void*>(s), 0, sizeof(*s));
	memcpy(s->vf, r->vf, sizeof(r->vf)); memcpy(&s->acc, r->acc, 16); memcpy(s->vi, r->vi, 64);
	s->clip = r->clip;
}
int main(int n, char** args)
{
	static std::vector<SCENE_VERTEX> out(8192);
	uint32 pieces = 0, kept = 0, inside = 0, batches = 0, vertices = 0, triangles = 0, wrongTriangles = 0, wrongInside = 0, byPlace[3] = {}, byColor[3] = {}, z1 = 0;
	double worstSt = 0, worstQ = 0;
	std::map<std::string, uint32> refused;
	for(int a = 1; a < n; a++)
	{
		FILE* f = fopen(args[a], "rb");
		std::vector<uint32> words;
		fseek(f, 0, SEEK_END), words.resize(ftell(f) / 4), rewind(f);
		if(fread(words.data(), 4, words.size(), f) != words.size()) return 1;
		fclose(f);
		const uint32 *w = words.data(), *end = w + words.size();
		while(w < end)
		{
			if(*w == 0x54524F48) { w += 17; continue; }
			w += 17 + w[2] * 4;
			HOST_MODEL model;
			vu_state first, s;
			const uint32* firstMemory = nullptr;
			struct SENT { uint32 from, count, base; const uint32* memory; };
			std::vector<SENT> sent;
			bool people = false, good = false;
			uint32 before = 0, base = 0, count = 0;
			for(;;)
			{
				if(*w == 0x52415453)
				{
					const uint32 entry = w[1];
					const std::string name = reinterpret_cast<const char*>(w + 2);
					w += 18;
					auto regs = reinterpret_cast<const REGS*>(w + 1);
					w += 1 + *w;
					Load(&s, regs);
					if(name.rfind("auto_1720", 0) == 0) people = good = true, first = s, firstMemory = w, model = HOST_MODEL(), PeopleRecordStart(0, model, out.data(), out.size());
					else if(name.rfind("auto_17a0", 0)) good = false;
					before = model.count;
					if(people && good) good = PeopleRecordRun(0, s, w, entry);
					count = model.count - before;
					base = (entry == PEOPLE_START) ? w[0] : Word(s.vf[20], 0) & 0xFFFF;
					w += 4096;
				}
				else if(*w == 0x4B43494B)
				{
					if(count && w[1] == base) sent.push_back({before, count, base, w + 2}), count = 0;
					w += 2 + 4096;
				}
				else { w++; w += 1 + *w, w += 4096; break; }
			}
			if(!people) continue;
			pieces++;
			if(!good || !PeopleRecordEnd(0)) { printf("not kept: %u batches of %u, %u vertices\n", g_records[0].batches, g_records[0].wanted, model.count); continue; }
			kept++;
			z1 += (firstMemory[57 * 4 + 2] != 0);
			const bool in = PeopleAreInside(model, first, firstMemory);
			inside += in;
			float32x4_t k[SCENE_CONSTANTS];
			PeopleConstants(first, k);
			for(const auto& p : sent)
			{
				batches++, vertices += p.count;
				for(uint32 i = 0; i < p.count; i++)
				{
					const auto o = PeoplePoint(out[p.from + i], reinterpret_cast<const float(*)[4]>(k), reinterpret_cast<const float(*)[4]>(firstMemory + PEOPLE_BONE * 4));
					auto to = reinterpret_cast<const int32*>(p.memory + (p.base + 1 + i * 3) * 4);
					const float* st = reinterpret_cast<const float*>(to);
					uint32 far = 0, color = 0;
					for(int c = 0; c < 3; c++) far = std::max<uint32>(far, std::abs(static_cast<int32>(o.place[c]) - to[8 + c]) >> (c == 2 ? 4 : 0));
					for(int c = 0; c < 4; c++) color = std::max<uint32>(color, std::abs(static_cast<int32>(o.color[c]) - to[4 + c]));
					byPlace[std::min<uint32>(far, 2)]++, byColor[std::min<uint32>(color, 2)]++;
					if((far > 1 || color > 1) && wrongTriangles + byPlace[2] + byColor[2] < 6) printf("vertex %u: %g %g %g, not %d %d %d; colour %g %g %g %g, not %d %d %d %d\n", i, o.place[0], o.place[1], o.place[2], to[8], to[9], to[10], o.color[0], o.color[1], o.color[2], o.color[3], to[4], to[5], to[6], to[7]);
					for(int c = 0; c < 2; c++) worstSt = std::max<double>(worstSt, std::fabs(o.stq[c] * o.stq[2] / st[2] * 1.0 - st[c] / st[2]));
					worstQ = std::max<double>(worstQ, std::fabs(o.stq[2] / st[2] - 1));
					const bool drawn = model.triangles[(p.from + i) / 32] >> ((p.from + i) % 32) & 1, there = i >= 2 && !(to[11] & 0x8000);
					triangles += there;
					if(in) wrongTriangles += drawn != there;
					if(in && (to[11] & 0xFFFF8008) == 0xFFFF8008) wrongInside++;
				}
			}
		}
	}
	printf("%u pieces, %u kept (%u with the flag to cut), %u all inside; %u batches, %u vertices, %u triangles (%u wrong), %u out but said inside\n", pieces, kept, z1, inside, batches, vertices, triangles, wrongTriangles, wrongInside);
	printf("places: same %u, 1 off %u, more %u; colours: same %u, 1 off %u, more %u; ST off by %g at most, q by %g\n", byPlace[0], byPlace[1], byPlace[2], byColor[0], byColor[1], byColor[2], worstSt, worstQ);
}
