/* Accesses out of RAM: through the page table (scratchpad, mirrors of the RAM), then the host (hardware).
 * To be included once, in the file that defines ee_tab. */
#define EE_FAR(a) __extension__({ uint32_t a_ = (a); uintptr_t p_ = EE_PAGE(a_); p_ ? (char*)(p_ + a_) : (char*)0; })
uint32_t ee_far_r8(uint32_t a)
{
	const char* p = EE_FAR(a);
	return p ? *(const uint8_t*)p : ee_slow_r8(ee_s, a);
}
void ee_far_w8(uint32_t a, uint32_t v)
{
	char* p = EE_FAR(a);
	if(p) *(uint8_t*)p = (uint8_t)v;
	else ee_slow_w8(ee_s, a, v);
}
uint32_t ee_far_r16(uint32_t a)
{
	const char* p = EE_FAR(a);
	return p ? *(const ee_u16a*)p : ee_slow_r16(ee_s, a);
}
void ee_far_w16(uint32_t a, uint32_t v)
{
	char* p = EE_FAR(a);
	if(p) *(ee_u16a*)p = (ee_u16a)v;
	else ee_slow_w16(ee_s, a, v);
}
uint32_t ee_far_r32(uint32_t a)
{
	const char* p = EE_FAR(a);
	return p ? *(const ee_u32a*)p : ee_slow_r32(ee_s, a);
}
void ee_far_w32(uint32_t a, uint32_t v)
{
	char* p = EE_FAR(a);
	if(p) *(ee_u32a*)p = (ee_u32a)v;
	else ee_slow_w32(ee_s, a, v);
}
uint64_t ee_far_r64(uint32_t a)
{
	const char* p = EE_FAR(a);
	return p ? *(const ee_u64a*)p : ee_slow_r64(ee_s, a);
}
void ee_far_w64(uint32_t a, uint64_t v)
{
	char* p = EE_FAR(a);
	if(p) *(ee_u64a*)p = (ee_u64a)v;
	else ee_slow_w64(ee_s, a, v);
}
void ee_far_r128(uint32_t a, ee_q* v)
{
	const char* p = EE_FAR(a);
	if(p) memcpy(v, p, 16);
	else ee_slow_r128(ee_s, a, v);
}
void ee_far_w128(uint32_t a, const ee_q* v)
{
	char* p = EE_FAR(a);
	if(p) memcpy(p, v, 16);
	else ee_slow_w128(ee_s, a, v);
}
