#include "audio/codebooks.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>

#include "formats/error.hpp"

namespace audio
{
namespace
{
constexpr std::size_t max_gap = 3;
// fewer in a row could be a coincidence
constexpr std::size_t min_count = 300;

// how often the count of values goes into the entries, one for each dimension
uint32_t get_value_count(uint32_t entries, uint32_t dimensions)
{
	const auto fits = [&](uint32_t count)
	{
		uint64_t product = 1;
		for (uint32_t i = 0; i < dimensions && product <= entries; i++) product *= count;
		return product <= entries;
	};
	uint32_t count = uint32_t(std::pow(double(entries), 1.0 / double(dimensions)));
	while (fits(count + 1)) count++;
	while (count > 1 && !fits(count)) count--;
	return count;
}

// Goes through a table, whose parts are given to the function: the value, its count of bits here and in a Vorbis file. Returns false if it can't be one: the words of a table have to use up
// all there are. That is what tells them from anything else.
template<class Function>
bool visit(BitReader& reader, const Function& copy)
{
	const uint32_t dimensions = copy(reader.read(4), 16);
	const uint32_t entries = copy(reader.read(14), 24);
	if (dimensions == 0 || entries == 0) return false;
	constexpr uint32_t max_length = 32;
	constexpr uint64_t whole = uint64_t(1) << max_length;
	uint64_t used = 0;
	uint32_t used_count = 0;
	if (copy(reader.read(1), 1) != 0)
	{
		uint32_t length = copy(reader.read(5), 5) + 1;
		for (uint32_t entry = 0; entry < entries; length++)
		{
			const uint32_t bits = uint32_t(std::bit_width(entries - entry));
			const uint32_t count = copy(reader.read(bits), bits);
			if (count > entries - entry || length > max_length) return false;
			used += uint64_t(count) << (max_length - length);
			used_count += count;
			entry += count;
		}
	}
	else
	{
		const uint32_t length_bits = reader.read(3);
		const bool is_sparse = copy(reader.read(1), 1) != 0;
		if (length_bits == 0 || length_bits > 5) return false;
		for (uint32_t entry = 0; entry < entries; entry++)
		{
			if (is_sparse && copy(reader.read(1), 1) == 0) continue;
			const uint32_t length = copy(reader.read(length_bits), 5) + 1;
			used += uint64_t(1) << (max_length - length);
			used_count++;
			if (used > whole) return false;
		}
	}
	if (used != whole && used_count != 1) return false;
	if (copy(reader.read(1), 4) == 0) return true;
	copy(reader.read(32), 32);
	copy(reader.read(32), 32);
	const uint32_t value_bits = copy(reader.read(4), 4) + 1;
	copy(reader.read(1), 1);
	for (uint32_t i = get_value_count(entries, dimensions); i > 0; i--) copy(reader.read(value_bits), value_bits);
	return true;
}

// in bytes; nullopt if there is no table
std::optional<std::size_t> get_size(std::span<const std::byte> data)
{
	// the largest one has about 2000 bytes
	constexpr std::size_t max_size = 1 << 14;
	try
	{
		BitReader reader(data.first(std::min(data.size(), max_size)));
		if (!visit(reader, [](uint32_t value, uint32_t) { return value; })) return std::nullopt;
		return (reader.get_position() + 7) / 8;
	}
	catch (const formats::FormatError&)
	{
		return std::nullopt;
	}
}
} // namespace

uint32_t BitReader::read(uint32_t count)
{
	if (position + count > data.size() * 8) throw formats::FormatError("The sound ends too early");
	uint32_t value = 0;
	for (uint32_t i = 0; i < count; i++, position++) value |= ((std::to_integer<uint32_t>(data[position / 8]) >> (position % 8)) & 1u) << i;
	return value;
}

void BitWriter::write(uint32_t value, uint32_t count)
{
	for (uint32_t i = 0; i < count; i++, position++)
	{
		if (position % 8 == 0) data.push_back(std::byte(0));
		if (((value >> i) & 1u) != 0) data.back() |= std::byte(1u << (position % 8));
	}
}

void copy_codebook(BitReader& reader, BitWriter& writer)
{
	const auto copy = [&](uint32_t count)
	{
		const uint32_t value = reader.read(count);
		writer.write(value, count);
		return value;
	};
	if (copy(24) != codebook_mark) throw formats::FormatError("A table of the sound is damaged");
	const uint32_t dimensions = copy(16);
	const uint32_t entries = copy(24);
	if (dimensions == 0 || entries == 0) throw formats::FormatError("A table of the sound is empty");
	if (copy(1) != 0)
	{
		copy(5);
		for (uint32_t entry = 0; entry < entries;)
		{
			const uint32_t count = copy(uint32_t(std::bit_width(entries - entry)));
			if (count > entries - entry) throw formats::FormatError("A table of the sound is damaged");
			entry += count;
		}
	}
	else
	{
		const bool is_sparse = copy(1) != 0;
		for (uint32_t entry = 0; entry < entries; entry++)
		{
			if (!is_sparse || copy(1) != 0) copy(5);
		}
	}
	const uint32_t lookup = copy(4);
	if (lookup == 0) return;
	copy(32);
	copy(32);
	const uint32_t value_bits = copy(4) + 1;
	copy(1);
	const uint64_t value_count = lookup == 1 ? uint64_t(get_value_count(entries, dimensions)) : uint64_t(entries) * dimensions;
	for (uint64_t i = 0; i < value_count; i++) copy(value_bits);
}

Codebooks::Codebooks(std::span<const std::byte> program)
{
	for (std::size_t start = 0; start < program.size() && books.size() < min_count;)
	{
		books.clear();
		std::size_t offset = start;
		while (offset < program.size())
		{
			std::optional<std::size_t> size;
			for (std::size_t gap = 0; gap <= max_gap && !size && offset + gap < program.size(); gap++)
			{
				size = get_size(program.subspan(offset + gap));
				// only the first one may begin anywhere
				if (size) offset += gap;
				if (books.empty()) break;
			}
			if (!size) break;
			const std::span<const std::byte> book = program.subspan(offset, *size);
			books.emplace_back(book.begin(), book.end());
			offset += *size;
		}
		start++;
	}
	if (books.size() < min_count) throw formats::FormatError("The game's program doesn't have the tables for its sounds");
}

void Codebooks::write(std::size_t number, BitWriter& writer) const
{
	if (number >= books.size()) throw formats::FormatError("A sound needs a table that isn't there");
	writer.write(codebook_mark, 24);
	BitReader reader(books[number]);
	visit(reader, [&](uint32_t value, uint32_t count)
	{
		writer.write(value, count);
		return value;
	});
}
} // namespace audio
