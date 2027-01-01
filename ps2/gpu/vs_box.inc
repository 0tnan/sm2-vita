	/* Body of the GPU version of VU1 program 0x0298 (vertex shader, Cg; also
	 * C++ in refcheck0298.cpp). One vertex of one box: aSel/aSt from the
	 * template (pack0298.h), the box from VU memory, K = box_consts(). Same
	 * formulas and order of operations as ../vu/hand0298.c. */
	float dx = K[16].x - aPXZ.x;
	float dz = K[16].z - aPXZ.y;
	float dy = K[16].y - aPY;
	float ux = max(dy - aH, 0.0);
	float uy = max(aPY - K[16].y, 0.0);
	float dx2 = dx * dx;
	float dz2 = dz * dz;
	float d2 = ((dx2 + dz2) + ux * ux) + uy * uy;
	float hidden = (d2 - K[18].x < 0.0) ? 1.0 : 0.0; /* too close: not drawn */
	float kzz = (d2 - K[18].y < 0.0) ? K[18].z : 1.0;

	/* orientation, faces looking at the camera */
	float sn = aSin * K[20].x - 1.0;
	float cs = aCos * K[20].x - 1.0;
	float SA = (dx * cs + dz * sn > 0.0) ? 1.0 : -1.0;
	float SB = (dx * (-sn) + dz * cs > 0.0) ? 1.0 : -1.0;

	/* corners */
	float hw = aW * 0.5;
	float hd = aD * 0.5;
	float3 P = float3(aPXZ.x, aPY, aPXZ.y);
	float3 A = float3(cs, 0.0, sn);
	float3 B = float3(-sn, 0.0, cs);
	float3 ap = P + A * hw;
	float3 am = P - A * hw;
	float3 bp = B * hd;
	float3 H = float3(0.0, aH, 0.0);
	float3 c1 = ap + bp;
	float3 c2 = ap - bp;
	float3 c3 = am + bp;
	float3 c4 = am - bp;
	float out8 = outside(c1, K[0], K[1], K[2], K[3]) + outside(c2, K[0], K[1], K[2], K[3]) + outside(c3, K[0], K[1], K[2], K[3]) +
	             outside(c4, K[0], K[1], K[2], K[3]) + outside(c1 + H, K[0], K[1], K[2], K[3]) + outside(c2 + H, K[0], K[1], K[2], K[3]) +
	             outside(c3 + H, K[0], K[1], K[2], K[3]) + outside(c4 + H, K[0], K[1], K[2], K[3]);

	/* this vertex's corner */
	float sa = (aSel.x == 0.0) ? SA : aSel.x;
	float sb = (aSel.y == 0.0) ? SB : aSel.y;
	float3 cb = (sa > 0.0) ? ((sb > 0.0) ? c1 : c2) : ((sb > 0.0) ? c3 : c4);
	float3 c = (aSel.z > 0.0) ? cb + H : cb;

	/* projection: XYZ2 in 12.4, truncated (positive coordinates) */
	float4 cl = K[0] * c.x + K[1] * c.y + K[2] * c.z + K[3];
	float4 sc = K[4] * cl.w + K[5] * cl;
	float q = 1.0 / sc.w;
	float X = floor(sc.x * q * 16.0);
	float Y = floor(sc.y * q * 16.0);
	float Z = floor(sc.z * q * kzz * 16.0);

	/* S, T: s0 = o1 * k, s1 = s0 + depth * ts.z, s2 = o0 * k, s3 = s2 + width * ts.x */
	float s0 = aSo1 * K[17].w;
	float s2 = aSo0 * K[17].w;
	float s1 = s0 + aD * K[17].z;
	float s3 = s2 + aW * K[17].x;
	float t0 = K[20].y;
	float t1 = aH * K[17].y + t0;
	float S = aSt.x * s0 + aSt.y * s1 + aSt.z * s2 + aSt.w * s3;
	float T = (aSel.z > 0.0) ? t1 : t0;

	/* colour: lights on the face normal + height gradient, fog on the +a face */
	float4 na = K[6] * cs + K[7] * sn;
	float4 nb = K[6] * (-sn) + K[7] * cs;
	float4 la = light((SA > 0.0) ? na : -na, K[8], K[9], K[10], K[11]);
	float4 lb = light((SB > 0.0) ? nb : -nb, K[8], K[9], K[10], K[11]);
	float4 gb = K[13] + K[12] * min(aPY, K[19].w);
	float4 gt = K[13] + K[12] * min(aPY + aH, K[19].w);
	float dist = sqrt(max((dx2 + dy * dy) + K[18].w * dz2, -((dx2 + dy * dy) + K[18].w * dz2)));
	float fog = min(max((dist - K[19].x) * K[19].y, 0.0), K[19].z);
	float4 ca = la + ((aSel.z > 0.0) ? gt : gb);
	ca = (SA > 0.0) ? ca + (K[14] - ca) * fog : ca;
	float4 cbc = lb + ((aSel.z > 0.0) ? gt : gb);
	float4 col = (aSel.w == 0.0) ? ca : ((aSel.w == 1.0) ? cbc : K[15]);
	float4 rgb = min(max(col, float4(0.0, 0.0, 0.0, 0.0)), float4(255.0, 255.0, 255.0, 255.0));
	oCol = float4(floor(rgb.x), floor(rgb.y), floor(rgb.z), 255.0) / 255.0;

	/* what the GS gets: S*q, T*q, q (the top: 0, 0, 1), XYZ2 with w = 1;
	 * a box too close, or with a corner outside, collapses to a point */
	oSTQ = (aSel.w == 2.0) ? float3(0.0, 0.0, 1.0) : float3(S * q, T * q, q);
	float gone = hidden + out8;
	oPos = (gone > 0.0) ? float4(-2.0, -2.0, 0.0, 1.0) : float4(X * 0.0625 * K[21].x + K[21].y, Y * 0.0625 * K[21].z + K[21].w, Z * K[22].z, 1.0);
