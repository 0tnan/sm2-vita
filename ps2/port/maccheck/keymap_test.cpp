// CKeyMap against std::unordered_map : clang++ -std=c++20 -O2 -fsanitize=address keymap_test.cpp && ./a.out
#include "../src/key_map.h"
#include <cstdio>
#include <memory>
#include <random>
#include <unordered_map>
int main()
{
	std::mt19937_64 r(1);
	CKeyMap<unsigned long long, std::unique_ptr<int>> m; std::unordered_map<unsigned long long, int> u;
	std::vector<unsigned long long> keys;
	for(int i = 0; i < 6000; i++) keys.push_back(i % 3 ? r() : r() % 50);
	for(int step = 0; step < 400000; step++)
	{
		auto k = keys[r() % keys.size()]; int what = r() % 1000;
		if(what < 500) { auto& v = m[k]; if(!v) v = std::make_unique<int>(0); *v = step; u[k] = step; }
		else if(what < 998) { auto v = m.Find(k); auto w = u.find(k); if((v != nullptr) != (w != u.end()) || (v && **v != w->second)) return printf("wrong at %d\n", step), 1; }
		else if(what == 998) { int d = 2 + r() % 5; m.RemoveIf([&](auto& v) { return *v % d == 0; }); std::erase_if(u, [&](auto& p) { return p.second % d == 0; }); }
		else if(r() % 20 == 0) m.clear(), u.clear();
		if(m.size() != u.size()) return printf("sizes at %d: %u %zu\n", step, m.size(), u.size()), 1;
	}
	unsigned n = 0; long long s = 0, t = 0; m.ForEach([&](auto& v) { n++, s += *v; }); for(auto& p : u) t += p.second;
	printf("%s: %u values\n", n == u.size() && s == t ? "ok" : "WRONG", n);
}
