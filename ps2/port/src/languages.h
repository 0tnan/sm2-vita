#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// The language of the texts and that of the voices, chosen apart, and the English voices, which are on another disc (the
// American one, SLUS-20776). The numbers are the game's own.
enum { ENGLISH = 0, FRENCH = 2, GERMAN = 3, SPANISH = 4, ITALIAN = 5 };
extern int g_hostTexts, g_hostVoices; // options textes and voix; read once, when the game starts

// Between the loading of the game's program and its first instruction
void LanguagesStart(uint8_t* ram, int texts, int voices);

using READER = std::function<bool(uint64_t at, void* out, uint32_t length)>;
bool FindOnDisc(const READER& disc, const char* name, uint64_t& at, uint64_t& size);

// A part of the game's disc that is read elsewhere: in the other file, or in another place of the disc
struct DISC_PIECE
{
	uint64_t start, length, at;
	bool other;
};
// SOUNDS.PAK as the American disc has it: its English banks come from the other file (that disc, or what recette/voix.py
// takes from it), the 59 banks that both discs have from the player's own. Empty, and why, when it cannot be done.
std::vector<DISC_PIECE> EnglishVoices(const READER& disc, const READER& other, uint64_t otherSize, std::string& why);
