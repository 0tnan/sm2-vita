// gpu_bench.inl: what a layer of smoke costs the GPU, one thing changed at a time (built with -DGPUBENCH only; runs once at the start).
// Each line: LAYERS squares of 512x448, one above the other, blended; the time is from the start of the scene to the end of sceGxmFinish.
void CGSH_Gxm::GpuBench()
{
	static const char* const ONE_FS = "half4 main(half4 vCol : COLOR_CENTROID) : COLOR\n{\n\treturn vCol;\n}\n";
	static const char* const TEX_FS = "half4 main(half4 vCol : COLOR_CENTROID, float4 vStq : TEXCOORD0_CENTROID, uniform sampler2D tex : TEXUNIT0) : COLOR\n{\n\treturn tex2Dproj(tex, vStq.xyw);\n}\n";
	static const char* const SEVEN_FS = "half4 main(half4 vCol : COLOR_CENTROID, float4 vStq : TEXCOORD0_CENTROID, uniform sampler2D tex : TEXUNIT0) : COLOR\n{\n\thalf4 t = tex2Dproj(tex, vStq.xyw);\n\thalf a = saturate(t.a * vCol.a * 3.96875);\n\treturn half4(saturate(t.rgb * vCol.rgb * 1.9921875) * a, a);\n}\n";
	constexpr uint32 LAYERS = 60, WIDTH = 512, HEIGHT = 448, SIDE = 256;
	auto keyOf = [](uint32 v) {
		GS_FS_KEY k = {};
		k.tex = v & 1, k.function = v >> 1 & 3, k.texAlpha = v >> 3 & 1, k.blend = v >> 10 & 1, k.atst = v >> 11 & 7, k.fixed = v >> 16 & 1;
		return k;
	};
	FRAGMENT made[4];
	made[0].shader = LoadShader("gs_smoke_fs", GS_SMOKE_FS, true), made[3].shader = LoadShader("bench_seven_fs", SEVEN_FS, true), made[1].shader = LoadShader("bench_tex_fs", TEX_FS, true), made[2].shader = LoadShader("bench_one_fs", ONE_FS, true);
	struct { const char* name; FRAGMENT* f; } programs[] = {{"30 instructions (13409)", GetFragment(keyOf(0x13409))}, {"21 instructions (10c09)", GetFragment(keyOf(0x10c09))},
	                                                       {"3 instructions (smoke)", &made[0]}, {"7 instructions", &made[3]}, {"00809, not blended", GetFragment(keyOf(0x00809))}, {"00801, not blended", GetFragment(keyOf(0x00801))}, {"texture alone", &made[1]}, {"colour alone", &made[2]}};
	auto target = MakeLocal<TARGET>();
	target->width = WIDTH;
	void* mem = vram.Alloc(WIDTH * TARGET_HEIGHT * 4, 256);
	auto texels = static_cast<uint8*>(vram.Alloc(SIDE * SIDE * 4, 256));
	auto empty = static_cast<uint8*>(vram.Alloc(SIDE * SIDE * 4, 256));
	auto palette = static_cast<uint32*>(shared.Alloc(1024, 64));
	auto v = static_cast<VTX*>(shared.Alloc(LAYERS * 4 * sizeof(VTX), 64));
	auto index = static_cast<uint16*>(shared.Alloc(LAYERS * 12, 64));
	if(!mem || !texels || !empty || !palette || !v || !index) { HostLog("[BENCH-GPU] no memory"); return; }
	for(uint32 i = 0; i < SIDE * SIDE * 4; i++) texels[i] = 1 + (i * 2654435761u >> 26), empty[i] = 0;
	for(uint32 i = 0; i < 256; i++) palette[i] = i * 0x01010101;
	for(uint32 i = 0; i < LAYERS * 6; i++) index[i] = i / 6 * 4 + "\0\1\2\2\1\3"[i % 6];
	auto run = [&](const char* what, const char* name, FRAGMENT* f, int smooth, const SceGxmTexture* texture, float across, uint32 columns) {
		if(!f || !f->shader.program) { HostLog("[BENCH-GPU] %s: no program", what); return; }
		for(uint32 i = 0; i < LAYERS * 4; i++) // Q = 1
			v[i] = {static_cast<float>(i & 1 ? columns : 0), static_cast<float>(i & 2 ? HEIGHT : 0), 0, 0x40404040, i & 1 ? across : 0, i & 2 ? across : 0, 1, 0};
		const int before = g_hostSmooth;
		g_hostSmooth = smooth;
		SetTargetMemory(*target, mem);
		uint32 best = ~0u;
		for(int again = 0; again < 4; again++)
		{
			sceGxmFinish(context);
			const auto from = sceKernelGetSystemTimeWide();
			if(!BeginScene(target, nullptr, 0)) break;
			FIXED_BLEND blend = {SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, 0, 1, 1};
			if(f == &made[0]) blend.src = SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
			auto program = GetFragmentProgram(f, 7, &blend);
			sceGxmSetVertexProgram(context, m_vertexProgram), sceGxmSetFragmentProgram(context, program);
			sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_ALWAYS), sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED);
			sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, WIDTH - 1, HEIGHT - 1);
			SetVertexUniforms(KIND_CPU, WIDTH, m_depthScale);
			void* buffer = nullptr;
			if(f->uniformBytes && sceGxmReserveFragmentDefaultUniformBuffer(context, &buffer) >= 0)
			{
				const float values[FRAGMENT_UNIFORMS][4] = {{SIDE, SIDE, 1.0f / SIDE, 1.0f / SIDE}, {0, 0, SIDE - 1, SIDE - 1}, {0.5f, 0, 1, 1}, {0, 0, 0, 1}, {0, 1, 1, 0}, {1, 0, 0, 0}, {0, 0, WIDTH, HEIGHT}, {1, 1, 1, 0}};
				for(int i = 0; i < FRAGMENT_UNIFORMS; i++) f->uniforms[i].Set(static_cast<float*>(buffer), values[i], 4);
			}
			sceGxmSetFragmentTexture(context, 0, texture);
			sceGxmSetVertexStream(context, 0, v);
			sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, index, LAYERS * 6);
			EndScene();
			sceGxmFinish(context);
			best = std::min<uint32>(best, sceKernelGetSystemTimeWide() - from);
		}
		HostLog("[BENCH-GPU] samples %d  %-26s %-30s %6u us for %u layers of %u columns: %4u us each", smooth * 2, name, what, best, LAYERS, columns, best / LAYERS);
		g_hostSmooth = before;
	};
	SceGxmTexture t[6];
	auto linear = [](SceGxmTexture& x) { sceGxmTextureSetMagFilter(&x, SCE_GXM_TEXTURE_FILTER_LINEAR), sceGxmTextureSetMinFilter(&x, SCE_GXM_TEXTURE_FILTER_LINEAR), sceGxmTextureSetUAddrMode(&x, SCE_GXM_TEXTURE_ADDR_REPEAT), sceGxmTextureSetVAddrMode(&x, SCE_GXM_TEXTURE_ADDR_REPEAT); };
	sceGxmTextureInitLinear(&t[0], texels, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, SIDE, SIDE, 0), sceGxmTextureInitLinear(&t[1], texels, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIDE, SIDE, 0);
	sceGxmTextureInitSwizzled(&t[2], texels, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, SIDE, SIDE, 0), sceGxmTextureInitSwizzled(&t[3], texels, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SIDE, SIDE, 0);
	sceGxmTextureInitLinear(&t[4], texels, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, SIDE, SIDE, 0), sceGxmTextureInitLinear(&t[5], empty, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, SIDE, SIDE, 0);
	for(int i = 0; i < 6; i++)
	{
		if(i != 1 && i != 3) sceGxmTextureSetPalette(&t[i], palette);
		linear(t[i]);
	}
	sceGxmTextureSetMagFilter(&t[4], SCE_GXM_TEXTURE_FILTER_POINT), sceGxmTextureSetMinFilter(&t[4], SCE_GXM_TEXTURE_FILTER_POINT);
	for(int smooth : {2, 0, 1})
		for(auto& p : programs) run("8 bits, palette", p.name, p.f, smooth, &t[0], 0.5f, WIDTH);
	for(int program : {0, 2})
	{
		auto f = programs[program].f;
		run("8 bits, all alphas 0", programs[program].name, f, 2, &t[5], 0.5f, WIDTH);
		run("32 bits", programs[program].name, f, 2, &t[1], 0.5f, WIDTH);
		run("8 bits, swizzled", programs[program].name, f, 2, &t[2], 0.5f, WIDTH);
		run("32 bits, swizzled", programs[program].name, f, 2, &t[3], 0.5f, WIDTH);
		run("8 bits, no filter", programs[program].name, f, 2, &t[4], 0.5f, WIDTH);
		run("8 bits, one texel a pixel", programs[program].name, f, 2, &t[0], 2, WIDTH);
		run("8 bits, 4 texels a pixel", programs[program].name, f, 2, &t[0], 8, WIDTH);
		run("32 bits, 4 texels a pixel", programs[program].name, f, 2, &t[1], 8, WIDTH);
		run("8 bits, half of the columns", programs[program].name, f, 2, &t[0], 0.5f, WIDTH / 2);
	}
	sceGxmFinish(context);
	for(auto p : {static_cast<void*>(texels), static_cast<void*>(empty), mem}) vram.Free(p);
	for(auto p : {static_cast<void*>(palette), static_cast<void*>(v), static_cast<void*>(index)}) shared.Free(p);
	HostLog("[BENCH-GPU] end");
}
