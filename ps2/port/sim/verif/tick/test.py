# makes old/new translation units in two namespaces out of the real sources
import re,sys
S=__import__('os').environ.get('TMPDIR','/tmp')+'/'; N=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/upstream/Play-vita/Source/'
stub='''#include <cstdint>
#include <cstring>
#include <cassert>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
typedef uint32_t uint32; typedef uint16_t uint16; typedef int32_t int32; typedef uint64_t uint64; typedef uint8_t uint8;
#undef assert
#define assert(x) do { if(!(x)) { printf("assert %s\\n",#x); exit(1);} } while(0)
#define override
struct CLog { static CLog& GetInstance(){static CLog l;return l;} void Print(...){} void Warn(...){} };
namespace PS2 { enum { EE_CLOCK_FREQ=294912000, GS_NTSC_HSYNC_FREQ=15734, GPU_DOT_CLOCK_FREQ=13500000 }; }
struct CGSHandler { uint32 f=15625; uint32 GetCrtHSyncFrequency() const { return f; } };
struct CINTC { enum { INTC_LINE_TIMER0=9 }; uint64 n=0; uint32 seen=0; void AssertLine(uint32 l){ seen|=1u<<l; n=n*31+l; } };
'''
def cut(t):
    t=re.sub(r'#include.*\n|#pragma once\n','',t)
    t=re.sub(r'\nclass \w+;','',t)
    # no archives in the test
    for w in ('LoadState','SaveState'):
        t=re.sub(r'void C\w+::%s\([^{]*\n\{\n.*?\n\}\n'%w,'',t,flags=re.S); t=re.sub(r'\t+void %s\(.*\n'%w,'',t)
    return t
out=stub
for ns,R in (('Old',S+'pre39/Source/'),('New',N)):
    h=cut(open(R+'ee/Timer.h').read()); c=cut(open(R+'ee/Timer.cpp').read())
    out+='namespace %s {\n%s\n%s\n#undef LOG_NAME\n#undef STATE_REGS_XML\n}\n'%(ns,h,c)
    h=cut(open(R+'iop/Iop_RootCounters.h').read()); c=cut(open(R+'iop/Iop_RootCounters.cpp').read()).replace('using namespace Iop;','')
    h=re.sub(r'\bconvertible<uint32>','convertible<uint32>',h)
    I='namespace %s { template<class T> struct convertible { T v() const { T r; memcpy(&r,this,sizeof r); return r; } operator T() const { return v(); } void operator<<=(T x) { memcpy(this,&x,sizeof x); } }; }\n'%ns
    out+=I+'namespace %s { namespace Iop { struct CIntc { enum { LINE_RTC0=4,LINE_RTC1=5,LINE_RTC2=6,LINE_RTC3=14,LINE_RTC4=15,LINE_RTC5=16 }; uint32 seen=0; void AssertLine(uint32 l){ seen|=1u<<l; } };\n%s\n%s\n#undef LOG_NAME\n#undef STATE_REGS_XML\n} }\n'%(ns,re.sub(r'namespace Iop\s*\{(.*)\}\s*$',r'\1',h,flags=re.S),re.sub(r'\bIop::','',c))
out+=open(S+'tick/main.inc').read()
open(S+'tick/t.cpp','w').write(out)
