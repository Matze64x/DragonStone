#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace audio
{
// Bits from the lowest one of each byte, as Vorbis has them. Throws a FormatError at the end of the data.
class BitReader
{
public:
	explicit BitReader(std::span<const std::byte> data) : data(data) {}

	uint32_t read(uint32_t count);
	std::size_t get_position() const { return position; }
	std::size_t get_remaining() const { return data.size() * 8 - position; }

private:
	std::span<const std::byte> data;
	std::size_t position = 0;
};

class BitWriter
{
public:
	std::vector<std::byte> data;

	void write(uint32_t value, uint32_t count);

private:
	std::size_t position = 0;
};

// what every table in a Vorbis file begins with
constexpr uint32_t codebook_mark = 0x564342;

// one that is already like in a Vorbis file
void copy_codebook(BitReader& reader, BitWriter& writer);

// The tables that the game's sounds are packed with. They aren't in the sounds, but in the game's program, one after another.
class Codebooks
{
public:
	// Looks for them in the program file. Throws a FormatError if there are none.
	explicit Codebooks(std::span<const std::byte> program);

	std::size_t get_count() const { return books.size(); }
	// as a Vorbis file has it
	void write(std::size_t number, BitWriter& writer) const;

private:
	std::vector<std::vector<std::byte>> books;
};
} // namespace audio
