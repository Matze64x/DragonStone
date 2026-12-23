#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace formats
{
// The container that Gamebryo, the engine of the original game, stores everything in: a list of blocks that each have a type (see
// docs/formats/gamebryo.md). All views are into the data it was read from, which has to outlive it.
struct GamebryoFile
{
	struct Block
	{
		std::string_view type;
		std::span<const std::byte> data;
	};

	// some of the blocks depend on it
	uint32_t user_version = 0;
	std::vector<Block> blocks;
	// blocks refer to these by index
	std::vector<std::string_view> strings;
	// indices of the blocks that nothing else refers to
	std::vector<uint32_t> roots;
};

// whether the data starts like such a file
bool is_gamebryo_file(std::span<const std::byte> data);
// throws a FormatError if the data isn't valid
GamebryoFile read_gamebryo_file(std::span<const std::byte> data);
} // namespace formats
