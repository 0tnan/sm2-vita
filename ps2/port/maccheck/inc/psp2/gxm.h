// The part of GXM that GSH_Gxm.cpp uses, for a software renderer on the Mac
// (fakegxm.cpp): checks the renderer's logic, not the console's shaders.
#pragma once
#include <cstdint>
enum { SCE_GXM_ATTRIBUTE_FORMAT_F32, SCE_GXM_ATTRIBUTE_FORMAT_U8N, SCE_GXM_ATTRIBUTE_FORMAT_U16, SCE_GXM_ATTRIBUTE_FORMAT_S16, SCE_GXM_ATTRIBUTE_FORMAT_U8, SCE_GXM_ATTRIBUTE_FORMAT_S8 };
enum SceGxmBlendFactor { SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_SRC_COLOR, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
	SCE_GXM_BLEND_FACTOR_DST_COLOR, SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR, SCE_GXM_BLEND_FACTOR_DST_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA };
enum SceGxmBlendFunc { SCE_GXM_BLEND_FUNC_NONE, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_SUBTRACT, SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT };
enum SceGxmColorFormat { SCE_GXM_COLOR_FORMAT_A8B8G8R8 };
enum { SCE_GXM_COLOR_MASK_A = 1, SCE_GXM_COLOR_MASK_R = 2, SCE_GXM_COLOR_MASK_G = 4, SCE_GXM_COLOR_MASK_B = 8, SCE_GXM_COLOR_MASK_ALL = 15 }; // the SDK's values
enum { SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE, SCE_GXM_CULL_NONE };
enum SceGxmDepthFunc { SCE_GXM_DEPTH_FUNC_NEVER, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_FUNC_GREATER_EQUAL, SCE_GXM_DEPTH_FUNC_GREATER };
enum { SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8 };
enum SceGxmStencilFunc { SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_NOT_EQUAL }; // those that are used
enum SceGxmStencilOp { SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_INCR_WRAP, SCE_GXM_STENCIL_OP_DECR_WRAP };
enum { SCE_GXM_DEPTH_WRITE_DISABLED, SCE_GXM_DEPTH_WRITE_ENABLED };
typedef enum { SCE_GXM_MULTISAMPLE_NONE, SCE_GXM_MULTISAMPLE_2X, SCE_GXM_MULTISAMPLE_4X } SceGxmMultisampleMode; // one sample here: maccheck turns them off
enum { SCE_GXM_INDEX_FORMAT_U16, SCE_GXM_INDEX_SOURCE_INDEX_16BIT, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_REGION_CLIP_OUTSIDE };
enum { SCE_GXM_TEXTURE_ADDR_REPEAT, SCE_GXM_TEXTURE_ADDR_CLAMP, SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TEXTURE_FORMAT_F32_R };
struct SceGxmBlendInfo { uint8_t colorMask, colorFunc : 4, alphaFunc : 4, colorSrc : 4, colorDst : 4, alphaSrc : 4, alphaDst : 4; }; // the SDK's layout
struct SceGxmColorSurface { uint32_t w, h, stride; uint32_t* data; };
struct SceGxmDepthStencilSurface { uint32_t stride; float* data; uint8_t* stencil; };
struct SceGxmProgramParameter { int slot; };
struct SceGxmProgram { int kind; unsigned key; };
typedef const SceGxmProgram* SceGxmShaderPatcherId;
struct SceGxmFragmentProgram { const SceGxmProgram* program; unsigned mask, func = 0, src = 1, dst = 0; };
struct SceGxmVertexProgram { const SceGxmProgram* program; int strips = 0; }; // 1: the positions as the GS has them; 2, 3: MESH_VERTEX, positions with a sign or not
struct SceGxmNotification { volatile unsigned* address; unsigned value; };
struct SceGxmRenderTarget { unsigned w, h; };
struct SceGxmRenderTargetParams { uint32_t flags; uint16_t width, height, scenesPerFrame, multisampleMode; uint32_t multisampleLocations; int driverMemBlock; };
struct SceGxmSyncObject { int n; };
struct SceGxmTexture { const void* data; int format; unsigned w, h; int u, v, mag, min; const uint32_t* palette; };
struct SceGxmVertexAttribute { uint16_t streamIndex, offset; uint8_t format, componentCount; uint16_t regIndex; };
struct SceGxmVertexStream { uint16_t stride, indexSource; };
struct SceGxmContext { int n; };
struct SceGxmShaderPatcher { int n; };
int sceGxmBeginScene(SceGxmContext*, unsigned, const SceGxmRenderTarget*, const void*, SceGxmSyncObject*, SceGxmSyncObject*, const SceGxmColorSurface*, const SceGxmDepthStencilSurface*);
int sceGxmEndScene(SceGxmContext*, const SceGxmNotification*, const SceGxmNotification*);
int sceGxmColorSurfaceInit(SceGxmColorSurface*, SceGxmColorFormat, int, int, int, unsigned w, unsigned h, unsigned stride, void* data);
inline int sceGxmColorSurfaceSetScaleMode(SceGxmColorSurface*, int) { return 0; }
int sceGxmCreateRenderTarget(const SceGxmRenderTargetParams*, SceGxmRenderTarget**);
int sceGxmDepthStencilSurfaceInit(SceGxmDepthStencilSurface*, int, int, unsigned stride, void* depth, void* stencil);
int sceGxmDepthStencilSurfaceInitDisabled(SceGxmDepthStencilSurface*);
void sceGxmDepthStencilSurfaceSetForceLoadMode(SceGxmDepthStencilSurface*, int);
void sceGxmDepthStencilSurfaceSetForceStoreMode(SceGxmDepthStencilSurface*, int);
int sceGxmDisplayQueueAddEntry(SceGxmSyncObject*, SceGxmSyncObject*, const void*);
int sceGxmDisplayQueueFinish();
int sceGxmDraw(SceGxmContext*, int, int, const void* indices, unsigned count);
int sceGxmDrawInstanced(SceGxmContext*, int, int, const void* indices, unsigned count, unsigned wrap);
void sceGxmFinish(SceGxmContext*);
volatile unsigned* sceGxmGetNotificationRegion();
int sceGxmNotificationWait(const SceGxmNotification*);
int sceGxmPadHeartbeat(const SceGxmColorSurface*, SceGxmSyncObject*);
const SceGxmProgramParameter* sceGxmProgramFindParameterByName(const SceGxmProgram*, const char*);
unsigned sceGxmProgramGetDefaultUniformBufferSize(const SceGxmProgram*);
unsigned sceGxmProgramParameterGetResourceIndex(const SceGxmProgramParameter*);
int sceGxmReserveFragmentDefaultUniformBuffer(SceGxmContext*, void**);
int sceGxmReserveVertexDefaultUniformBuffer(SceGxmContext*, void**);
void sceGxmSetCullMode(SceGxmContext*, int);
void sceGxmSetDefaultRegionClipAndViewport(SceGxmContext*, unsigned, unsigned);
void sceGxmSetFragmentProgram(SceGxmContext*, const SceGxmFragmentProgram*);
enum { SCE_GXM_FRAGMENT_PROGRAM_DISABLED, SCE_GXM_FRAGMENT_PROGRAM_ENABLED };
void sceGxmSetFrontFragmentProgramEnable(SceGxmContext*, int);
int sceGxmSetFragmentTexture(SceGxmContext*, unsigned, const SceGxmTexture*);
void sceGxmSetFrontDepthFunc(SceGxmContext*, SceGxmDepthFunc);
void sceGxmSetFrontDepthWriteEnable(SceGxmContext*, int);
void sceGxmSetFrontStencilRef(SceGxmContext*, unsigned);
enum SceGxmTwoSidedMode { SCE_GXM_TWO_SIDED_DISABLED, SCE_GXM_TWO_SIDED_ENABLED };
void sceGxmSetTwoSidedEnable(SceGxmContext*, SceGxmTwoSidedMode);
void sceGxmSetBackDepthFunc(SceGxmContext*, SceGxmDepthFunc);
void sceGxmSetBackDepthWriteEnable(SceGxmContext*, int);
void sceGxmSetBackFragmentProgramEnable(SceGxmContext*, int);
void sceGxmSetBackStencilFunc(SceGxmContext*, SceGxmStencilFunc, SceGxmStencilOp stencilFail, SceGxmStencilOp depthFail, SceGxmStencilOp depthPass, unsigned char compare, unsigned char write);
void sceGxmSetFrontStencilFunc(SceGxmContext*, SceGxmStencilFunc, SceGxmStencilOp stencilFail, SceGxmStencilOp depthFail, SceGxmStencilOp depthPass, unsigned char compare, unsigned char write);
void sceGxmSetRegionClip(SceGxmContext*, int, unsigned, unsigned, unsigned, unsigned);
int sceGxmSetUniformDataF(void*, const SceGxmProgramParameter*, unsigned, unsigned, const float*);
void sceGxmSetVertexProgram(SceGxmContext*, const SceGxmVertexProgram*);
int sceGxmSetVertexStream(SceGxmContext*, unsigned, const void*);
int sceGxmSetVertexUniformBuffer(SceGxmContext*, unsigned, const void*);
void sceGxmSetViewport(SceGxmContext*, float, float, float, float, float, float);
int sceGxmShaderPatcherCreateFragmentProgram(SceGxmShaderPatcher*, SceGxmShaderPatcherId, int, int, const SceGxmBlendInfo*, const SceGxmProgram*, SceGxmFragmentProgram**);
int sceGxmShaderPatcherCreateVertexProgram(SceGxmShaderPatcher*, SceGxmShaderPatcherId, const SceGxmVertexAttribute*, unsigned, const SceGxmVertexStream*, unsigned, SceGxmVertexProgram**);
int sceGxmSyncObjectCreate(SceGxmSyncObject**);
int sceGxmTextureInitLinear(SceGxmTexture*, const void*, int, unsigned, unsigned, unsigned);
int sceGxmTextureInitTiled(SceGxmTexture*, const void*, int, unsigned, unsigned, unsigned); // depths only, that are in rows here
int sceGxmTextureSetMagFilter(SceGxmTexture*, int);
int sceGxmTextureSetMinFilter(SceGxmTexture*, int);
int sceGxmTextureSetPalette(SceGxmTexture*, const void*);
int sceGxmTextureSetUAddrMode(SceGxmTexture*, int);
int sceGxmTextureSetHeight(SceGxmTexture*, unsigned);
int sceGxmTextureSetVAddrMode(SceGxmTexture*, int);
