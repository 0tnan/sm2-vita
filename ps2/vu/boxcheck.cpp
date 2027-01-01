// boxcheck <file.pc>... : ../port/src/vu1_box.cpp (which boxes show, their corners as GS_BOX_VS has them, the registers left)
// against what the program 0298 sent, on pieces of list recorded on the Mac (SM2_PIECES=file SM2_PIECES_OF=0298).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <sys/mman.h>
#include <sys/stat.h>
#include "../port/src/vu1_box_model.h"
extern "C" void vu_hand0298(vu_state*, uint32_t*, uint32_t);
// HAND=1: the packets are those of hand0298.c instead of the recorded ones
static std::vector<std::pair<uint32, std::vector<uint32>>> g_sent;
extern "C" void vu_kick(vu_state*, uint32_t* memory, uint32_t address) { g_sent.push_back({address, std::vector<uint32>(memory + (address & 0x3FF) * 4, memory + std::min<uint32>((address & 0x3FF) + 40, 0x400) * 4)}); }

struct REGS { uint32 vf[128], acc[4], vi[16], other[16]; };
struct START { std::string name; uint32 address; const uint32 *regs, *memory; bool kick; };

int main(int argc, char** argv)
{
	uint32 pieces = 0, refused = 0, runs = 0, boxes = 0, drawn = 0, wrongDrawn = 0, hidden = 0, near = 0, stale = 0, wrongLeft = 0, wrongPrim = 0, vertices = 0, colours[4] = {}, places[4] = {}, depths = 0, sts = 0, alphas = 0, wrongClamp = 0, borderline = 0;
	double depthError = 0, stError = 0, ns = 0;
	uint64 looked = 0;
	int said = 0;
	for(int f = 1; f < argc; f++)
	{
		const int file = open(argv[f], O_RDONLY);
		struct stat info;
		fstat(file, &info);
		const auto all = static_cast<const uint8*>(mmap(nullptr, info.st_size, PROT_READ, MAP_PRIVATE, file, 0));
		const auto end = reinterpret_cast<const uint32*>(all + info.st_size);
		for(auto w = reinterpret_cast<const uint32*>(all); w + 17 < end;)
		{
			const uint32 magic = *w;
			const uint32* head = w + 1;
			w += 17;
			if(magic == 0x54524F48) continue;
			const auto data = reinterpret_cast<const uint8*>(w);
			w += head[1] * 4;
			std::vector<START> events;
			bool whole = false;
			while(w + 4100 <= end)
			{
				const uint32 kind = *w++;
				if(kind == 0x4B43494B) { events.push_back({"", w[0], nullptr, w + 1, true}), w += 1 + 4096; continue; }
				START s = {};
				if(kind == 0x52415453) s.address = w[0], s.name = reinterpret_cast<const char*>(w + 1), w += 17;
				const uint32 words = *w++;
				s.regs = w, s.memory = w + words, w += words + 4096;
				events.push_back(s);
				if(kind != 0x52415453) { whole = true; break; }
			}
			if(!whole) break;
			if(head[2] != BOX_START || events.size() < 3 || events[0].name != "auto_0018_d8207d92") continue;
			uint32 first = 1;
			while(first < events.size() && events[first].name != "0298") first++;
			if(first == events.size()) continue;
			HOST_MODEL model;
			std::vector<BOX_DATA> data20;
			std::vector<uint32> codes;
			if(!BoxModelRead(model, data, head[1] * 16, data20)) { refused++; continue; }
			pieces++;
			vu_state s = {};
			memcpy(s.vf, events[first].regs, 512);
			for(int i = 0; i < 16; i++) s.vi[i] = static_cast<int16_t>(events[first].regs[132 + i]);
			const auto memory = events[first].memory;
			const auto start = std::chrono::steady_clock::now();
			bool any = false;
			for(int k = 0; k < 20; k++) any = BoxModelLook(model, s, memory, codes);
			ns += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / 20, looked += data20.size();
			if(!any) codes.assign(model.boxes.size() / 2, 0);
			float32x4_t constants[BOX_CONSTANTS];
			BoxModelConstants(s, memory, constants);
			const auto k = reinterpret_cast<const float(*)[4]>(constants);

			// what the program did, run by run
			uint32 group = 0, inGroup = 0, run = 0;
			for(uint32 e = first; e < events.size(); e++)
			{
				if(events[e].name != "0298") continue;
				run++, runs++;
				std::vector<const uint32*> packets;
				uint32 count = 0;
				std::vector<std::pair<uint32, const uint32*>> kicks;
				static const bool hand = getenv("HAND");
				if(hand)
				{
					static uint32 work[4096];
					vu_state r = {};
					memcpy(r.vf, events[e].regs, 512), memcpy(work, events[e].memory, sizeof(work));
					for(int i = 0; i < 16; i++) r.vi[i] = static_cast<int16_t>(events[e].regs[132 + i]);
					g_sent.clear();
					vu_hand0298(&r, work, 0x298);
					for(auto& sent : g_sent) kicks.push_back({sent.first, sent.second.data()});
				}
				else for(uint32 i = e + 1; i < events.size() && events[i].kick; i++) kicks.push_back({events[i].address, events[i].memory + (events[i].address & 0x3FF) * 4});
				for(const auto& kick : kicks)
				{
					const auto packet = kick.second;
					if(kick.first == 0x39B)
					{
						count = events[e].memory[(static_cast<int16_t>(events[e].regs[134]) & 0x3FF) * 4 + 2];
						if(group == model.groups.size()) { wrongClamp++; break; }
						if(memcmp(packet + 4, &model.groups[group].clamp, 8) || packet[6] != 8) wrongClamp++;
					}
					else if(kick.first != 0x13) packets.push_back(packet);
				}
				uint32 next = 0;
				for(uint32 b = 0; b < count; b++)
				{
					const uint32 at = model.groups[group].first + inGroup++, code = codes[at / 8] >> (at % 8 * 4) & 15;
					const auto& box = data20[at];
					boxes++;
					const double dx = k[14][0] - box.x, dz = k[14][2] - box.z, dy = k[14][1] - box.y, up = std::max(dy - box.height, 0.0), down = std::max(-dy, 0.0);
					const float nearest = *reinterpret_cast<const float*>(&memory[192]);
					const double distance = dx * dx + dz * dz + up * up + down * down;
					if(distance < nearest)
					{
						hidden++;
						if(code) wrongDrawn++;
						continue;
					}
					if(next == packets.size()) { wrongDrawn++; continue; }
					const auto packet = packets[next++];
					// PRIM, the registers
					if((packet[0] & 0x7FFF) != 12 || !(packet[1] & 0x4000) || packet[1] >> 28 != 3 || (packet[2] & 0xFFF) != 0x512) wrongPrim++;
					if(f == 1 && pieces == 1 && next == 1 && run == 1) printf("tag %08x %08x %08x: PRIM %x\n", packet[0], packet[1], packet[2], packet[1] >> 15 & 0x7FF);
					const bool shows = !(packet[(3 * 2 + 3) * 4 + 3] & 0x8000);
					drawn += shows;
					if(shows != (code != 0)) { wrongDrawn++; continue; }
					if(!code) continue;
					near += code > 4;
					for(int v = 0; v < 12; v++)
					{
						const auto from = packet + (3 * v + 1) * 4;
						const auto o = BoxPoint(box, g_boxTables.corners[v], g_boxTables.sides[code], k);
						vertices++;
						int worst = 0;
						for(int a = 0; a < 3; a++) worst = std::max(worst, std::abs(static_cast<int>(from[4 + a] & 0xFF) - static_cast<int>(o.color[a])));
						colours[std::min(worst, 3)]++;
						if(v < 8 ? false : (from[7] & 0xFF) != static_cast<uint32>(o.color[3])) alphas++;
						worst = 0;
						for(int a = 0; a < 2; a++) worst = std::max(worst, std::abs(static_cast<int>(from[8 + a]) - static_cast<int>(o.place[a])));
						places[std::min(worst, 3)]++;
						if(worst > 2 && getenv("SHOW") && said++ < atoi(getenv("SHOW"))) printf("piece %u run %u box %u code %u vertex %d: %d %d %u, not %.0f %.0f %.0f; box %g %g y %d h %d w %d d %d\n", pieces, run, b, code, v, from[8], from[9], from[10], o.place[0], o.place[1], o.place[2], box.x, box.z, box.y, box.height, box.width, box.depth);
						if(((from[11] & 0x8000) != 0) != !(v & 2)) wrongDrawn++;
						const double z = from[10], error = std::fabs(z - o.place[2]) / std::max(z, 1.0);
						depthError = std::max(depthError, error), depths += error > 1e-5;
						const float st[2] = {o.stq[0] * o.stq[2], o.stq[1] * o.stq[2]};
						const float* q = reinterpret_cast<const float*>(from);
						for(int a = 0; a < 3; a++)
						{
							const double x = q[a], y = a == 2 ? (v < 8 ? o.stq[2] : 1.0) : st[a], e2 = std::fabs(x - y) / std::max(std::fabs(x), 1e-4);
							stError = std::max(stError, e2), sts += e2 > 1e-4;
						}
					}
				}
				stale += packets.size() - next;
				if(group < model.groups.size() && inGroup == model.groups[group].count) group++, inGroup = 0;
				if(e + 1 < events.size() && run == model.runs)
				{
					BoxModelLeave(model, s, codes);
					// the boxes out of sight change places too: here only those drawn do
					bool same = true;
					for(int i : {2, 3, 6, 7, 10}) same &= (s.vi[i] & 0xFFFF) == (events.back().regs[132 + i] & 0xFFFF);
					wrongLeft += !same;
				}
			}
			if(run != model.runs) wrongLeft++;
		}
	}
	printf("%u pieces (%u refused), %u runs, %u boxes: %u drawn (%u near), %u too close, %u wrongly drawn or not; %u stale boxes left out; CLAMP wrong %u, tags wrong %u, registers wrong %u\n", pieces, refused, runs, boxes, drawn, near, hidden, wrongDrawn, stale, wrongClamp, wrongPrim, wrongLeft);
	printf("%u vertices: colours off by 0/1/2/more: %u %u %u %u, places by 0/1/2/more 16ths: %u %u %u %u, depth at most %.2g (%u over 1e-5), STQ %.2g (%u over 1e-4), alpha of the top wrong %u\n", vertices, colours[0], colours[1], colours[2], colours[3], places[0], places[1], places[2], places[3], depthError, depths, stError, sts, alphas);
	printf("%.1f ns a box to choose, here\n", ns / looked);
}
