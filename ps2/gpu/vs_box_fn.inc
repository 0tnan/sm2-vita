/* Helpers of vs_box.inc (Cg, and C++ for the Mac check). */

/* 1 if the point leaves the clip volume (|x|, |y| or |z| > |w|, as the
 * VU's CLIP), else 0 */
float outside(float3 c, float4 m0, float4 m1, float4 m2, float4 m3)
{
	float4 cl = m0 * c.x + m1 * c.y + m2 * c.z + m3;
	float aw = max(cl.w, -cl.w);
	return (max(cl.x, -cl.x) > aw || max(cl.y, -cl.y) > aw || max(cl.z, -cl.z) > aw) ? 1.0 : 0.0;
}

/* lights on max(normal, 0), in the VU's order */
float4 light(float4 n, float4 l0, float4 l1, float4 l2, float4 l3)
{
	float4 p = max(n, float4(0.0, 0.0, 0.0, 0.0));
	return l0 * p.x + l1 * p.y + l2 * p.z + l3 * p.w;
}
