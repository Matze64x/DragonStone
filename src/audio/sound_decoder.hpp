#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "audio/codebooks.hpp"

namespace audio
{
// Unpacks a sound of a bank, piece by piece.
class SoundDecoder
{
public:
	// The data and the tables have to outlive it. Throws a FormatError if it isn't valid.
	SoundDecoder(std::span<const std::byte> file, const Codebooks& codebooks);
	~SoundDecoder();
	SoundDecoder(const SoundDecoder&) = delete;
	SoundDecoder& operator=(const SoundDecoder&) = delete;

	uint32_t get_channel_count() const { return channel_count; }
	uint32_t get_sample_rate() const { return sample_rate; }
	double get_seconds() const { return double(sample_count) / double(sample_rate); }
	// The next samples, whose channels take turns, between -1 and 1. Empty at the end.
	std::vector<float> read();
	void rewind();

private:
	struct Vorbis;

	std::span<const std::byte> data;
	uint32_t channel_count = 0;
	uint32_t sample_rate = 0;
	uint32_t sample_count = 0;
	// of the first packet with sound
	std::size_t start = 0;
	std::size_t position = 0;
	uint32_t given_count = 0;
	// null for sounds that aren't packed
	std::unique_ptr<Vorbis> vorbis;
};
} // namespace audio
