// The translated block for these instructions, if there is one (included at the end of the generated file)
#include <algorithm>
#include <iterator>

IopBlockFunction IopBlockFind(CMIPS& context, uint32 begin, uint32 count)
{
	auto end = std::end(BLOCKS);
	for(auto b = std::lower_bound(std::begin(BLOCKS), end, begin, [](const IOP_BLOCK& x, uint32 v) { return x.begin < v; }); b != end && b->begin == begin; b++)
	{
		if(b->count != count) continue;
		uint32 i = 0;
		while(i < count && context.m_pMemoryMap->GetInstruction(begin + i * 4) == WORDS[b->words + i]) i++;
		if(i == count) return b->function;
	}
	return nullptr;
}
