#pragma once

#include <cstdint>

namespace rpg
{
// Random numbers that are the same on every machine for the same seed (PCG32), unlike those of the standard library.
class Random
{
public:
	explicit Random(uint64_t seed) : state(seed + increment) { next(); }

	uint32_t next()
	{
		const uint64_t old = state;
		state = old * 6364136223846793005u + increment;
		const uint32_t shifted = uint32_t(((old >> 18u) ^ old) >> 27u);
		const uint32_t rotation = uint32_t(old >> 59u);
		return (shifted >> rotation) | (shifted << ((32u - rotation) & 31u));
	}
	// for saving; the state may be anything
	uint64_t get_state() const { return state; }
	void set_state(uint64_t saved) { state = saved; }
	// both are possible
	int next_int(int min, int max)
	{
		if (max <= min) return min;
		return int(int64_t(min) + int64_t(next() % (uint64_t(int64_t(max) - int64_t(min)) + 1u)));
	}
	// at least 0 and less than 1
	float next_float() { return float(next() >> 8u) * 0x1p-24f; }

private:
	static constexpr uint64_t increment = 1442695040888963407u;
	uint64_t state;
};
} // namespace rpg
