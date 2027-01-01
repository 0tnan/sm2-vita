#include "languages.h"
#include <algorithm>
#include <cstring>

int g_hostTexts = FRENCH, g_hostVoices = FRENCH;

namespace
{
	enum : uint32_t // the game's memory (SLES-52372)
	{
		LANGUAGE = 0x5E27CC,
		CHOSEN = 0x5E2610, // 38D458 chooses the language from the disc and the console, unless this is 1
		LETTERS = 0x65C3A0, // EN, PL, FR, DE, ES, IT, 8 bytes each: the end of the names of the banks of voices (3BACBC, nothing else reads them)
		// The title of the saved games, which the game compares when it loads one: "Spider-Man 2" in English (3EA964), with
		// "(tm)" in the other languages (3EA980). The same one everywhere, or a game saved in another language is refused.
		TITLE_ENGLISH = 0x661CB8,
		TITLE = 0x661CC8,
	};
	const char* const NAMES[6] = {"EN", "PL", "FR", "DE", "ES", "IT"};

	// SOUNDS.PAK: four words that never change, the size of the header at +24, how many banks at +76, and at +600 their
	// table: name (28 bytes), a mark, where (after the header), size
	enum : uint32_t { HEADER_MOST = 16384, COUNT = 76, TABLE = 600, MARK = 0x19000000 };
	const uint32_t MAGIC[4] = {0xB, 0x3D6, 0x333, 0x197};
	struct BANK
	{
		char name[28];
		uint32_t mark, at, size;
	};
	static_assert(sizeof(BANK) == 40);

	struct PAK
	{
		uint64_t start = 0;
		uint32_t header = 0;
		std::vector<BANK> banks;

		bool Read(const READER& file, uint64_t from)
		{
			std::vector<uint8_t> h(HEADER_MOST);
			start = from;
			if(!file(from, h.data(), HEADER_MOST) || memcmp(h.data(), MAGIC, sizeof(MAGIC))) return false;
			memcpy(&header, &h[24], 4);
			const uint32_t count = h[COUNT] | h[COUNT + 1] << 8;
			if(header > HEADER_MOST || header % 2048 || !count || TABLE + 40 * count > header) return false;
			banks.assign(count, BANK());
			for(uint32_t i = 0; i < count; i++)
			{
				memcpy(&banks[i], &h[TABLE + 40 * i], 40);
				if(banks[i].mark != MARK || banks[i].name[27] || banks[i].at % 2048 || banks[i].size % 2048) return false;
			}
			return true;
		}
		const BANK* Find(const char* name) const
		{
			for(auto& b : banks)
				if(!strcmp(b.name, name)) return &b;
			return nullptr;
		}
	};
}

void LanguagesStart(uint8_t* ram, int texts, int voices)
{
	if(texts < 0 || texts > 5 || voices < 0 || voices > 5) return;
	if(texts == FRENCH && voices == FRENCH) return; // what the game chooses by itself
	if(memcmp(ram + LETTERS + 8 * FRENCH, "FR", 3) || memcmp(ram + LETTERS + 8 * ITALIAN, "IT", 3)) return; // not this game
	const uint32_t one = 1, language = texts;
	memcpy(ram + LANGUAGE, &language, 4);
	memcpy(ram + CHOSEN, &one, 4);
	memcpy(ram + LETTERS + 8 * texts, NAMES[voices], 3);
	const char title[] = "Spider-Man 2(tm)"; // one byte more than the place of the English one: it goes over the other, which English does not read
	if(texts == ENGLISH && !memcmp(ram + TITLE_ENGLISH, title, 12) && !memcmp(ram + TITLE, title, sizeof(title))) memcpy(ram + TITLE_ENGLISH, title, sizeof(title));
}

bool FindOnDisc(const READER& disc, const char* name, uint64_t& at, uint64_t& size)
{
	uint8_t sector[2048];
	auto word = [](const uint8_t* p) { return static_cast<uint32_t>(p[0] | p[1] << 8 | p[2] << 16) | static_cast<uint32_t>(p[3]) << 24; };
	if(!disc(16 * 2048, sector, 2048) || memcmp(sector + 1, "CD001", 5)) return false;
	uint64_t where = word(sector + 158) * 2048ull;
	const size_t length = strlen(name);
	for(uint32_t left = (std::min<uint32_t>(word(sector + 166), 65536) + 2047) / 2048; left; left--, where += 2048)
	{
		if(!disc(where, sector, 2048)) return false;
		for(uint32_t i = 0; i + 33 < 2048 && sector[i] >= 34; i += sector[i])
		{
			const uint8_t* r = sector + i;
			if(i + r[0] > 2048 || r[32] < length || memcmp(r + 33, name, length) || (r[32] > length && r[33 + length] != ';')) continue;
			at = word(r + 2) * 2048ull, size = word(r + 10);
			return true;
		}
	}
	return false;
}

std::vector<DISC_PIECE> EnglishVoices(const READER& disc, const READER& other, uint64_t otherSize, std::string& why)
{
	PAK own, english;
	uint64_t at = 0, size = 0;
	auto no = [&](const std::string& text) { return why = text, std::vector<DISC_PIECE>(); };
	if(!FindOnDisc(disc, "SOUNDS.PAK", at, size) || !own.Read(disc, at)) return no("the sounds of the game's disc were not found");
	// the whole disc, or only its voices: the same header, then the English banks in the order of the table
	uint64_t from = 0, ignored;
	const bool whole = FindOnDisc(other, "SOUNDS.PAK", from, ignored);
	if(!english.Read(other, from)) return no("no sounds in this file");

	std::vector<DISC_PIECE> pieces = {{own.start, english.header, english.start, true}};
	uint64_t next = english.header;
	uint32_t voices = 0;
	for(auto& b : english.banks)
	{
		DISC_PIECE piece = {own.start + english.header + b.at, b.size, 0, false};
		if(const BANK* same = own.Find(b.name))
		{
			if(same->size != b.size) return no(std::string("the bank ") + b.name + " is not that of the game's disc");
			piece.at = own.start + own.header + same->at;
		}
		else
		{
			const size_t n = strlen(b.name);
			if(n < 4 || strcmp(b.name + n - 3, "_EN")) return no(std::string("the bank ") + b.name + " is not known");
			piece.other = true, piece.at = whole ? english.start + english.header + b.at : next;
			if(piece.at + piece.length > otherSize) return no(std::string("the file is cut before the end of ") + b.name);
			next += b.size, voices++;
		}
		if(piece.start + piece.length > own.start + size) return no("no room for them");
		pieces.push_back(piece);
	}
	if(!voices) return no("no English voices in this file");
	std::sort(pieces.begin(), pieces.end(), [](auto& a, auto& b) { return a.start < b.start; });
	std::vector<DISC_PIECE> joined;
	for(auto& p : pieces)
	{
		if(!joined.empty())
		{
			auto& last = joined.back();
			if(last.start + last.length > p.start) return no("two banks in the same place");
			if(last.start + last.length == p.start && last.at + last.length == p.at && last.other == p.other) { last.length += p.length; continue; }
		}
		joined.push_back(p);
	}
	return joined;
}
