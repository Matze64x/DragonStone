#include "formats/byte_reader.hpp"

#include <algorithm>
#include <bit>
#include <format>

#include "formats/error.hpp"

namespace formats
{
template<class T>
T ByteReader::read_integer()
{
	const std::span<const std::byte> bytes = read_bytes(sizeof(T));
	uint32_t value = 0;
	for (std::size_t i = 0; i < sizeof(T); i++) value |= std::to_integer<uint32_t>(bytes[i]) << (8 * i);
	return T(value);
}

uint8_t ByteReader::read_u8()
{
	return read_integer<uint8_t>();
}

uint16_t ByteReader::read_u16()
{
	return read_integer<uint16_t>();
}

uint32_t ByteReader::read_u32()
{
	return read_integer<uint32_t>();
}

float ByteReader::read_f32()
{
	return std::bit_cast<float>(read_u32());
}

std::span<const std::byte> ByteReader::read_bytes(std::size_t count)
{
	if (count > get_remaining()) throw FormatError(std::format("{} bytes expected at offset {}, but only {} are left", count, position, get_remaining()));
	const std::span<const std::byte> bytes = data.subspan(position, count);
	position += count;
	return bytes;
}

std::string_view ByteReader::read_characters(std::size_t count)
{
	const std::span<const std::byte> bytes = read_bytes(count);
	return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

std::string_view ByteReader::read_string()
{
	return read_characters(read_u32());
}

std::string_view ByteReader::read_terminated_string()
{
	const std::span<const std::byte> rest = data.subspan(position);
	const auto end = std::ranges::find(rest, std::byte(0));
	if (end == rest.end()) throw FormatError(std::format("The string at offset {} has no end", position));
	const std::string_view text = read_characters(std::size_t(end - rest.begin()));
	position++;
	return text;
}

uint32_t ByteReader::read_count(std::size_t min_byte_size)
{
	const uint32_t count = read_u32();
	if (count > get_remaining() / min_byte_size) throw FormatError(std::format("The count {} at offset {} is more than the data has room for", count, position - sizeof(uint32_t)));
	return count;
}
} // namespace formats
