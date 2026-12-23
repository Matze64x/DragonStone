#include "formats/kfm.hpp"

#include <format>
#include <string_view>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
constexpr std::string_view file_start = ";Gamebryo KFM File Version 2.2.0.0b\n";
// transitions of this kind and the next are the default ones, which have no further data
constexpr uint32_t first_default_transition = 4;

void skip_transition(ByteReader& reader)
{
	// the animation that follows
	reader.read_u32();
	if (reader.read_u32() >= first_default_transition) return;
	// its duration
	reader.read_f32();
	// pairs of names within the two animations where they fit together
	const uint32_t pair_count = reader.read_count(2 * sizeof(uint32_t));
	for (uint32_t i = 0; i < pair_count; i++)
	{
		reader.read_string();
		reader.read_string();
	}
	// animations in between, with the time of each
	const uint32_t between_count = reader.read_count(2 * sizeof(uint32_t));
	reader.read_bytes(std::size_t(between_count) * 2 * sizeof(uint32_t));
}
} // namespace

KfmFile read_kfm(std::span<const std::byte> data)
{
	ByteReader reader(data);
	if (data.size() < file_start.size() || reader.read_characters(file_start.size()) != file_start) throw FormatError("The data is not a KFM file of version 2.2.0.0b");
	if (reader.read_u8() != 1) throw FormatError("The KFM file is not little-endian");
	KfmFile file;
	file.skeleton_file = reader.read_string();
	// the root of the skeleton, then how transitions are done by default: two kinds and two durations
	reader.read_string();
	reader.read_bytes(4 * sizeof(uint32_t));
	constexpr std::size_t min_animation_byte_size = 16;
	file.animations.resize(reader.read_count(min_animation_byte_size));
	for (KfmFile::Animation& animation : file.animations)
	{
		animation.id = reader.read_u32();
		animation.file = reader.read_string();
		animation.index = reader.read_u32();
		const uint32_t transition_count = reader.read_count(2 * sizeof(uint32_t));
		for (uint32_t i = 0; i < transition_count; i++) skip_transition(reader);
	}
	// groups of animations that are played together
	const uint32_t group_count = reader.read_u32();
	if (group_count > 0) throw FormatError(std::format("The KFM file has {} groups, which aren't supported", group_count));
	if (reader.get_remaining() > 0) throw FormatError(std::format("{} bytes are left at the end of the KFM file", reader.get_remaining()));
	return file;
}
} // namespace formats
