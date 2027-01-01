// dump.cpp: writes the port's shader sources, one file per program: dump <dir> [key...]
#include "../src/gs_shaders.h"
#include <cstdio>
#include <cstdlib>
static void Put(const char* dir, const char* name, const std::string& s)
{
	// <name>_<hash of the source>.<fp|vp>, as LoadShader looks for it
	unsigned h = 2166136261u;
	for(unsigned char c : s) h = (h ^ c) * 16777619u;
	std::string n = name, ext = n.substr(n.rfind('.'));
	char hash[16];
	snprintf(hash, sizeof(hash), "_%08x", h);
	FILE* f = fopen((std::string(dir) + "/" + n.substr(0, n.rfind('.')) + hash + ext).c_str(), "wb");
	fwrite(s.data(), 1, s.size(), f), fclose(f);
}
int main(int argc, char** argv)
{
	Put(argv[1], "gs_vs.vp", GS_VS), Put(argv[1], "gs_mesh_vs.vp", GS_MESH_VS), Put(argv[1], "gs_scene_vs.vp", GS_SCENE_VS), Put(argv[1], "gs_box_vs.vp", GS_BOX_VS), Put(argv[1], "gs_people_vs.vp", GS_PEOPLE_VS), Put(argv[1], "gs_building_vs.vp", GS_BUILDING_VS), Put(argv[1], "gs_mirror_vs.vp", GS_MIRROR_VS), Put(argv[1], "present_vs.vp", PRESENT_VS), Put(argv[1], "present_fs.fp", PRESENT_FS), Put(argv[1], "menu_fs.fp", MENU_FS), Put(argv[1], "gs_smoke_fs.fp", GS_SMOKE_FS), Put(argv[1], "gs_smoke_test_fs.fp", GS_SMOKE_TEST_FS),
		Put(argv[1], "shadow_depth_fs.fp", SHADOW_DEPTH_FS), Put(argv[1], "shadow_more_vs.vp", SHADOW_MORE_VS), Put(argv[1], "shadow_less_vs.vp", SHADOW_LESS_VS), Put(argv[1], "shadow_volume_vs.vp", SHADOW_VOLUME_VS), Put(argv[1], "shadow_mask_fs.fp", SHADOW_MASK_FS), Put(argv[1], "shadow_soft_fs.fp", SHADOW_SOFT_FS);
	for(int i = 2; i < argc; i++)
	{
		unsigned key = strtoul(argv[i], nullptr, 16);
		GS_FS_KEY k = {};
		k.tex = key & 1, k.function = key >> 1 & 3, k.texAlpha = key >> 3 & 1, k.rgb24 = key >> 4 & 1, k.clampS = key >> 5 & 3, k.clampT = key >> 7 & 3;
		k.fog = key >> 9 & 1, k.blend = key >> 10 & 1, k.atst = key >> 11 & 7, k.atstInverse = key >> 14 & 1, k.scissor = key >> 15 & 1, k.fixed = key >> 16 & 1;
		char name[32];
		snprintf(name, sizeof(name), "gs_fs_%05x.fp", k.Value());
		Put(argv[1], name, GsFragmentSource(k));
	}
}
