#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace formats
{
// A file with sounds and what is to be done with them, made with Wwise 2009.1 (see docs/formats/sounds.md).
struct SoundBank
{
	// a file with a sound; the bytes are those of the bank
	struct Sound
	{
		uint32_t id = 0;
		std::span<const std::byte> data;
	};
	// something that sounds are played with; its kind tells what the data means
	struct Object
	{
		uint32_t kind = 0;
		uint32_t id = 0;
		// without the kind and the id
		std::span<const std::byte> data;
	};

	uint32_t version = 0;
	uint32_t id = 0;
	std::vector<Sound> sounds;
	std::vector<Object> objects;
};

// Events, banks and others have numbers that are made from their names, whose case doesn't matter.
uint32_t get_sound_id(std::string_view name);
// How long a sound of a bank is, from its header; 0 if that isn't valid.
float get_sound_seconds(std::span<const std::byte> sound);
// The data has to outlive the bank. Throws a FormatError if it isn't valid.
SoundBank read_sound_bank(std::span<const std::byte> data);
} // namespace formats
