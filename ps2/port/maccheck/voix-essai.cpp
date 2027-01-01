// voix-essai <european.iso> <american.iso> <voix-anglaises.bin> : the disc as the game sees it with the English voices
// (src/languages.cpp) against the American SOUNDS.PAK, every byte; and the files that have to be refused
#include "../src/languages.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
struct IMAGE
{
	const uint8_t* p; uint64_t n;
	IMAGE(const char* path) { int f = open(path, O_RDONLY); struct stat s; fstat(f, &s); n = s.st_size; p = static_cast<uint8_t*>(mmap(nullptr, n, PROT_READ, MAP_SHARED, f, 0)); }
	READER Reader(uint64_t most = ~0ull) const { return [this, most](uint64_t at, void* out, uint32_t l) { return at + l <= std::min(n, most) && (memcpy(out, p + at, l), true); }; }
};
int main(int, char** v)
{
	IMAGE eu(v[1]), us(v[2]), bin(v[3]);
	uint64_t at, size, ua, un; int bad = 0;
	if(!FindOnDisc(eu.Reader(), "SOUNDS.PAK", at, size) || !FindOnDisc(us.Reader(), "SOUNDS.PAK", ua, un)) return puts("no SOUNDS.PAK"), 1;
	printf("the disc of the game: %d %d, the other: %d %d (1 0 and 0 1 wanted)\n", FindOnDisc(eu.Reader(), "SLES_523.72", at, size), FindOnDisc(eu.Reader(), "SLUS_207.76", at, size), FindOnDisc(us.Reader(), "SLES_523.72", at, size), FindOnDisc(us.Reader(), "SLUS_207.76", at, size));
	FindOnDisc(eu.Reader(), "SOUNDS.PAK", at, size);
	for(auto other : {&bin, &us})
	{
		std::string why;
		auto pieces = EnglishVoices(eu.Reader(), other->Reader(), other->n, why);
		uint64_t pos = at, different = 0, apart = 0;
		for(auto& p : pieces)
		{
			if(p.start != pos || p.start % 2048 || p.length % 2048 || p.at % 2048) bad++;
			if(memcmp((p.other ? other->p : eu.p) + p.at, us.p + ua + (p.start - at), p.length)) different++;
			pos = p.start + p.length, apart += p.other ? p.length : 0;
		}
		if(pieces.empty() || different || pos != at + un) bad++;
		printf("%s: %zu pieces, %llu bytes of %llu (%llu from the other file), %llu pieces differ %s\n", other == &bin ? "voices alone" : "whole disc", pieces.size(), pos - at, un, apart, different, why.c_str());
	}
	auto refused = [&](const char* what, const READER& other, uint64_t n) { std::string why; bool no = EnglishVoices(eu.Reader(), other, n, why).empty(); printf("%s: %s (%s)\n", what, no ? "refused" : "ACCEPTED", why.c_str()); bad += !no; };
	refused("cut by 2 KB", bin.Reader(bin.n - 2048), bin.n - 2048);
	refused("cut in the header", bin.Reader(4096), 4096);
	refused("the European disc itself", eu.Reader(), eu.n);
	refused("not a file of sounds", [](uint64_t, void* o, uint32_t l) { memset(o, 7, l); return true; }, 1u << 30);
	uint8_t* ram = static_cast<uint8_t*>(calloc(1, 32 << 20)); // the letters, as in the game's program
	auto put = [&] { memset(ram + 0x5E2000, 0, 4096); const char* l[6] = {"EN", "PL", "FR", "DE", "ES", "IT"}; for(int i = 0; i < 6; i++) memcpy(ram + 0x65C3A0 + 8 * i, l[i], 3); memcpy(ram + 0x661CB8, "Spider-Man 2\0\0\0\0Spider-Man 2(tm)\0\0\0", 36); };
	for(int t : {0, 2, 3, 4, 5})
		for(int s : {0, 2, 3, 4})
		{
			const char* l[6] = {"EN", "PL", "FR", "DE", "ES", "IT"};
			put(), LanguagesStart(ram, t, s);
			const bool own = t == 2 && s == 2;
			const uint32_t language = *reinterpret_cast<uint32_t*>(ram + 0x5E27CC), chosen = *reinterpret_cast<uint32_t*>(ram + 0x5E2610);
			if(strcmp(reinterpret_cast<char*>(ram) + (t ? 0x661CC8 : 0x661CB8), "Spider-Man 2(tm)")) bad++, printf("texts %d: another title\n", t);
			if(own ? language || chosen : language != uint32_t(t) || chosen != 1 || strcmp(reinterpret_cast<char*>(ram) + 0x65C3A0 + 8 * t, l[s])) bad++, printf("texts %d voices %d: WRONG\n", t, s);
		}
	printf(bad ? "%d WRONG\n" : "all right\n", bad);
	return bad != 0;
}
