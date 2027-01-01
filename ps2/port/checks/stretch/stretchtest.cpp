// stretchtest [in.wav speed out.wav] : the time stretching, on made up sounds, or on a file played at "speed"
#include "../../src/stretch.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
typedef std::vector<int16_t> Snd;

// The console: the machine makes "speed" * 44100 frames a second, by bursts of "burst" ms; the sound thread takes 1024 at a time.
static Snd Play(const Snd& in, float (*speedAt)(double t), double burst, int* holes, double* us)
{
	static CStretch s; s.Reset(); CStretchPace pace;
	Snd out, ring; size_t from = 0; double due = 0, t = 0, burstAt = 0; bool playing = false; *holes = 0; double spent = 0; long pulls = 0;
	uint32_t made = 0;
	while(from < in.size() / 2)
	{
		double dt = 1024 / 44100.0; t += dt; due += dt * speedAt(t) * 44100;
		if(t >= burstAt)
		{
			size_t n = std::min<size_t>(due, in.size() / 2 - from); ring.insert(ring.end(), in.begin() + 2 * from, in.begin() + 2 * (from + n));
			from += n, due -= n, made += n; burstAt += burst / 1000; if(n == 0) break;
		}
		auto held = [&] { return s.Held() + int(ring.size() / 2); };
		int16_t block[2048];
		if(!playing && held() >= CStretchPace::TARGET) { playing = true; pace.Restart(held()); made = 0; }
		float speed = playing ? pace.Next(made, 1024, held()) : 1; if(playing) made = 0;
		auto c0 = std::chrono::steady_clock::now();
		for(int k = 0; k < 2; k++)
		{
			int n = std::min<int>(ring.size() / 2, std::min<int>(s.Room(), 2048));
			memcpy(s.End(), ring.data(), n * 4), s.Added(n), ring.erase(ring.begin(), ring.begin() + 2 * n);
			if(playing && s.Ready()) s.Pull(block + k * 1024, speed), pulls++;
			else { if(playing) ++*holes; s.Fade(block + k * 1024); playing = false; }
		}
		spent += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - c0).count();
		out.insert(out.end(), block, block + 2048);
	}
	*us = spent / std::max(1L, pulls);
	return out;
}
static double Freq(const Snd& s, size_t a, size_t b) { long n = 0; for(size_t i = a + 1; i < b; i++) n += (s[2 * i - 2] < 0) != (s[2 * i] < 0); return n / 2.0 / ((b - a) / 44100.0); }
static double Rms(const Snd& s, size_t a, size_t b) { double e = 0; for(size_t i = a; i < b; i++) e += double(s[2 * i]) * s[2 * i]; return sqrt(e / (b - a)); }
int main(int argc, char** argv)
{
	int holes; double us;
	if(argc == 4)
	{
		static float sp; sp = atof(argv[2]);
		FILE* f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); long n = ftell(f) - 44; uint8_t h[44]; rewind(f); fread(h, 1, 44, f); Snd in(n / 2); fread(in.data(), 2, n / 2, f); fclose(f);
		Snd out = Play(in, [](double) { return sp; }, 40, &holes, &us);
		uint32_t bytes = out.size() * 2, riff = bytes + 36; memcpy(h + 4, &riff, 4), memcpy(h + 40, &bytes, 4);
		f = fopen(argv[3], "wb"); fwrite(h, 1, 44, f); fwrite(out.data(), 2, out.size(), f); fclose(f);
		printf("%.1f s -> %.1f s, %d holes, %.1f us a piece\n", in.size() / 88200.0, out.size() / 88200.0, holes, us);
		return 0;
	}
	Snd tone(2 * 44100 * 12), chord = tone;
	for(size_t i = 0; i < tone.size() / 2; i++)
	{
		tone[2 * i] = tone[2 * i + 1] = 8000 * sin(6.2831853 * 440 * i / 44100);
		double v = 0; for(double q : {110.0, 277.2, 329.6, 523.3}) v += 4000 * sin(6.2831853 * q * i / 44100 + q);
		chord[2 * i] = chord[2 * i + 1] = v;
	}
	struct { const char* name; float (*f)(double); } speeds[] = {
		{"1.00", [](double) { return 1.0f; }}, {"0.84", [](double) { return 0.84f; }}, {"0.60", [](double) { return 0.6f; }}, {"0.40", [](double) { return 0.4f; }},
		{"moving 0.6-1", [](double t) { return float(0.8 + 0.2 * sin(t * 2)); }}};
	for(double burst : {23.0, 80.0, 110.0})
		for(auto& s : speeds)
		{
			Snd a = Play(tone, s.f, burst, &holes, &us); size_t q = a.size() / 2;
			printf("tone  %-13s bursts %2.0f ms: %5.1f s, %d holes, %6.1f Hz, level %4.0f (5657), %.1f us\n", s.name, burst, q / 44100.0, holes, Freq(a, q / 4, q * 3 / 4), Rms(a, q / 4, q * 3 / 4), us);
			Snd b = Play(chord, s.f, burst, &holes, &us); q = b.size() / 2;
			printf("chord %-13s bursts %2.0f ms: %5.1f s, %d holes, level %4.0f (5657)", s.name, burst, q / 44100.0, holes, Rms(b, q / 4, q * 3 / 4));
			if(s.name[0] == '1') { long diff = 0; size_t lead = 0; while(lead < q && !b[2 * lead]) lead++; size_t best = 0; for(size_t o = 0; o < 30000 && !best; o++) { bool same = true; for(int i = 0; i < 400 && same; i++) same = b[2 * (100000 + i)] == chord[2 * (100000 - 12000 + o + i)]; if(same) best = o + 1; } for(size_t i = 100000; best && i < 300000; i++) diff += b[2 * i] != chord[2 * (i - 12000 + best - 1)]; printf(", untouched: %s", best && !diff ? "yes" : "NO"); }
			puts("");
		}
}
