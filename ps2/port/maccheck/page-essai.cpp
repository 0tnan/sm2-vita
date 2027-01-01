// page-essai <out dir> [0|1: the English voices are there] : the settings page as pictures (.ppm), and what its keys change
#include "../src/menu.h"
#include "../src/languages.h"
#include "../src/settings.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
int g_hostSmoothWanted = 0, g_hostPaceOn = 1, g_hostPlaces = 0;
SETTINGS g_settings;
void HostLog(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); puts(""); va_end(a); }
static uint8_t* ram;
static uint32_t* pictures[2];
static void Press(uint32_t keys) { for(int i = 0; i < 24; i++) { Menu::PAD pad = {i == 10 ? keys : 0, 128, 128, 128, 128}; Menu::Update(ram, pad); } }
static void Picture(const std::string& path)
{
	int rows, which = Menu::Shown(rows);
	if(which < 0) { printf("%s: nothing shown\n", path.c_str()); return; }
	FILE* f = fopen(path.c_str(), "wb"); fprintf(f, "P6\n%d %d\n255\n", Menu::WIDTH, rows);
	for(int i = 0; i < Menu::WIDTH * rows; i++) fwrite(&pictures[which][i], 1, 3, f);
	fclose(f);
}
int main(int, char** v)
{
	const std::string out = v[1];
	ram = static_cast<uint8_t*>(calloc(1, 32 << 20)); for(auto& p : pictures) p = static_cast<uint32_t*>(calloc(Menu::WIDTH * Menu::HEIGHT, 4));
	auto put = [](uint32_t a, uint32_t w) { memcpy(ram + a, &w, 4); };
	put(0x5E2444, 0x700000), put(0x700000 + 0x3C, 0x657538), put(0x700000 + 0x14, 2), ram[0x700000 + 0x5E] = 1;
	if(v[2] && atoi(v[2])) Menu::English();
	Menu::SetPictures(pictures), Menu::Load(out.c_str(), true); printf("read: texts %d, voices %d\n", g_hostTexts, g_hostVoices);
	Press(0), Picture(out + "/bandeau.ppm"), Press(0x1), Picture(out + "/haut.ppm");
	Press(0x10), Picture(out + "/voix.ppm"); // up from the first row: the last one
	printf("voices:"); for(int i = 0; i < 5; i++) printf(" %d", g_hostVoices), Press(0x20); puts("");
	Press(0x80), Picture(out + "/voix-gauche.ppm"), Press(0x10); printf("texts:"); for(int i = 0; i < 6; i++) printf(" %d", g_hostTexts), Press(0x20); puts("");
	Picture(out + "/textes.ppm"), Press(0x1000);
}
