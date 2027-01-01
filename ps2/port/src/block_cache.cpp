#include "block_cache.h"
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

void HostLog(const char*, ...);
extern "C" const char g_buildId[]; // made by vpk.sh: the code calls functions of this very executable

static const uint32_t FILE_MAGIC = 0x4A334D53, ENTRY_MAGIC = 0x4B4C4253, KEEP = 12 * 1024 * 1024;
static const char* const PACKAGE = "app0:jit.bin";
#include "bench.h"
#define CARD (g_dataDir + "/jit.bin").c_str()

struct HEADER
{
	uint32_t magic, entrySize;
	char build[40];
};
static std::unordered_map<uint64_t, const BLOCK_CACHE_ENTRY*> g_entries;
static std::mutex g_mutex; // for g_pending
static std::vector<uint8_t> g_pending;
static int64_t g_end = -1; // where the next blocks go in the card's file, -1: not usable
static BLOCK_CACHE_STATS g_stats;

static uint64_t Short(const uint32_t key[4]) { return key[0] | static_cast<uint64_t>(key[1]) << 32; }

// adds delta to each address held by the code
static void Relocate(uint8_t* code, const uint32_t* refs, uint32_t count, uint32_t delta)
{
	for(uint32_t i = 0; i < count; i++)
	{
		uint8_t* at = code + (refs[i] & ~BLOCK_CACHE_REF_MOVW);
		uint32_t w[2];
		if(refs[i] & BLOCK_CACHE_REF_MOVW)
		{
			auto get = [](uint32_t op) { return (op >> 4 & 0xF000) | (op & 0xFFF); };
			auto put = [](uint32_t op, uint32_t v) { return (op & 0xFFF0F000) | (v & 0xF000) << 4 | (v & 0xFFF); };
			memcpy(w, at, 8);
			uint32_t v = (get(w[0]) | get(w[1]) << 16) + delta;
			w[0] = put(w[0], v & 0xFFFF), w[1] = put(w[1], v >> 16);
			memcpy(at, w, 8);
		}
		else
		{
			memcpy(w, at, 4);
			w[0] += delta;
			memcpy(at, w, 4);
		}
	}
}

static uint32_t Here() { return reinterpret_cast<uint32_t>(&HostBlockFind); }

// size of what follows the entry
static int64_t Payload(const BLOCK_CACHE_ENTRY& e) { return ((static_cast<int64_t>(e.codeSize) + 3) & ~3) + static_cast<int64_t>(e.refs) * 4; }

static uint32_t Sum(const void* code, size_t size)
{
	uint32_t h = 0x811C9DC5, w = 0;
	auto p = static_cast<const uint8_t*>(code);
	for(size_t i = 0; i < size; i += 4)
	{
		w = 0;
		memcpy(&w, p + i, size - i < 4 ? size - i : 4);
		h = (h ^ w) * 0x01000193;
	}
	return h;
}

static HEADER MakeHeader()
{
	HEADER h = {FILE_MAGIC, sizeof(BLOCK_CACHE_ENTRY), {}};
	strncpy(h.build, g_buildId, sizeof(h.build) - 1);
	return h;
}

// -> end of the last good entry, 0 if the file is missing or from another build
static int64_t Load(const char* path)
{
	SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
	if(fd < 0) return 0;
	int64_t size = sceIoLseek(fd, 0, SCE_SEEK_END), good = 0;
	sceIoLseek(fd, 0, SCE_SEEK_SET);
	uint8_t* data = size >= static_cast<int64_t>(sizeof(HEADER)) && size <= KEEP ? static_cast<uint8_t*>(malloc(size)) : nullptr;
	if(data)
	{
		int64_t got = 0;
		while(got < size)
		{
			int n = sceIoRead(fd, data + got, size - got > 0x40000 ? 0x40000 : size - got);
			if(n <= 0) break;
			got += n;
		}
		HEADER want = MakeHeader();
		if(got == size && !memcmp(data, &want, sizeof(want)))
		{
			good = sizeof(HEADER);
			while(good + static_cast<int64_t>(sizeof(BLOCK_CACHE_ENTRY)) <= size)
			{
				auto e = reinterpret_cast<const BLOCK_CACHE_ENTRY*>(data + good);
				int64_t next = good + sizeof(BLOCK_CACHE_ENTRY) + Payload(*e);
				if(e->magic != ENTRY_MAGIC || e->codeSize > 0x100000 || e->refs > 0x10000 || next > size || Sum(e + 1, Payload(*e)) != e->sum) break;
				g_entries.emplace(Short(e->key), e);
				g_stats.loaded++;
				good = next;
			}
		}
		if(good <= static_cast<int64_t>(sizeof(HEADER))) free(data); // nothing points into it
	}
	sceIoClose(fd);
	HostLog("[CACHE] %s: %u KB%s, %u blocks so far", path, static_cast<unsigned>(size / 1024), good ? "" : " of another version, ignored", g_stats.loaded);
	return good;
}

void HostBlockLoad()
{
	g_entries.reserve(16384);
	Load(PACKAGE);
	g_end = Load(CARD);
	if(g_end) return;
	SceUID fd = sceIoOpen(CARD, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	HEADER h = MakeHeader();
	g_end = fd >= 0 && sceIoWrite(fd, &h, sizeof(h)) == sizeof(h) ? static_cast<int64_t>(sizeof(h)) : -1;
	if(fd >= 0) sceIoClose(fd);
}

const BLOCK_CACHE_ENTRY* HostBlockFind(const uint32_t key[4])
{
	auto it = g_entries.find(Short(key));
	if(it == g_entries.end() || memcmp(it->second->key, key, 16)) return nullptr;
	g_stats.found++;
	return it->second;
}

void HostBlockAdd(const uint32_t key[4], uint32_t flags, const uint32_t links[2], const void* code, size_t size, const std::vector<uint32_t>& refs)
{
	g_stats.added++;
	std::vector<uint8_t> data(((size + 3) & ~static_cast<size_t>(3)) + refs.size() * 4);
	memcpy(data.data(), code, size);
	memcpy(data.data() + data.size() - refs.size() * 4, refs.data(), refs.size() * 4);
	Relocate(data.data(), refs.data(), refs.size(), 0u - Here());
	BLOCK_CACHE_ENTRY e = {ENTRY_MAGIC, {key[0], key[1], key[2], key[3]}, Sum(data.data(), data.size()), flags, {links[0], links[1]}, static_cast<uint32_t>(size), static_cast<uint32_t>(refs.size())};
	std::lock_guard<std::mutex> lock(g_mutex);
	if(g_end < 0 || g_end + g_pending.size() + sizeof(e) + data.size() > KEEP) return;
	auto p = reinterpret_cast<const uint8_t*>(&e);
	g_pending.insert(g_pending.end(), p, p + sizeof(e));
	g_pending.insert(g_pending.end(), data.begin(), data.end());
}

static std::vector<uint32_t> g_missed;
void HostBlockMissed(uint32_t kind, uint32_t address, uint32_t hints, const uint32_t* code, size_t count)
{
	std::lock_guard<std::mutex> lock(g_mutex);
	if(g_missed.size() + count > 100000) return;
	for(uint32_t v : {kind, address, hints, static_cast<uint32_t>(count)}) g_missed.push_back(v);
	g_missed.insert(g_missed.end(), code, code + count);
}

const void* HostBlockCode(const BLOCK_CACHE_ENTRY& e, std::vector<uint32_t>& buffer)
{
	auto words = reinterpret_cast<const uint32_t*>(&e + 1);
	uint32_t count = (e.codeSize + 3) / 4;
	buffer.assign(words, words + count);
	Relocate(reinterpret_cast<uint8_t*>(buffer.data()), words + count, e.refs, Here());
	return buffer.data();
}

void HostBlockFlush()
{
	std::vector<uint8_t> data;
	int64_t end;
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		data.swap(g_pending);
		end = g_end;
		if(g_end >= 0) g_end += data.size();
	}
	std::vector<uint32_t> missed;
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		missed.swap(g_missed);
	}
	static size_t kept = 0;
	if(!missed.empty() && kept < 1 << 20)
	{
		SceUID fd = sceIoOpen((g_dataDir + "/blocs-neufs.bin").c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
		if(fd >= 0) sceIoWrite(fd, missed.data(), missed.size() * 4), sceIoClose(fd);
		kept += missed.size() * 4;
	}
	if(data.empty() || end < 0) return;
	SceUID fd = sceIoOpen(CARD, SCE_O_WRONLY, 0666);
	bool ok = fd >= 0 && sceIoLseek(fd, end, SCE_SEEK_SET) == end;
	for(size_t done = 0; ok && done < data.size();)
	{
		int n = sceIoWrite(fd, data.data() + done, data.size() - done > 0x10000 ? 0x10000 : data.size() - done);
		if(n <= 0) ok = false;
		else done += n;
	}
	if(fd >= 0) sceIoClose(fd);
	if(!ok)
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		g_end = -1; // card full or gone: stop there, what is written stays valid
		HostLog("[CACHE] cannot write %s", CARD);
	}
}

BLOCK_CACHE_STATS HostBlockStats() { return g_stats; }
