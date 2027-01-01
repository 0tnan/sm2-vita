# Play!'s BasicBlock.cpp, noting every IOP and VU block it compiles (BLOCS=file)
t = open('../../../upstream/Play/Source/BasicBlock.cpp', newline='').read().replace('\r\n', '\n')
a = 'void CBasicBlock::Compile()\n{\n'
assert t.count(a) == 1
t = t.replace(a, a + '''	if(!IsEmpty() && (m_category == BLOCK_CATEGORY_PS2_IOP || m_category == BLOCK_CATEGORY_PS2_VU))
	{
		static FILE* f = getenv("BLOCS") ? fopen(getenv("BLOCS"), "wb") : nullptr;
		uint32 kind = m_category == BLOCK_CATEGORY_PS2_IOP ? 0 : m_context.m_pMemoryMap->GetInstructionMap(m_begin)->nEnd < 0x2000 ? 1 : 2;
		std::vector<uint32> r = {kind, m_begin, m_blockCompileHints, (m_end - m_begin) / 4 + 1};
		for(uint32 a = m_begin; a <= m_end; a += 4) r.push_back(m_context.m_pMemoryMap->GetInstruction(a));
		if(f) fwrite(r.data(), 4, r.size(), f), fflush(f);
	}
''').replace('#include "BasicBlock.h"\n', '#include "BasicBlock.h"\n#include <cstdio>\n#include <cstdlib>\n#include <vector>\n', 1)
open('gen_BasicBlock.cpp', 'w').write(t)
