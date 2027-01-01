#pragma once
#include <cstdint>

// What the player chooses to see of the city. The defaults are the game's own values.
struct SETTINGS
{
	int crowd = 100;   // percent of the people the game wants (option foule)
	int cars = 100;    // percent of its cars (option circulation)
	int detail = 100;  // percent of the distances at which the things of the streets fade out (option detail)
	int distance = 0;  // far clip plane, 0: the game's own (option distance)
	int shadows = 0;   // of the buildings (option ombres)
};
extern SETTINGS g_settings;

void SettingsApply(uint8_t* ram); // each time the pad is read, on the EE's thread
void SceneApply(uint8_t* ram, bool hold); // the same: scene.cpp
extern "C" { extern float ee_webs_far, ee_webs_least; extern int ee_webs_check; extern uint32_t ee_webs_count[6], ee_webs_where[4]; } // ee_webs.h
extern int g_hostAnims, g_hostAnimsRoom; extern unsigned char* g_hostEeSpr; void AnimsLog(); // anims.cpp: the movements of the characters already opened
void WebsLog(); // webs.cpp: what the webs cost since the last time
void SettingsLog(const uint8_t* ram);
void PlacesMemory(uint8_t* ram); // map_places.cpp
extern int g_hostPlaces;          // the same: the big map's places on the small one (option lieux)
