// The GS queue between two real threads: order, contents, waits, full queue, sleeps.
#include "gs/GsCommandQueue.h"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
int main(int argc, char** argv)
{
	uint32 rounds = argc > 1 ? atoi(argv[1]) : 300;
	auto queue = std::make_unique<CGsCommandQueue>();
	auto& q = *queue;
	std::atomic<bool> stop{false};
	uint64 next = 0, bad = 0, sum = 0;
	std::minstd_rand slow(7);
	std::thread worker([&] { while(!stop) { q.Wait(); while(q.IsPending()) { q.RunOne(); if(slow() % 3000 == 0) std::this_thread::sleep_for(std::chrono::microseconds(300)); } } });
	std::minstd_rand r(1);
	std::vector<uint8> image(3 << 20);
	uint64 sent = 0, images = 0, bytes = 0;
	auto start = std::chrono::steady_clock::now();
	for(uint32 k = 0; k < rounds; k++)
	{
		uint32 n = r() % 6000;
		for(uint32 i = 0; i < n; i++)
		{
			uint32 what = r() % 16;
			if(what < 9) q.Post([&, id = sent++] { bad += next++ != id; });
			else if(what == 9) { std::array<uint64, 12> big; big.fill(sent); q.Post([&, big, id = sent++] { bad += next++ != id || big[11] != id; }); }
			else
			{
				uint32 length = r() % 512 == 0 ? r() % (3 << 20) : r() % 3 ? 1024 : r() % 20000;
				uint8 seed = r();
				for(uint32 j = 0; j < length; j += 61) image[j] = seed + j;
				images++, bytes += length;
				q.PostData(image.data(), length, 16, [&, seed, id = static_cast<uint32>(sent++)](const uint8* p, uint32 length) {
					bad += static_cast<uint32>(next++) != id;
					for(uint32 j = 0; j < length; j += 61) bad += p[j] != static_cast<uint8>(seed + j);
					for(uint32 j = 0; j < 16; j++) bad += p[length + j] != 0;
				});
			}
			if(r() % 2000 == 0) std::this_thread::sleep_for(std::chrono::microseconds(r() % 400));
		}
		bool ran = false;
		q.PostAndWait([&, id = sent++] { bad += next++ != id; ran = true; });
		bad += !ran || next != sent;
	}
	q.Post([&] { stop = true; }, true);
	worker.join();
	printf("queue: %llu commands (%llu images, %llu MB), %llu bad, %u wake ups, %u waits, %.1f s\n", (unsigned long long)sent, (unsigned long long)images, (unsigned long long)(bytes >> 20), (unsigned long long)bad, q.stats.wakes.load(), q.stats.syncs.load(),
	       std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
	return bad != 0;
}
