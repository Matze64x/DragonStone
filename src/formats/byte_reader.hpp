#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace formats
{
// Reads little-endian values one after another and throws a FormatError instead of reading past the end.
class ByteReader
{
public:
	explicit ByteReader(std::span<const std::byte> data) : data(data) {}

	uint8_t read_u8();
	uint16_t read_u16();
	uint32_t read_u32();
	float read_f32();
	std::span<const std::byte> read_bytes(std::size_t count);
	// of the reader's data, like the following
	std::string_view read_characters(std::size_t count);
	// a length, then as many characters
	std::string_view read_string();
	// up to a zero, which is skipped
	std::string_view read_terminated_string();
	// A count of things that take up at least so many bytes each. Rejects more than can follow, so that damaged data can't ask for
	// any amount of memory.
	uint32_t read_count(std::size_t min_byte_size);
	std::size_t get_position() const { return position; }
	std::size_t get_remaining() const { return data.size() - position; }

private:
	std::span<const std::byte> data;
	std::size_t position = 0;

	template<class T>
	T read_integer();
};
} // namespace formats
