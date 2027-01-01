#include "menu.h"
#include "menu_font.h"
#include "languages.h"
#include "settings.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

void HostLog(const char*, ...);
extern int g_hostSmoothWanted; // GSH_Gxm.cpp
extern int g_hostPaceOn;       // EeExecutor.cpp

namespace
{
	enum : uint32_t // as SceCtrlButtons
	{
		SELECT = 0x1, START = 0x8, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, L = 0x100, R = 0x200, TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, L1 = 0x400, R1 = 0x800,
	};
	enum : uint32_t // the game's pause menu: an object that lives as long as the game
	{
		PAUSE_MENU = 0x5E2444,
		PAUSE_CLASS = 0x657538,
		OPTIONS_PAGE = 2,
	};

	struct CHOICE
	{
		const char* name;
		int value;
	};
	struct ITEM
	{
		const char *key, *name, *help;
		int* value;
		CHOICE choices[5];
		int count;
	};
	ITEM g_items[] = {
	    {"", "QUALITÉ", "Règle d'un coup les quatre lignes de la ville.", nullptr, {{"COMPLÈTE", 0}, {"ÉQUILIBRÉE", 1}, {"FLUIDE", 2}}, 3},
	    {"foule", "DENSITÉ DE LA FOULE", "Le nombre de piétons dans les rues.", &g_settings.crowd, {{"FAIBLE", 25}, {"MOYENNE", 50}, {"COMPLÈTE", 100}}, 3},
	    {"circulation", "CIRCULATION", "Le nombre de voitures dans les rues.", &g_settings.cars, {{"FAIBLE", 25}, {"MOYENNE", 50}, {"COMPLÈTE", 100}}, 3},
	    {"detail", "NIVEAU DE DÉTAIL", "La distance où les objets de la rue disparaissent.", &g_settings.detail, {{"BAS", 50}, {"MOYEN", 75}, {"COMPLET", 100}}, 3},
	    {"distance", "DISTANCE D'AFFICHAGE", "Jusqu'où les immeubles sont dessinés.", &g_settings.distance, {{"COURTE", 300}, {"MOYENNE", 600}, {"COMPLÈTE", 0}}, 3},
	    {"ombres", "OMBRES DES IMMEUBLES", "Comme sur PS2. Un peu moins d'images par seconde.", &g_settings.shadows, {{"NON", 0}, {"OUI", 1}}, 2},
	    {"lissage", "ANTICRÉNELAGE", "Adoucit les bords des objets.", &g_hostSmoothWanted, {{"NON", 0}, {"×2", 1}, {"×4", 2}}, 3},
	    {"pas", "RYTHME DES IMAGES", "Fixe : 20 images par seconde, toutes de la même durée.", &g_hostPaceOn, {{"VARIABLE", 1}, {"FIXE", 3}}, 2},
	    {"lieux", "LIEUX SUR LA MINI-CARTE", "Boutiques, pizzeria, MJ... Ce que montre la grande carte.", &g_hostPlaces, {{"NON", 0}, {"OUI", 1}}, 2},
	    {"textes", "LANGUE DES TEXTES", "Au prochain lancement du jeu.", &g_hostTexts, {{"FRANÇAIS", FRENCH}, {"ANGLAIS", ENGLISH}, {"ALLEMAND", GERMAN}, {"ESPAGNOL", SPANISH}, {"ITALIEN", ITALIAN}}, 5},
	    {"voix", "LANGUE DES VOIX", "Au prochain lancement. L'anglais demande le disque américain.", &g_hostVoices, {{"FRANÇAIS", FRENCH}, {"ALLEMAND", GERMAN}, {"ESPAGNOL", SPANISH}, {"ANGLAIS", ENGLISH}}, 3},
	};
	enum { ITEMS = std::size(g_items), CITY = 1, CITY_END = 5, VOICES = ITEMS - 1 };
	const int PRESETS[3][4] = {{100, 100, 100, 0}, {50, 50, 75, 600}, {25, 25, 50, 300}};

	//------------------------------------------------------------ drawing, in ordinary memory first
	std::vector<uint32_t> g_canvas;
	uint32_t* g_pictures[Menu::PICTURES] = {};
	std::atomic<uint32_t> g_shown{0}; // picture + 1, 4: hidden, rows << 8
	std::atomic<bool> g_ready{false};

	constexpr uint32_t Color(uint32_t rgb, uint32_t a = 255) { return a << 24 | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | rgb >> 16; }
	const uint32_t NAVY = Color(0x141C34, 250), BAND = Color(0x33456F, 250), LINE = Color(0xB9C8E6), WHITE = Color(0xFFFFFF), GREY = Color(0x93A2C2), YELLOW = Color(0xF0D02C), DIM = Color(0xA08F34), ROW = Color(0x25335C, 250);

	void Fill(int x0, int y0, int x1, int y1, uint32_t color)
	{
		for(int y = std::max(y0, 0); y < std::min<int>(y1, Menu::HEIGHT); y++) std::fill(&g_canvas[y * Menu::WIDTH + std::max(x0, 0)], &g_canvas[y * Menu::WIDTH + std::min<int>(x1, Menu::WIDTH)], color);
	}
	struct FONT
	{
		const MENU_GLYPH* glyphs;
		int count;
		const uint8_t* bits;
	};
	const FONT TITLE = {menuTitle, std::size(menuTitle), menuTitleBits}, TEXT = {menuText, std::size(menuText), menuTextBits}, SMALL = {menuSmall, std::size(menuSmall), menuSmallBits};

	// UTF-8, up to two bytes; the width; not drawn when color is 0
	int Write(const FONT& font, int x, int y, const char* s, uint32_t color)
	{
		const int from = x;
		while(*s)
		{
			uint32_t code = static_cast<uint8_t>(*s++);
			if(code >= 0xC0 && *s) code = (code & 0x1F) << 6 | (static_cast<uint8_t>(*s++) & 0x3F);
			const MENU_GLYPH* g = std::find_if(font.glyphs, font.glyphs + font.count, [code](auto& each) { return each.code == code; });
			if(g == font.glyphs + font.count) continue;
			if(color)
				for(int v = 0; v < g->h; v++)
					for(int u = 0; u < g->w; u++)
					{
						const uint8_t two = font.bits[g->at + v * ((g->w + 1) / 2) + u / 2];
						const uint32_t a = (u & 1 ? two & 15 : two >> 4) * 17;
						const int px = x + g->left + u, py = y - g->top + v;
						if(!a || px < 0 || px >= Menu::WIDTH || py < 0 || py >= Menu::HEIGHT) continue;
						uint32_t& under = g_canvas[py * Menu::WIDTH + px];
						uint32_t mixed = 0;
						for(int k = 0; k < 24; k += 8) mixed |= (((color >> k & 255) * a + (under >> k & 255) * (255 - a) + 127) / 255) << k;
						under = mixed | std::max(under >> 24, a) << 24;
					}
			x += g->advance;
		}
		return x - from;
	}
	void WriteCentred(const FONT& font, int x, int y, const char* s, uint32_t color) { Write(font, x - Write(font, 0, 0, s, 0) / 2, y, s, color); }
	void Arrow(int x, int y, int side, uint32_t color) // 7 wide, 12 high
	{
		for(int i = 0; i < 7; i++) Fill(side < 0 ? x + i : x + 6 - i, y - i, (side < 0 ? x + i : x + 6 - i) + 1, y + i + 1, color);
	}

	int Current(const ITEM& item)
	{
		if(!item.value)
		{
			for(int p = 0; p < 3; p++)
			{
				bool same = true;
				for(int i = CITY; i < CITY_END; i++) same &= *g_items[i].value == PRESETS[p][i - CITY];
				if(same) return p;
			}
			return -1;
		}
		for(int i = 0; i < item.count; i++)
			if(item.choices[i].value == *item.value) return i;
		return -1; // a value of options.txt that is not on the page
	}

	void Publish(int rows)
	{
		if(!g_ready.load(std::memory_order_acquire)) return;
		const uint32_t next = (g_shown.load() & 3) == 1 ? 2 : 1; // the other one
		memcpy(g_pictures[next - 1], g_canvas.data(), rows * Menu::WIDTH * 4);
		g_shown.store(next | rows << 8, std::memory_order_release);
	}

	enum { HINT_ROWS = 32 };
	void DrawHint()
	{
		g_canvas.assign(Menu::WIDTH * Menu::HEIGHT, 0);
		Fill(180, 0, 540, HINT_ROWS, NAVY);
		Fill(180, 0, 540, 1, LINE), Fill(180, HINT_ROWS - 1, 540, HINT_ROWS, LINE);
		const int w = Write(TEXT, 0, 0, "SELECT", 0) + 14;
		const int x = 360 - (w + Write(TEXT, 0, 0, "RÉGLAGES", 0)) / 2;
		Write(TEXT, x, 21, "SELECT", YELLOW), Write(TEXT, x + w, 21, "RÉGLAGES", WHITE);
		Publish(HINT_ROWS);
	}

	int g_row = 0;
	void DrawPage()
	{
		using namespace Menu;
		g_canvas.assign(WIDTH * HEIGHT, NAVY);
		Fill(0, 0, WIDTH, 46, BAND), Fill(0, 46, WIDTH, 48, LINE);
		WriteCentred(TITLE, WIDTH / 2, 33, "RÉGLAGES", WHITE);
		for(int i = 0; i < ITEMS; i++)
		{
			const ITEM& item = g_items[i];
			const int y = 53 + i * 28 + (i ? 5 : 0), at = Current(item);
			const bool here = i == g_row;
			if(here) Fill(12, y, WIDTH - 12, y + 26, ROW), Fill(12, y, WIDTH - 12, y + 1, LINE), Fill(12, y + 25, WIDTH - 12, y + 26, LINE);
			Write(TEXT, 28, y + 18, item.name, here ? YELLOW : DIM);
			char other[16];
			snprintf(other, sizeof(other), "%d", item.value ? *item.value : 0);
			WriteCentred(TEXT, 560, y + 18, at >= 0 ? item.choices[at].name : item.value ? other : "SUR MESURE", here ? WHITE : GREY);
			if(here) Arrow(440, y + 12, -1, YELLOW), Arrow(673, y + 12, 1, YELLOW);
		}
		Fill(12, 366, WIDTH - 12, 367, LINE);
		WriteCentred(SMALL, WIDTH / 2, 386, g_items[g_row].help, WHITE);
		Fill(0, HEIGHT - 34, WIDTH, HEIGHT, BAND), Fill(0, HEIGHT - 35, WIDTH, HEIGHT - 34, LINE);
		WriteCentred(SMALL, WIDTH / 2, HEIGHT - 12, "HAUT/BAS : DÉPLACER    GAUCHE/DROITE : CHANGER    TRIANGLE : RETOUR", LINE);
		Publish(HEIGHT);
	}

	//------------------------------------------------------------ what was chosen
	std::string g_file;
	void Save()
	{
		FILE* f = fopen(g_file.c_str(), "w");
		if(!f) return HostLog("[MENU] %s cannot be written", g_file.c_str());
		fputs("# reglages de la page REGLAGES du jeu (menu pause, onglet Options, SELECT). Effacer ce fichier pour revenir a ceux de options.txt\n", f);
		for(auto& item : g_items)
			if(item.value) fprintf(f, "%s=%d\n", item.key, *item.value);
		fclose(f);
		HostLog("[MENU] saved: people %d, cars %d, detail %d, distance %d, shadows %d, smooth %d, pace %d, places %d, texts %d, voices %d", g_settings.crowd, g_settings.cars, g_settings.detail, g_settings.distance, g_settings.shadows, g_hostSmoothWanted, g_hostPaceOn, g_hostPlaces, g_hostTexts, g_hostVoices);
	}

	void Change(int side)
	{
		ITEM& item = g_items[g_row];
		int at = Current(item);
		at = at < 0 ? (side > 0 ? item.count - 1 : 0) : (at + side + item.count) % item.count;
		if(item.value) *item.value = item.choices[at].value;
		else for(int i = CITY; i < CITY_END; i++) *g_items[i].value = PRESETS[at][i - CITY];
	}

	bool OnOptions(const uint8_t* ram, bool& open)
	{
		auto word = [ram](uint32_t a) { uint32_t v; memcpy(&v, ram + a, 4); return v; };
		auto fine = [](uint32_t a) { return a >= 0x100000 && a < 0x2000000 - 256 && !(a & 3); };
		open = false;
		const uint32_t menu = word(PAUSE_MENU);
		if(!fine(menu) || word(menu + 0x3C) != PAUSE_CLASS || ram[menu + 0x5E] != 1) return false;
		const int page = static_cast<int>(word(menu + 0x14)); // -1: closed
		open = page >= 0;
		return page == OPTIONS_PAGE;
	}
}

void Menu::SetPictures(uint32_t* const* pictures)
{
	std::copy(pictures, pictures + PICTURES, g_pictures);
	g_ready.store(true, std::memory_order_release);
}

int Menu::Shown(int& rows)
{
	const uint32_t shown = g_shown.load(std::memory_order_acquire);
	rows = shown >> 8;
	return shown & 4 ? -1 : static_cast<int>(shown & 3) - 1;
}

void Menu::Load(const char* directory, bool read)
{
	g_file = std::string(directory) + "/graphismes.txt";
	FILE* f = read ? fopen(g_file.c_str(), "r") : nullptr;
	if(!f) return;
	char line[160], key[32];
	int v, n = 0;
	while(fgets(line, sizeof(line), f))
		if(sscanf(line, "%31[a-z]=%d", key, &v) == 2)
			for(auto& item : g_items)
				if(item.value && !strcmp(item.key, key))
					for(int i = 0; i < item.count; i++)
						if(item.choices[i].value == v) *item.value = v, n++; // nothing else is accepted
	fclose(f);
	HostLog("[MENU] %d settings from the game's page", n);
}

void Menu::English()
{
	g_items[VOICES].count = 4, g_items[VOICES].help = "Au prochain lancement du jeu.";
}

void Menu::Update(const uint8_t* ram, PAD& pad)
{
	static enum { AWAY, HINT, PAGE } state = AWAY;
	static uint32_t before = 0, held = 0, quiet = 0;
	static bool letGo = false; // the buttons that closed the page are not for the game
	bool open;
	const bool here = OnOptions(ram, open);
	const uint32_t now = pad.buttons, pressed = now & ~before;
	before = now;
	if(quiet) quiet--; // the GPU may still read the other picture
	auto leave = [&] { g_shown.store(g_shown.load() | 4), state = AWAY, quiet = 8; };

	if(state == PAGE)
	{
		pad = {0, 128, 128, 128, 128};
		if(!open) return leave();
		held = now & (UP | DOWN | LEFT | RIGHT) ? held + 1 : 0;
		uint32_t keys = pressed;
		if(held > 20 && held % 6 == 0) keys |= now & (UP | DOWN);
		if(keys & (TRIANGLE | CIRCLE | SELECT | START)) { Save(), letGo = true; return leave(); }
		if(quiet || !(keys & (UP | DOWN | LEFT | RIGHT | CROSS))) return;
		if(keys & (UP | DOWN)) g_row = (g_row + (keys & UP ? ITEMS - 1 : 1)) % ITEMS;
		else Change(keys & LEFT ? -1 : 1);
		DrawPage(), quiet = 5;
		return;
	}
	if(letGo)
	{
		if(now) { pad = {0, 128, 128, 128, 128}; return; }
		letGo = false;
	}
	if(open) // the game's pages change with L1 and R1, the corners of the touch screen: L and R do it too
	{
		if(now & L) pad.buttons = (pad.buttons & ~L) | L1;
		if(now & R) pad.buttons = (pad.buttons & ~R) | R1;
	}
	if(!here) { if(state == HINT) leave(); return; }
	if(quiet) return;
	if(state == AWAY) DrawHint(), state = HINT, quiet = 5;
	else if(pressed & SELECT) DrawPage(), state = PAGE, quiet = 5, held = 0, pad.buttons = 0;
}
