# Jitter_Optimize.cpp of the port with, beside each rewritten pass, the original
# one: both run on every block compiled and must give the same statements.
import re
new = open('../../../upstream/Play-vita/deps/CodeGen/src/Jitter_Optimize.cpp').read()
old = open('Jitter_Optimize.orig.cpp').read()
def cut(t, sig):
    i = t.index(sig); return i, t.index('\n}\n', i) + 3
names = {'ConstantPropagation': 'StatementList', 'CommonExpressionElimination': 'VERSIONED_STATEMENT_LIST', 'DeadcodeElimination': 'VERSIONED_STATEMENT_LIST'}
out = '''
#include <sstream>
#include <cstdio>
#include <chrono>
static std::string Dump(const StatementList& l) { std::ostringstream s; DumpStatementList(s, l); for(auto& x : l) x.VisitOperands([&](const SymbolRefPtr& r, bool) { s << r->GetVersion() << ' '; }); return s.str(); }
struct PassStats { const char* name; unsigned long runs, bad; double oldTime, newTime; };
static PassStats g_stats[4];
static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static struct AtEnd { ~AtEnd() {} } g_atEnd;
extern "C" void JitCheckReport() { for(auto& s : g_stats) fprintf(stderr, "[JITCHECK] %s: %lu runs, %lu different, original %.2f s, new %.2f s\\n", s.name, s.runs, s.bad, s.oldTime, s.newTime); }
'''
for k, (n, ty) in enumerate(names.items()):
    i, j = cut(new, 'bool CJitter::%s(' % n)
    fast = new[i:j].replace('CJitter::' + n, 'CJitter::' + n + 'New')
    a, b = cut(old, 'bool CJitter::%s(' % n)
    slow = old[a:b].replace('CJitter::' + n, 'CJitter::' + n + 'Old')
    st = '.statements' if ty.startswith('V') else ''
    new = new[:i] + fast + slow + '''bool CJitter::%s(%s& list)
{
	auto copy = list;
	double t0 = Now();
	bool c1 = %sOld(copy);
	double t1 = Now();
	bool c2 = %sNew(list);
	double t2 = Now();
	auto& s = g_stats[%d];
	s.name = "%s", s.runs++, s.oldTime += t1 - t0, s.newTime += t2 - t1;
	if(c1 != c2 || Dump(copy%s) != Dump(list%s))
	{
		if(s.bad++ < 2) fprintf(stderr, "[JITCHECK] DIFFERENT %s (%%d %%d)\\nOLD\\n%%s\\nNEW\\n%%s\\n", c1, c2, Dump(copy%s).c_str(), Dump(list%s).c_str());
	}
	return c2;
}
''' % (n, ty, n, n, k, n, st, st, n, st, st) + new[j:]
new = new.replace('using namespace Jitter;\n', 'using namespace Jitter;\n' + out, 1)
# CoalesceTemporaries returns nothing and works on a whole basic block
n = 'CoalesceTemporaries'
i, j = cut(new, 'void CJitter::%s(' % n); a, b = cut(old, 'void CJitter::%s(' % n)
new = new[:i] + new[i:j].replace('CJitter::' + n, 'CJitter::' + n + 'New') + old[a:b].replace('CJitter::' + n, 'CJitter::' + n + 'Old') + '''void CJitter::CoalesceTemporaries(BASIC_BLOCK& block)
{
	auto before = block.statements;
	double t0 = Now();
	CoalesceTemporariesOld(block);
	double t1 = Now();
	auto slow = block.statements;
	block.statements = before;
	double t2 = Now();
	CoalesceTemporariesNew(block);
	auto& s = g_stats[3];
	s.name = "CoalesceTemporaries", s.runs++, s.oldTime += t1 - t0, s.newTime += Now() - t2;
	if(Dump(slow) != Dump(block.statements) && s.bad++ < 2) fprintf(stderr, "[JITCHECK] DIFFERENT CoalesceTemporaries\\nOLD\\n%s\\nNEW\\n%s\\n", Dump(slow).c_str(), Dump(block.statements).c_str());
}
''' + new[j:]
open('gen_Optimize.cpp', 'w').write(new)
h = open('../../../upstream/Play-vita/deps/CodeGen/include/Jitter.h').read().replace('\r\n', '\n')
for n, ty in names.items():
    h, c = re.subn(r'(\t\tbool %s\()([^)]*)\);' % n, r'\1\2);\n\t\tbool %sNew(\2);\n\t\tbool %sOld(\2);' % (n, n), h); assert c == 1, n
h, c = re.subn(r'(\t\tvoid CoalesceTemporaries\()([^)]*)\);', r'\1\2);\n\t\tvoid CoalesceTemporariesNew(\2);\n\t\tvoid CoalesceTemporariesOld(\2);', h); assert c == 1
open('inc/Jitter.h', 'w').write(h)
