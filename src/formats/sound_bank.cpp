#include "formats/sound_bank.hpp"

#include <format>
#include <string>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
constexpr uint32_t oldest_version = 44;
constexpr uint32_t newest_version = 48;
} // namespace

uint32_t get_sound_id(std::string_view name)
{
	// FNV-1
	uint32_t hash = 2166136261u;
	for (const char letter : name) hash = (hash * 16777619u) ^ uint8_t(letter >= 'A' && letter <= 'Z' ? letter - 'A' + 'a' : letter);
	return hash;
}

float get_sound_seconds(std::span<const std::byte> sound)
{
	try
	{
		ByteReader reader(sound);
		reader.read_bytes(3 * sizeof(uint32_t));
		uint32_t frame_size = 0;
		uint32_t sample_rate = 0;
		while (reader.get_remaining() > 0)
		{
			const std::string_view name = reader.read_characters(4);
			const uint32_t size = reader.read_u32();
			if (name == "data") return sample_rate == 0 || frame_size == 0 ? 0.0f : float(size / frame_size) / float(sample_rate);
			ByteReader values(reader.read_bytes(size));
			if (name == "fmt ")
			{
				values.read_u16();
				frame_size = values.read_u16() * uint32_t(sizeof(int16_t));
				sample_rate = values.read_u32();
			}
			// packed sounds tell their count of samples
			else if (name == "vorb") return sample_rate == 0 ? 0.0f : float(values.read_u32()) / float(sample_rate);
		}
	}
	catch (const FormatError&)
	{
		return 0.0f;
	}
	return 0.0f;
}

SoundBank read_sound_bank(std::span<const std::byte> data)
{
	SoundBank bank;
	ByteReader reader(data);
	std::span<const std::byte> index;
	std::span<const std::byte> contents;
	while (reader.get_remaining() > 0)
	{
		const std::string_view name = reader.read_characters(4);
		const std::span<const std::byte> chunk = reader.read_bytes(reader.read_u32());
		ByteReader values(chunk);
		if (name == "BKHD")
		{
			bank.version = values.read_u32();
			bank.id = values.read_u32();
			if (bank.version < oldest_version || bank.version > newest_version) throw FormatError(std::format("The sound bank is of version {}", bank.version));
		}
		else if (name == "DIDX") index = chunk;
		else if (name == "DATA") contents = chunk;
		else if (name == "HIRC")
		{
			const uint32_t count = values.read_count(3 * sizeof(uint32_t));
			for (uint32_t i = 0; i < count; i++)
			{
				SoundBank::Object object{.kind = values.read_u32()};
				ByteReader object_reader(values.read_bytes(values.read_u32()));
				object.id = object_reader.read_u32();
				object.data = object_reader.read_bytes(object_reader.get_remaining());
				bank.objects.push_back(object);
			}
		}
	}
	if (bank.version == 0) throw FormatError("This isn't a sound bank");
	ByteReader entries(index);
	while (entries.get_remaining() > 0)
	{
		SoundBank::Sound sound{.id = entries.read_u32()};
		const std::size_t offset = entries.read_u32();
		const std::size_t size = entries.read_u32();
		if (offset > contents.size() || size > contents.size() - offset) throw FormatError(std::format("The sound {} is somewhere else", sound.id));
		sound.data = contents.subspan(offset, size);
		bank.sounds.push_back(sound);
	}
	return bank;
}
} // namespace formats
