import sys,re
S=sys.argv[1]; fn=S+'/why/src/GSH_Gxm.cpp'; t=open(fn).read()
k=t.index('CGSHandler::FactoryFunction CGSH_Gxm::GetFactoryFunction()')
t=t[:k]+'''#include <map>
#include <string>
static std::string g_whyFrom; static std::map<std::string, std::pair<unsigned, unsigned long long>> g_why;
static void Why(const std::string& s, unsigned long long bytes) { auto& w = g_why[s]; w.first++; w.second += bytes; }
void WhyPrint(unsigned images) { for(auto& [k, v] : g_why) fprintf(stderr, "[WHY] %8.1f times %9.0f bytes a picture: %s\\n", double(v.first) / images, double(v.second) / images, k.c_str()); }
'''+t[k:]
def rep(a,b):
    global t
    assert t.count(a)==1,(t.count(a),a); t=t.replace(a,b)
rep('void CGSH_Gxm::StoreBlock(uint32 block)\n{','''void CGSH_Gxm::StoreBlock(uint32 block)
{
	{ auto& rr = m_records[m_owner[block]]; char z[160]; snprintf(z, 160, "store: %s: psm %02X %s%s %ux%u", g_whyFrom.c_str(), (int)rr.content->psm, rr.whole ? "whole" : "partial", rr.colors ? " converted" : "", rr.whole ? 0 : rr.content->w, rr.whole ? 0 : rr.content->h); Why(z, rr.whole ? 256 : rr.content->bytes); }''')
L=t.split('\n')
for i,l in enumerate(L):
    m=re.match(r'^(\t+(?:else |if\([^;{]*\) )?)(Touch(?:Pixels|Range|Block)\(.*)$',l)
    if m and not re.search(r'for\(|return',l): L[i]=m[1]+'g_whyFrom = "%s", '%re.sub(r'[^A-Za-z0-9 ,/*.+>-]','',m[2])[:46]+m[2]
t='\n'.join(L)
a='if(length == m_trxCtx.nRealSize && TransferContent(blt, x, y, w, reg.nRRH, data, length)) return;'
rep(a,a+'\n\t\t{ char z[160]; snprintf(z, 160, "plain upload: psm %02X %dx%d at %d,%d, %s", (int)blt.nDstPsm, (int)w, (int)reg.nRRH, (int)x, (int)y, length == m_trxCtx.nRealSize ? "whole" : "first piece"); Why(z, length); }\n')
rep('void CGSH_Gxm::FlipImpl(const DISPLAY_INFO& info)\n{','void CGSH_Gxm::FlipImpl(const DISPLAY_INFO& info)\n{\n\tif(static unsigned n = 0; ++n % 60 == 0) WhyPrint(n);')
rep('''	// the batch being built may use what was there
	Flush();''','''	{ char z[160]; snprintf(z, 160, "new upload: psm %02X %ux%u, %s, %s", (int)psm, w, h, samePlace ? "same place" : "other place", WholeBlocks(psm == PSMCT24 ? PSMCT32 : psm, x, y, w, h) ? "whole" : "PARTIAL"); Why(z, bytes); }
	// the batch being built may use what was there
	Flush();''')
open(fn,'w').write(t)
