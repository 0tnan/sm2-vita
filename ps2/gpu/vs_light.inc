	/* Body of the GPU version of VU1 program 0338 (vertex shader, Cg).
	 * Compiled on the Vita (sce_vp_psp2) and, as C++, by refcheck.cpp on the
	 * Mac: plain operations only (no multi-component swizzles). Same formulas
	 * as ../vu/hand0338.c; K = batch_consts() in pack.h. */
	float3 p = aPos * K[0].x;
	float y = p.y + K[1].z;
	float t0 = min(y, K[1].x);
	float t1 = min(max(y, K[1].x), K[1].y) - K[1].x;
	float4 cl = K[2] * p.x + K[3] * p.y + K[4] * p.z + K[5];
	float3 n = aNrm * K[0].z - 1.0;
	float4 N = K[6] * n.x + K[7] * n.y + K[8] * n.z;
	float4 L = max(K[9] * N.x + K[10] * N.y + K[11] * N.z, float4(0.0, 0.0, 0.0, 0.0));
	float4 c = K[12] + K[13] * t0 + K[14] * t1 + K[15] * L.x + K[16] * L.y + K[17] * L.z + K[18] * L.w + K[19];
	float3 rgb = min(max(float3(c.x, c.y, c.z) * aCol, float3(0.0, 0.0, 0.0)), float3(K[1].w, K[1].w, K[1].w));
	oCol = float4(floor(rgb.x), floor(rgb.y), floor(rgb.z), 255.0) / 255.0;
	/* what the microprogram sends the GS: S*q, T*q, q, interpolated linearly
	 * on screen and divided per pixel (as the GS does; the GPU's own
	 * perspective correction gave 5.6 % of textured pixels off on the
	 * Vita, bench v2), and XYZ2 (12.4 fixed point, truncated: coordinates
	 * are positive) with w = 1, so that edges and depths match too */
	float q = 1.0 / cl.w;
	oSTQ = float3(aST.x * K[0].y * q, aST.y * K[0].y * q, q);
	float X = floor(cl.x * q * 16.0);
	float Y = floor(cl.y * q * 16.0);
	float Z = floor(cl.z * q * K[21].y);
	oPos = float4(X * 0.0625 * K[20].x + K[20].y, Y * 0.0625 * K[20].z + K[20].w, Z * K[21].z, 1.0);
