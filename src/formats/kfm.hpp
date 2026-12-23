#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace formats
{
// Which skeleton and which animations a kind of character has (see docs/formats/kfm.md). All paths are relative to that of the file.
struct KfmFile
{
	struct Animation
	{
		// what the game's code calls it
		uint32_t id = 0;
		std::string file;
		// among the sequences of that file
		uint32_t index = 0;
	};

	std::string skeleton_file;
	std::vector<Animation> animations;
};

// throws a FormatError if the data isn't valid
KfmFile read_kfm(std::span<const std::byte> data);
} // namespace formats
