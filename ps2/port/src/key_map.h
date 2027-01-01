// A map by key, for what is looked for hundreds of times per picture. std::unordered_map divides for each search, and
// the Cortex-A9 has no instruction for that. The keys are hashes, or small numbers; one value is not one: ~0.
#pragma once
#include <utility>
#include <vector>

template <typename KEY, typename VALUE>
class CKeyMap
{
public:
	VALUE* Find(KEY key)
	{
		if(!m_count) return nullptr;
		for(unsigned i = Place(key);; i = (i + 1) & m_mask)
		{
			if(m_keys[i] == key) return &m_values[i];
			if(m_keys[i] == NONE) return nullptr;
		}
	}
	bool Has(KEY key) { return Find(key) != nullptr; }

	// made if it is not there; good until the next one is
	VALUE& operator[](KEY key)
	{
		if(auto value = Find(key)) return *value;
		if((m_count + 1) * 2 > m_keys.size()) Resize(m_keys.empty() ? 64 : m_keys.size() * 2);
		return *Add(key);
	}
	unsigned size() const { return m_count; }

	void clear()
	{
		m_keys.clear(), m_values.clear();
		m_count = m_mask = 0;
	}
	template <typename FUNCTION>
	void ForEach(FUNCTION&& f)
	{
		for(unsigned i = 0; i < m_keys.size(); i++)
			if(m_keys[i] != NONE) f(m_values[i]);
	}
	template <typename FUNCTION>
	void RemoveIf(FUNCTION&& f)
	{
		unsigned removed = 0;
		for(unsigned i = 0; i < m_keys.size(); i++)
			if(m_keys[i] != NONE && f(m_values[i])) m_keys[i] = NONE, m_values[i] = VALUE(), removed++;
		m_count -= removed;
		if(removed) Resize(m_keys.size()); // no holes
	}

private:
	static constexpr KEY NONE = ~KEY(0);
	unsigned Place(KEY key) const
	{
		const unsigned folded = static_cast<unsigned>(key) ^ static_cast<unsigned>(static_cast<unsigned long long>(key) >> 32);
		return (folded * 0x9E3779B1u >> 8) & m_mask;
	}
	VALUE* Add(KEY key)
	{
		unsigned i = Place(key);
		while(m_keys[i] != NONE) i = (i + 1) & m_mask;
		m_keys[i] = key;
		m_count++;
		return &m_values[i];
	}
	void Resize(unsigned size)
	{
		std::vector<KEY> keys(size, NONE);
		std::vector<VALUE> values(size);
		keys.swap(m_keys), values.swap(m_values);
		m_mask = size - 1, m_count = 0;
		for(unsigned i = 0; i < keys.size(); i++)
			if(keys[i] != NONE) *Add(keys[i]) = std::move(values[i]);
	}

	std::vector<KEY> m_keys;
	std::vector<VALUE> m_values;
	unsigned m_count = 0, m_mask = 0;
};
