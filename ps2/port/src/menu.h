#pragma once
#include <cstdint>

// The page of graphics settings, over the game's own pause menu: SELECT, on its page OPTIONS.
// The letters and the colours are close to those of the game.
namespace Menu
{
	enum
	{
		WIDTH = 720,
		HEIGHT = 432,
		PICTURES = 2,
	};
	struct PAD
	{
		uint32_t buttons;
		uint8_t lx, ly, rx, ry;
	};

	// EE's thread, each time the pad is read: what is left of the buttons is for the game
	void Update(const uint8_t* ram, PAD& pad);
	void English(); // before Load: the English voices are there, and can be chosen
	void Load(const char* directory, bool read); // after options.txt: what was chosen on the page wins

	// the GS thread: two pictures in the GPU's memory, WIDTH x HEIGHT, A8B8G8R8
	void SetPictures(uint32_t* const* pictures);
	// which one to show and where, -1: none
	int Shown(int& rows);
}
