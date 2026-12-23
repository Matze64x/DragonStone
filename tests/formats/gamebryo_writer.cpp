#include "formats/gamebryo_writer.hpp"

#include <algorithm>

#include "formats/byte_writer.hpp"

std::vector<std::byte> make_gamebryo_file(const std::vector<TestBlock>& blocks, const std::vector<std::string>& strings)
{
	std::vector<std::string> types;
	for (const TestBlock& block : blocks)
	{
		if (!std::ranges::contains(types, block.type)) types.push_back(block.type);
	}
	std::vector<std::byte> file = to_bytes("Gamebryo File Format, Version 20.3.0.9\n");
	append_u32(file, 0x14030009);
	append_u8(file, 1);
	append_u32(file, 0x30000);
	append_u32(file, blocks.size());
	append_u16(file, types.size());
	for (const std::string& type : types) append_string(file, type);
	for (const TestBlock& block : blocks) append_u16(file, std::size_t(std::ranges::find(types, block.type) - types.begin()));
	for (const TestBlock& block : blocks) append_u32(file, block.data.size());
	append_u32(file, strings.size());
	std::size_t max_length = 0;
	for (const std::string& string : strings) max_length = std::max(max_length, string.size());
	append_u32(file, max_length);
	for (const std::string& string : strings) append_string(file, string);
	// no groups
	append_u32(file, 0);
	for (const TestBlock& block : blocks) append(file, block.data);
	append_u32(file, 1);
	append_u32(file, 0);
	return file;
}
