// The machine runs below the PS2's speed in the city, and so does the sound it makes: 44100 samples played per
// second for 30000 to 40000 made. Played as they come, that is holes. Here they are stretched to fill the time
// without a change of pitch (WSOLA): pieces of 23 ms laid over each other, each one taken near where the time says,
// where the wave looks the most like the one that would have followed.
// At full speed the place that looks the most alike is the following itself: the sound comes out untouched.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define STRETCH_NEON
#endif

class CStretch
{
public:
	static constexpr int HOP = 512;   // frames given by each Pull
	static constexpr int RANGE = 384; // how far around the wanted place (8.7 ms)
	static constexpr int NEED = RANGE + 2 * HOP;
	static constexpr int SIZE = 8192;

	CStretch()
	{
		for(int i = 0; i < HOP; i++) m_fade[i] = 0.5f - 0.5f * cosf(3.14159265f * (i + 0.5f) / static_cast<float>(HOP));
		Reset();
	}

	void Reset() { m_length = 0, m_next = -1, m_wanted = RANGE; }

	// frames (stereo) held and not played yet
	int Held() const { return std::max(0, m_length - static_cast<int>(m_wanted)); }
	bool Ready() const { return m_length >= static_cast<int>(m_wanted) + NEED; }
	int Room() const { return SIZE - m_length; }
	int16_t* End() { return m_in + 2 * m_length; }
	void Added(int frames) { m_length += frames; }

	// HOP frames; "speed": frames taken for each one given. Only when Ready.
	void Pull(int16_t* out, float speed)
	{
		int wanted = static_cast<int>(m_wanted);
		int best = wanted;
		if(m_next < 0)
		{
			for(int i = 0; i < HOP; i++) // from silence
			{
				out[2 * i] = static_cast<int16_t>(m_in[2 * (best + i)] * m_fade[i]);
				out[2 * i + 1] = static_cast<int16_t>(m_in[2 * (best + i) + 1] * m_fade[i]);
			}
		}
		else
		{
			// at full speed there is nothing to look for
			bool follows = std::abs(m_next - wanted) <= RANGE && (speed == 1.0f || Same(m_next));
			best = follows ? m_next : Search(wanted);
			const int16_t *a = m_in + 2 * m_next, *b = m_in + 2 * best;
			if(best == m_next)
				memcpy(out, a, HOP * 4);
			else
				CrossFade(out, a, b, m_fade);
		}
		m_next = best + HOP;
		m_wanted += static_cast<float>(HOP) * speed;
		int drop = std::min(m_next, static_cast<int>(m_wanted) - RANGE);
		if(drop > 0)
		{
			m_length -= drop, m_next -= drop, m_wanted -= drop;
			memmove(m_in, m_in + 2 * drop, m_length * 4);
		}
	}

	// the end before a hole
	void Fade(int16_t* out)
	{
		memset(out, 0, HOP * 4);
		if(m_next >= 0)
			for(int i = 0; i < HOP && m_next + i < m_length; i++)
			{
				out[2 * i] = static_cast<int16_t>(m_in[2 * (m_next + i)] * (1 - m_fade[i]));
				out[2 * i + 1] = static_cast<int16_t>(m_in[2 * (m_next + i) + 1] * (1 - m_fade[i]));
			}
		m_next = -1;
	}

	// from "a" to "b" over HOP frames
	static void CrossFade(int16_t* out, const int16_t* a, const int16_t* b, const float* fade)
	{
#ifdef STRETCH_NEON
		for(int i = 0; i < HOP; i += 4)
		{
			const int16x4x2_t x = vld2_s16(a + 2 * i), y = vld2_s16(b + 2 * i);
			const float32x4_t f = vld1q_f32(fade + i);
			int16x4x2_t z;
			for(int side = 0; side < 2; side++)
			{
				const float32x4_t from = vcvtq_f32_s32(vmovl_s16(x.val[side])), by = vcvtq_f32_s32(vsubl_s16(y.val[side], x.val[side]));
				z.val[side] = vmovn_s32(vcvtq_s32_f32(vaddq_f32(from, vmulq_f32(by, f))));
			}
			vst2_s16(out + 2 * i, z);
		}
#else
		for(int i = 0; i < 2 * HOP; i++) out[i] = static_cast<int16_t>(a[i] + (b[i] - a[i]) * fade[i / 2]);
#endif
	}

private:
	static constexpr int STEP = 4; // of the first search

	// Is the place where the sound goes on by itself still the right one? As long as it lies in the inner half of
	// the range, going on costs nothing and is perfect.
	bool Same(int next) const { return std::abs(next - static_cast<int>(m_wanted)) <= RANGE / 2; }

	// How much "a" and "b" go together: the sum of a * b (count: a multiple of 16)
	static int32_t Cross(const int16_t* a, const int16_t* b, int count)
	{
#ifdef STRETCH_NEON
		int32x4_t s0 = vdupq_n_s32(0), s1 = s0;
		for(int i = 0; i < count; i += 16)
		{
			int16x8_t x0 = vld1q_s16(a + i), x1 = vld1q_s16(a + i + 8), y0 = vld1q_s16(b + i), y1 = vld1q_s16(b + i + 8);
			s0 = vmlal_s16(s0, vget_low_s16(x0), vget_low_s16(y0));
			s1 = vmlal_s16(s1, vget_high_s16(x0), vget_high_s16(y0));
			s0 = vmlal_s16(s0, vget_low_s16(x1), vget_low_s16(y1));
			s1 = vmlal_s16(s1, vget_high_s16(x1), vget_high_s16(y1));
		}
		s0 = vaddq_s32(s0, s1);
		int32x2_t h = vadd_s32(vget_low_s32(s0), vget_high_s32(s0));
		return vget_lane_s32(vpadd_s32(h, h), 0);
#else
		int32_t sum = 0;
		for(int i = 0; i < count; i++) sum += a[i] * b[i];
		return sum;
#endif
	}

	// both sides together, one frame out of "step" (the mean of them): count values, "shift" bits less
	static void Mono(const int16_t* in, int16_t* out, int count, int step, int shift)
	{
		for(int i = 0; i < count; i++, in += 2 * step)
		{
			int v = 0;
			for(int k = 0; k < 2 * step; k++) v += in[k];
			out[i] = static_cast<int16_t>(v >> shift);
		}
	}

	// The place in [first, first + places) whose "count" values look the most like "ref". The energy slides along.
	static int Best(const int16_t* ref, const int16_t* in, int places, int count)
	{
		int best = 0;
		float most = -1e30f;
		int32_t energy = Cross(in, in, count);
		for(int at = 0; at < places; at++)
		{
			float cross = static_cast<float>(Cross(ref, in + at, count));
			float v = cross * std::fabs(cross) / (static_cast<float>(energy) + 1);
			if(v > most) most = v, best = at;
			energy += in[at + count] * in[at + count] - in[at] * in[at];
		}
		return best;
	}

	// First with the mean of STEP frames, then frame by frame around the place found
	int Search(int wanted) const
	{
		static constexpr int FEW = HOP / STEP, PLACES = 2 * RANGE / STEP + 1;
		const int first = wanted - RANGE;
		int peak = 1;
		for(int i = 0; i < 2 * HOP; i++) peak = std::max(peak, std::abs(static_cast<int>(m_in[2 * m_next + i])));
		for(int i = 0; i < 2 * (2 * RANGE + HOP); i++) peak = std::max(peak, std::abs(static_cast<int>(m_in[2 * first + i])));
		int bits = 0;
		while(peak >> bits) bits++;
		// as many bits as a sum of HOP products leaves room for: 10 and the sign
		int16_t ref[HOP], in[2 * RANGE + HOP + 16];
		int shift = std::max(0, bits + 1 - 10);
		Mono(m_in + 2 * m_next, ref, FEW, STEP, shift + 2);
		Mono(m_in + 2 * first, in, FEW + PLACES - 1, STEP, shift + 2);
		in[FEW + PLACES - 1] = 0;
		int around = first + STEP * Best(ref, in, PLACES, FEW);
		int from = std::max(first, around - STEP + 1), to = std::min(wanted + RANGE, around + STEP - 1);
		Mono(m_in + 2 * m_next, ref, HOP, 1, shift);
		Mono(m_in + 2 * from, in, HOP + to - from, 1, shift);
		in[HOP + to - from] = 0;
		return from + Best(ref, in, to - from + 1, HOP);
	}

	float m_fade[HOP];
	int16_t m_in[2 * SIZE];
	int m_length;   // frames in m_in
	int m_next;     // where the last piece goes on, -1: nothing before
	float m_wanted; // where the time says
};

// How fast to take the sound: the pace at which it is made, corrected to keep TARGET frames ahead. It comes by
// bursts of up to 100 ms (the machine jumps over the time where the game waits for the next picture).
class CStretchPace
{
public:
	static constexpr int TARGET = 6144; // 140 ms

	// a step: "made" frames came while "given" were played
	float Next(uint32_t made, uint32_t given, int held)
	{
		// quickly at first, then over about 1 s
		m_steps = std::min(m_steps + 1, 40);
		m_pace += (std::min(static_cast<float>(made) / given, 4.0f) - m_pace) / m_steps;
		m_held += (held - m_held) * 0.1f;
		float pace = std::clamp(m_pace, 0.2f, 1.2f);
		// full speed, near enough: leave the sound alone
		float off = std::fabs(pace - 1);
		m_steady = m_steady ? off < 0.06f && held > TARGET / 3 && m_held < TARGET * 1.6f
		                    : m_steps == 40 && off < 0.025f && held > TARGET / 2 && m_held < TARGET * 1.3f;
		if(m_steady) return 1.0f;
		float speed = pace * (1 + 0.6f * (m_held - TARGET) / TARGET);
		// nearly empty: slow down at once, better than a hole
		const int low = TARGET / 2;
		if(held < low) speed *= std::max(0.4f, static_cast<float>(held - CStretch::NEED) / (low - CStretch::NEED));
		return std::clamp(speed, 0.25f, 1.25f);
	}
	// after a hole
	void Restart(int held) { m_held = static_cast<float>(held), m_steps = std::min(m_steps, 10), m_steady = false; }
	float Pace() const { return m_pace; }

private:
	float m_pace = 1, m_held = TARGET;
	int m_steps = 0;
	bool m_steady = false;
};
