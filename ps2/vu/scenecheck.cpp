// Plays what SM2_PIECES recorded (pieces of list, with all that the programs of VU1 made of them) through
// ../port/src/vu1_scene.cpp, and compares: places, colours, textures, triangles, packets, registers.
//     ./scenecheck.sh files...
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include "../port/src/vu1_scene.cpp"

struct EVENT { char kind; uint32 address; std::string name; const uint32* regs; const uint32* mem; };
struct PIECE { const uint32* head; std::vector<EVENT> events; const uint32 *endRegs, *endMem; };
static std::vector<uint32> g_words;
static std::vector<PIECE> Load(const char* path)
{
	FILE* f = fopen(path, "rb");
	fseek(f, 0, SEEK_END), g_words.resize(ftell(f) / 4), rewind(f);
	if(fread(g_words.data(), 4, g_words.size(), f) != g_words.size()) exit(1);
	fclose(f);
	std::vector<PIECE> pieces;
	const uint32 *w = g_words.data(), *end = w + g_words.size();
	while(w < end)
	{
		if(*w == 0x54524F48) { w += 17; continue; }
		PIECE p = {w + 1};
		w += 17 + w[2] * 4;
		for(;; )
		{
			if(*w == 0x52415453)
			{
				EVENT e = {'S', w[1], reinterpret_cast<const char*>(w + 2)};
				w += 18;
				e.regs = w + 1, w += 1 + *w, e.mem = w, w += 4096;
				p.events.push_back(e);
			}
			else if(*w == 0x4B43494B) p.events.push_back({'K', w[1], "", nullptr, w + 2}), w += 2 + 4096;
			else { w++; p.endRegs = w + 1, w += 1 + *w, p.endMem = w, w += 4096; break; }
		}
		pieces.push_back(p);
	}
	return pieces;
}

enum { PROGRAMS = 10 };
static uint32 g_mem[0x1000];
static HOST_MODEL g_model;
static std::vector<SCENE_VERTEX> g_out(4096);
struct DRAWN { bool drawn; uint32 states; float k[SCENE_CONSTANTS][4]; };
static std::map<std::pair<uint32, uint32>, DRAWN> g_drawn; // pass, batch
static std::vector<uint32> g_bits[2];
static std::vector<std::vector<uint32>> g_states;
void SceneSendState(vu_state&, uint32 address)
{
	const uint32* tag = g_mem + address * 4;
	g_states.emplace_back(tag, tag + 4 + (tag[0] & 0x7FFF) * 4);
}
static uint32 g_meshes, g_sent;
static void SceneMeshSeen(uint32 count, const uint32* triangles, const float32x4_t* constants, const SCENE_VERTEX* vertices);
static std::vector<std::vector<SCENE_VERTEX>> g_parts;
SCENE_VERTEX* ScenePart(unsigned, HOST_MODEL& model, uint32 first, uint32 count)
{
	if(count > AREA) printf("PART too large: %u\n", count), exit(1);
	g_parts.emplace_back(count);
	model.parts.push_back({g_parts.back().data(), first, count, 0});
	return g_parts.back().data();
}
void SceneSendMesh(vu_state&, uint32 count, const uint32* triangles, const float32x4_t* constants, const SCENE_VERTEX* vertices)
{
	g_meshes++;
	SceneMeshSeen(count, triangles, constants, vertices);
}
static void SceneMeshSeen(uint32 count, const uint32* triangles, const float32x4_t* constants, const SCENE_VERTEX* vertices)
{
	const uint32 pass = g_drawings[0].pass;
	uint32 base = ~0u;
	for(uint32 v = 0; v < g_model.triangles.size() * 32; v += 32) if(VerticesAt(g_drawings[0], v) == vertices) base = v;
	if(base == ~0u) printf("MESH from nowhere\n"), exit(1);
	if((base & 31) || base + count > g_model.triangles.size() * 32) printf("MESH out of the model\n"), exit(1);
	for(uint32 b = 0; b < g_model.batches.size(); b++)
	{
		auto& batch = g_model.batches[b];
		bool any = false;
		for(uint32 v = batch.first; v < batch.first + batch.count; v++)
			if(v >= base && v < base + count && (triangles[(v - base) / 32] >> ((v - base) % 32) & 1)) any = true, g_bits[pass][v / 32] |= 1u << (v % 32), g_sent++;
		if(!any) continue;
		auto& d = g_drawn[{pass, b}];
		if(d.drawn) printf("drawn twice\n"), exit(1);
		d.drawn = true, d.states = g_states.size();
		memcpy(d.k, constants, sizeof(d.k));
	}
}
static std::vector<std::vector<uint32>> g_whole;
static uint32 g_cuts, g_cutPixels, g_cutBad;
void SceneSendPacket(vu_state&, const uint32* packet, uint32 quadwords)
{
	g_cuts++;
	if((packet[0] & 0x7FFF) == 3) g_whole.emplace_back(packet + 4, packet + 40);
	const uint32 n = packet[0] & 0x7FFF;
	for(uint32 i = 0; i < n; i++) for(int a = 0; a < 2; a++) if(packet[4 + i * 12 + 8 + a] > 65535) g_cutBad++;
}
static void Registers(vu_state& s, const uint32* regs)
{
	memset(&s, 0, sizeof(s));
	memcpy(s.vf, regs, 512), memcpy(&s.acc, regs + 128, 16);
	for(int i = 0; i < 16; i++) s.vi[i] = static_cast<int16>(regs[132 + i]);
}

int main(int argc, char** argv)
{
	static const char* mains[] = {"auto_03a0_a95c2586", "auto_0328_835cf1ee", "auto_0290_d9dfb08c", "auto_0308_ac560c66", "auto_1420_a8de079d", "13b0", "13b0", "auto_0308_2b867260", "auto_0380_39b74a1b", "auto_0300_8e910ab7"};
	static const char* starts[] = {"auto_0180_da7b5001", "auto_02a8_c3cd898d", "auto_00b8_e27e939f", "auto_0180_3a622f5d", "auto_11a8_8e54faaa", "auto_0368_8a67f29f", "auto_1120_cd6e4159", "auto_0288_5a0258a7", "auto_0108_a4c80fe0", "auto_0140_cd7f9c6c"};
	struct SUM { uint32 objects, notKept, left, vertices, verticesLeft, verticesNotKept, triangles, same, extra, extraOut, missing, stateBad, orderBad, regBad, meshes, kicks, fans, cutToo, parts, found, cutColor; double cutSt, px, z, color, st; std::map<std::string, int> regs; } sums[PROGRAMS] = {};
	const bool verbose = getenv("VERBOSE");
	const uint32 room = getenv("ROOM") ? atoi(getenv("ROOM")) : 4096; // less: in several parts
	if(getenv("ROOM")) g_sceneArea = room;
	__asm__ volatile("msr fpcr, %0" : : "r"(1ull << 24 | 3ull << 22)); // as on the console: no denormal numbers, toward zero
	for(int a = 1; a < argc; a++)
		for(auto& p : Load(argv[a]))
		{
			std::vector<const EVENT*> runs, kicks;
			for(auto& e : p.events) (e.kind == 'S' ? runs : kicks).push_back(&e);
			if(runs.size() < 2) continue;
			int n = 0;
			while(n < PROGRAMS && !(runs[0]->name == starts[n] && runs[1]->name == mains[n])) n++;
			if(n == PROGRAMS) continue;
			auto& sum = sums[n];
			uint32 vertices = 0;
			sum.objects++;
			vu_state start, end, s;
			Registers(start, runs[0]->regs), Registers(end, p.endRegs);
			g_parts.clear(), g_model.parts.clear();
			SceneRecordStart(0, n, g_model, start, g_out.data(), room);
			for(auto r : runs) SceneRecordRun(0, r->mem);
			const uint32 pc = g_records[0].pc;
			const bool kept = SceneRecordEnd(0, end, pc);
			vertices = g_records[0].raw.size(), sum.parts += g_model.parts.size();
			sum.vertices += vertices;
			if(!kept) { sum.notKept++, sum.verticesNotKept += vertices; if(verbose) printf("%s: not kept, good %d, %u vertices, pc %x, %zu runs of %zu\n", mains[n], g_records[0].good, vertices, pc, (size_t)g_model.runs, runs.size()); continue; }
			g_model.vertices = g_out.data();
			memcpy(g_mem, runs[0]->mem, sizeof(g_mem));
			s = start;
			g_drawn.clear(), g_states.clear(), g_whole.clear();
			for(auto& b : g_bits) b.assign(g_model.triangles.size(), 0);
			std::vector<uint32> seen;
			g_meshes = 0;
			if(!SceneDraw(0, n, s, g_mem, g_model, seen)) { sum.left++, sum.verticesLeft += vertices; continue; }
			sum.meshes += g_meshes;
			// the packets
			uint32 states = 0, turn = 0;
			std::map<uint32, uint32> times;
			for(auto k : kicks)
			{
				const uint32* tag = k->mem + k->address * 4;
				if(!(tag[0] & 0x7FFF)) continue;
				if(k->address >= PACKET)
				{
					if((tag[1] >> 14 & 1)) { sum.fans++; continue; } // a polygon that was cut
					if(states >= g_states.size() || memcmp(g_states[states].data(), tag, g_states[states].size() * 4) || g_states[states].size() != 4 + (tag[0] & 0x7FFF) * 4) { sum.stateBad++; if(verbose && states < g_states.size()) for(size_t i = 0; i < g_states[states].size(); i++) if(g_states[states][i] != tag[i]) printf("%s: state %u word %zu: %08x, not %08x\n", mains[n], states, i, g_states[states][i], tag[i]); }
					states++;
					continue;
				}
				sum.kicks++;
				if(turn >= g_model.order.size()) { sum.orderBad++; continue; }
				const uint32 number = g_model.order[turn++], pass = times[number]++;
				const auto& batch = g_model.batches[number];
				const auto vertex = [pass](uint32 v) { auto& d = g_drawings[0]; const uint32 old = d.pass; d.pass = pass; const auto at = VerticesAt(d, v); d.pass = old; return *at; };
				if((tag[0] & 0x7FFF) != batch.count) { sum.orderBad++; continue; }
				auto found = g_drawn.find({pass, number});
				if(found != g_drawn.end() && found->second.states != states) sum.orderBad++;
				for(uint32 i = 2; i < batch.count; i++)
				{
					const uint32 v = batch.first + i;
					const bool ours = g_bits[pass][v / 32] >> (v % 32) & 1, theirs = !(tag[4 + i * 12 + 11] & 0x8000);
					sum.triangles += ours || theirs;
					if(ours && theirs)
					{
						sum.same++;
						for(uint32 j = i - 2; j <= i; j++)
						{
							const auto o = ScenePoint(vertex(batch.first + j), found->second.k);
							const uint32* q = tag + 4 + j * 12;
							float stq[3];
							memcpy(stq, q, 12);
							for(int c = 0; c < 2; c++) sum.px = std::max(sum.px, std::fabs(o.place[c] - static_cast<int32>(q[8 + c])) / 16.0), sum.st = std::max(sum.st, (double)std::fabs(o.stq[c] - stq[c] / stq[2]));
							sum.z = std::max(sum.z, std::fabs((double)o.place[2] - static_cast<int32>(q[10])) / 16);
							for(int c = 0; c < 4; c++) { const double e = std::fabs(o.color[c] - (double)(q[4 + c] & 0xFF)); if(e > 1 && verbose) printf("%s: colour %d of %u: %f, not %u\n", mains[n], c, v, o.color[c], q[4 + c]); sum.color = std::max(sum.color, e); }
						}
					}
					else if(ours)
					{
						sum.extra++;
						// can it be seen?
						float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
						for(uint32 j = i - 2; j <= i; j++) { const auto o = ScenePoint(vertex(batch.first + j), found->second.k); for(int c = 0; c < 2; c++) lo[c] = std::min(lo[c], o.place[c] / 16), hi[c] = std::max(hi[c], o.place[c] / 16); }
						const auto x = ScenePoint(vertex(v - 2), found->second.k), y = ScenePoint(vertex(v - 1), found->second.k), z = ScenePoint(vertex(v), found->second.k);
						const float area = (y.place[0] - x.place[0]) * (z.place[1] - x.place[1]) - (y.place[1] - x.place[1]) * (z.place[0] - x.place[0]);
						if(std::fabs(area) < 256 || hi[0] < 1792 || lo[0] > 2304 || hi[1] < 1824 || lo[1] > 2272) sum.extraOut++;
					}
					else if(theirs)
					{
						int32 x[3], y[3];
						for(int j = 0; j < 3; j++) x[j] = tag[4 + (i - 2 + j) * 12 + 8], y[j] = tag[4 + (i - 2 + j) * 12 + 9];
						if(std::llabs((int64)(x[1] - x[0]) * (y[2] - y[0]) - (int64)(y[1] - y[0]) * (x[2] - x[0])) >= 256)
						{
							bool cut = false;
							for(uint32 c = 0; c < g_drawings[0].cuts; c++) cut |= g_drawings[0].cut[c] == v;
							const auto o = ScenePoint(vertex(v), g_drawn.begin()->second.k);
							if(cut)
							{
								sum.cutToo++;
								for(auto& w : g_whole) // the same three places: the rest has to be the same too
								{
									bool same = true;
									for(int j = 0; j < 9; j++) same &= w[j / 3 * 12 + 8 + j % 3] == tag[4 + (i - 2 + j / 3) * 12 + 8 + j % 3];
									if(!same) continue;
									sum.found++;
									for(int j = 0; j < 9; j++) { float x, y; memcpy(&x, &w[j / 3 * 12 + j % 3], 4), memcpy(&y, &tag[4 + (i - 2 + j / 3) * 12 + j % 3], 4); sum.cutSt = std::max(sum.cutSt, std::fabs(x - y) / std::max(1e-9, (double)std::fabs(y))); }
									for(int j = 0; j < 12; j++) if(w[j / 4 * 12 + 4 + j % 4] != (tag[4 + (i - 2 + j / 4) * 12 + 4 + j % 4] & 0xFF)) sum.cutColor++;
									break;
								}
							} else { sum.missing++; if(verbose) printf("%s: missing %u of pass %u: x %d %d %d y %d %d %d, z %d w %08x %f\n", mains[n], v, pass, x[0] / 16, x[1] / 16, x[2] / 16, y[0] / 16, y[1] / 16, y[2] / 16, tag[4 + i * 12 + 10], tag[4 + i * 12 + 11], o.w); }
						}
					}
				}
			}
			if(states != g_states.size()) sum.stateBad++;
			// the registers
			for(int r = 1; r < 16; r++) if(s.vi[r] != end.vi[r]) sum.regBad++, sum.regs["vi" + std::to_string(r)]++;
			for(int r = 1; r < 32; r++) if(memcmp(&s.vf[r], &end.vf[r], 16)) sum.regBad++, sum.regs["vf" + std::to_string(r)]++;
			for(auto& l : g_model.left) sum.regs["(left vf" + std::to_string(l.reg) + ")"]++;
		}
	printf("polygons that were cut: %u, bad %u\n", g_cuts, g_cutBad);
	for(int n = 0; n < PROGRAMS; n++)
	{
		auto& t = sums[n];
		if(!t.objects) continue;
		printf("%s from %s: %u objects, %u not kept, %u left to the program; %u vertices: %.1f %% not kept, %.1f %% left\n", mains[n], starts[n], t.objects, t.notKept, t.left, t.vertices, 100.0 * t.verticesNotKept / t.vertices, 100.0 * t.verticesLeft / t.vertices);
		printf("   most: %.3f px, z %.2f, colour %.0f, texture %.6f | triangles %u: same %u, more %u (%u out of the screen), missing %u | packets wrong %u, order %u, registers %u | %u batches in %u meshes, %u polygons cut by the program, %u parts | apart %u, %u of them at the same place: texture %.7f, colours wrong %u\n", t.px, t.z, t.color, t.st, t.triangles, t.same, t.extra, t.extraOut, t.missing, t.stateBad, t.orderBad, t.regBad, t.kicks, t.meshes, t.fans, t.parts, t.cutToo, t.found, t.cutSt, t.cutColor);
		if(verbose) { printf("  "); for(auto& r : t.regs) printf(" %s:%d", r.first.c_str(), r.second); puts(""); }
	}
}
