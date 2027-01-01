// What each image costs, and what goes on during the slow ones (images.cpp). All of it by the thread that watches (main.cpp).
#pragma once
#include <atomic>
#include "GSH_Gxm.h"

extern volatile int g_hostCityOff; // the city is not drawn, to know what the images would cost if it cost nothing
extern volatile int g_hostVariant; // option alterner: the other setting is in use; its images are counted apart
extern const char* g_hostVariantName;
extern std::atomic<uint32> g_hostModelsMade, g_hostStoresEmptied; // since the start
extern volatile uint32 g_hostContentsDropped;
// scenes given to the GPU, those it has finished; the same for the images
extern volatile uint32 g_hostScenes, g_hostImages;
enum { HOST_SHOWN = 64 };
extern volatile uint32 g_hostShownTimes[HOST_SHOWN], g_hostShownCount; // us, when each image was shown
extern volatile uint32* g_hostGpuDone;
enum { HOST_SCENES = 64 };
extern volatile uint32 g_hostSceneKind[HOST_SCENES]; // of each scene given: address of its picture in the GS's memory (in 256 bytes), its width in 64 pixels in bits 24-31

void ImagesStart(const volatile uint32* gameStack); // the game's register 29
void ImagesTick(const CGSH_Gxm& gs);                // about each millisecond
void ImagesLog(const CGSH_Gxm::STATS&);            // every 5 s, with what FetchStats gives
void ImagesReset();                                // forgets what it has counted
