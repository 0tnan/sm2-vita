// Plays what SM2_PIECES recorded of the buildings (program 0000a) through ../port/src/vu1_building.cpp, and compares what the
// programs of the GPU will make of each quad with what the program of VU1 sends: places, colours, textures, registers, and which
// faces show.       ./buildinggpu.sh files...
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#define VU_HOST_KICK record_kick
#include "../port/src/vu1_building.cpp"
extern "C" void vu_hand0000a(vu_state*, uint32_t*, uint32_t);
struct REGS { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; };
struct QUAD { int32 word[4][12]; std::vector<uint32> state; };
static std::vector<QUAD> g_sent;
static std::vector<uint32> g_state, g_registers; // the last registers of the textures; all of the others in order
extern "C" void record_kick(vu_state*, uint32_t* memory, uint32_t address)
{
	const uint32* tag = memory + (address & 0x3FF) * 4;
	if((tag[0] & 0xFFFF) == 0x8000) return;
	if((tag[0] & 0xFFFF) == 0x8004 && (tag[2] & 0xFFF) == 0x512)
	{
		QUAD q;
		memcpy(q.word, tag + 4, sizeof(q.word));
		if(!memcmp(q.word[0] + 8, q.word[3] + 8, 8) && !memcmp(q.word[1] + 8, q.word[2] + 8, 8)) return; // no height
		q.state = g_state;
		g_sent.push_back(q);
		return;
	}
	const uint32 count = tag[0] & 0x7FFF;
	if(count == 4 && tag[6] == 6)
	{
		g_state.assign(tag + 4, tag + 4 + 16);
		for(int i = 0; i < 4; i++) g_state[i * 4 + 3] = 0; //not read by the GS
	}
	else if(count == 3) g_state.push_back(tag[4]); // the clipper's: not expected here
	else for(uint32 i = 0; i < count; i++) for(int k = 0; k < 3; k++) g_registers.push_back(tag[4 + i * 4 + k]);
}
int main(int n, char** args)
{
	uint32 runs = 0, refused = 0, near = 0, away = 0, quads = 0, missing = 0, extra = 0, cut = 0, registers = 0, textures = 0, height = 0, byPlace[3] = {}, byColor[3] = {}, byDepth[3] = {}, most = 0, all = 0, parts = 0;
	double worstSt = 0, worstQ = 0;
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
			for(;;)
			{
				if(*w == 0x52415453)
				{
					const std::string name = reinterpret_cast<const char*>(w + 2);
					w += 18;
					auto r = reinterpret_cast<const REGS*>(w + 1);
					w += 1 + *w;
					const uint32* memory = w;
					w += 4096;
					if(name != "0000a") continue;
					runs++;
					vu_state s;
					memset(static_cast<void*>(&s), 0, sizeof(s));
					memcpy(s.vf, r->vf, sizeof(r->vf)), memcpy(&s.acc, r->acc, 16), memcpy(s.vi, r->vi, 64), s.clip = r->clip;
					static uint32 after[4096];
					memcpy(after, memory, sizeof(after));
					g_sent.clear(), g_state.clear(), g_registers.clear();
					vu_hand0000a(&s, after, 0);
					BUILDING b;
					static std::vector<BUILDING_VERTEX> out;
					if(!BuildingKey(memory, b.key, b.words) || !BuildingRead(memory, b, out)) { if(refused++ < 5) printf("run %u refused: height %g flags %X bases %u bands %u sections %u %u %u %u axes %g %g\n", runs, Floats(memory, 47)[0], memory[189], memory[190], memory[191], memory[192], memory[193], memory[194], memory[195], Floats(memory, 43)[3], Floats(memory, 44)[3]); continue; }
					all += b.quads, most = std::max(most, b.quads), parts += b.parts;
					const auto view = BuildingLook(memory, b);
					if(view.near) { near++; continue; }
					if(view.away) { away++; extra += !g_sent.empty(); if(!g_sent.empty()) printf("run %u: said away, %zu quads\n", runs, g_sent.size()); continue; }
					float32x4_t k[2][SCENE_CONSTANTS];
					BuildingConstants(memory, k[0]), MirrorConstants(memory, k[1]);
					uint32 packet[40];
					// the registers
					std::vector<uint32> mine;
					const uint32 first = BuildingFirstPacket(memory, packet);
					for(uint32 i = 1; i < first; i++) for(int c = 0; c < 3; c++) mine.push_back(packet[i * 4 + c]);
					BuildingLastPacket(memory, packet);
					for(int c = 0; c < 3; c++) mine.push_back(packet[4 + c]);
					registers += mine != g_registers;
					// each quad that was sent has to be one of mine, with the same texture; the order within a texture does not matter
					std::vector<char> found(g_sent.size());
					for(uint32 p = 0; p < b.parts; p++)
					{
						const auto& part = b.part[p];
						BuildingTexturePacket(memory, part.texture, packet);
						const uint32 hidden = view.hidden | (part.base ? memory[HIDDEN * 4 + 1] & 15 : 0);
						for(uint32 q = part.first; q < part.first + part.count; q++)
						{
							if(hidden >> b.faces[q] & 1) continue;
							quads++;
							SCENE_POINT o[4];
							for(int i = 0; i < 4; i++)
							{
								static const int order[4] = {1, 2, 0, 3}; // of the strip, in the fan
								const auto kk = reinterpret_cast<const float(*)[4]>(k[part.mirror]);
								o[order[i]] = part.mirror ? MirrorPoint(out[q * 4 + i], kk) : BuildingPoint(out[q * 4 + i], kk);
							}
							int best = -1;
							uint32 bestFar = 1000;
							for(uint32 g = 0; g < g_sent.size(); g++)
							{
								if(found[g] || g_sent[g].state.size() != 16 || memcmp(g_sent[g].state.data(), packet + 4, 64)) continue;
								uint32 far = 0;
								for(int i = 0; i < 4; i++) for(int c = 0; c < 2; c++) far = std::max<uint32>(far, std::abs(static_cast<int32>(o[i].place[c]) - g_sent[g].word[i][8 + c]));
								if(far < bestFar) bestFar = far, best = g;
							}
							// not sent: all of it out on one side, or cut
							int sides = 15;
							bool wide = false;
							for(int i = 0; i < 4; i++)
							{
								const float x = o[i].place[0] / 16 - 2048, y = o[i].place[1] / 16 - 2048;
								sides &= (x > 255.9f) | (x < -255.9f) << 1 | (y > 347.3f) << 2 | (y < -347.3f) << 3;
								wide |= std::fabs(x) > 1023 || std::fabs(y) > 1389;
							}
							if(best < 0 || bestFar > 8)
							{
								if(!sides && !wide) { if(missing++ < 6) printf("run %u: quad %u of part %u (texture %u, face %u) was not sent, nearest %u: %g %g, %g %g, %g %g, %g %g\n", runs, q - part.first, p, part.texture, b.faces[q], bestFar, o[0].place[0] / 16, o[0].place[1] / 16, o[1].place[0] / 16, o[1].place[1] / 16, o[2].place[0] / 16, o[2].place[1] / 16, o[3].place[0] / 16, o[3].place[1] / 16); }
								else cut += wide && !sides;
								continue;
							}
							found[best] = 1;
							for(int i = 0; i < 4; i++)
							{
								const int32* to = g_sent[best].word[i];
								const float* st = reinterpret_cast<const float*>(to);
								uint32 far = 0, color = 0, deep = std::abs(static_cast<int32>(o[i].place[2]) - to[10]) >> 4;
								for(int c = 0; c < 2; c++) far = std::max<uint32>(far, std::abs(static_cast<int32>(o[i].place[c]) - to[8 + c]));
								for(int c = 0; c < 4; c++) color = std::max<uint32>(color, std::abs(static_cast<int32>(o[i].color[c]) - to[4 + c]));
								byPlace[std::min<uint32>(far, 2)]++, byColor[std::min<uint32>(color, 2)]++, byDepth[std::min<uint32>(deep, 2)]++;
								if((far > 1 || color > 1 || deep > 1) && byPlace[2] + byColor[2] + byDepth[2] < 8) printf("run %u part %u vertex %d: %g %g %g, not %d %d %d; colour %g %g %g %g, not %d %d %d %d\n", runs, p, i, o[i].place[0], o[i].place[1], o[i].place[2], to[8], to[9], to[10], o[i].color[0], o[i].color[1], o[i].color[2], o[i].color[3], to[4], to[5], to[6], to[7]);
								for(int c = 0; c < 2; c++) if(std::fabs(o[i].stq[c] - st[c] / st[2]) > 1e-3) { static int said = 0; if(said++ < 8) printf("run %u part %u texture %u quad %u face %u vertex %d: ST %g %g, not %g %g; y %g\n", runs, p, part.texture, q - part.first, b.faces[q], i, o[i].stq[0], o[i].stq[1], st[0] / st[2], st[1] / st[2], out[q * 4].place[1]); }
								for(int c = 0; c < 2; c++) worstSt = std::max<double>(worstSt, std::fabs(o[i].stq[c] - st[c] / st[2]));
								worstQ = std::max<double>(worstQ, std::fabs(o[i].stq[2] / st[2] - 1));
							}
						}
					}
					for(uint32 g = 0; g < g_sent.size(); g++) if(!found[g] && g_sent[g].state.size() == 16) { if(extra++ < 6) printf("run %u: a quad was sent and is not here: %d %d colour %d\n", runs, g_sent[g].word[0][8] / 16, g_sent[g].word[0][9] / 16, g_sent[g].word[0][4]); }
					float mine47 = Floats(memory, NUMBERS)[0];
					if((memory[NUMBERS * 4 + 1] & ROOF) && (memory[TALLER * 4 + 1] & 0x80)) mine47 -= 1;
					height += memcmp(&mine47, after + NUMBERS * 4, 4) != 0;
				}
				else if(*w == 0x4B43494B) w += 2 + 4096;
				else { w++; w += 1 + *w, w += 4096; break; }
			}
		}
	}
	printf("%u runs: %u not as expected, %u near, %u away; %.1f quads each (%u at most) in %.1f parts\n", runs, refused, near, away, 1.0 * all / runs, most, 1.0 * parts / runs);
	printf("%u quads that show: %u not sent by the program, %u sent and not here, %u that it cuts; other registers wrong %u, height %u\n", quads, missing, extra, cut, registers, height);
	printf("places: same %u, 1 off %u, more %u; colours: same %u, 1 off %u, more %u; depths: same %u, 1 off %u, more %u; ST off by %g at most, q by %g\n", byPlace[0], byPlace[1], byPlace[2], byColor[0], byColor[1], byColor[2], byDepth[0], byDepth[1], byDepth[2], worstSt, worstQ);
}
