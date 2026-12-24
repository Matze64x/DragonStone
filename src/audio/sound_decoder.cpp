#include "audio/sound_decoder.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <string_view>

#include <vorbis/codec.h>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace audio
{
namespace
{
constexpr uint16_t vorbis_codec = 0xffff;
constexpr uint16_t plain_codec = 0xfffe;
// a packet begins with its size and its place in the sound
constexpr std::size_t packet_header_size = 6;
constexpr uint32_t max_channel_count = 8;

struct Header
{
	uint16_t codec = 0;
	uint32_t channel_count = 0;
	uint32_t sample_rate = 0;
	uint32_t sample_count = 0;
	// a table for seeking may come first
	uint32_t setup = 0;
	uint32_t first_packet = 0;
	// as powers of two
	uint32_t short_block = 0;
	uint32_t long_block = 0;
	std::span<const std::byte> data;
};

Header read_header(std::span<const std::byte> file)
{
	formats::ByteReader reader(file);
	if (reader.read_characters(4) != "RIFF") throw formats::FormatError("This isn't a sound");
	reader.read_u32();
	reader.read_u32();
	Header header;
	while (reader.get_remaining() >= 8)
	{
		const std::string_view name = reader.read_characters(4);
		const uint32_t size = reader.read_u32();
		// the last one may be cut off
		const std::span<const std::byte> chunk = reader.read_bytes(name == "data" ? std::min<std::size_t>(size, reader.get_remaining()) : size);
		formats::ByteReader values(chunk);
		if (name == "fmt ")
		{
			header.codec = values.read_u16();
			header.channel_count = values.read_u16();
			header.sample_rate = values.read_u32();
		}
		else if (name == "vorb")
		{
			constexpr uint32_t vorbis_header_size = 0x34;
			if (size != vorbis_header_size) throw formats::FormatError(std::format("The sound has a header of {} bytes", size));
			header.sample_count = values.read_u32();
			values.read_bytes(5 * sizeof(uint32_t));
			header.setup = values.read_u32();
			header.first_packet = values.read_u32();
			values.read_bytes(4 * sizeof(uint32_t));
			header.short_block = values.read_u8();
			header.long_block = values.read_u8();
		}
		else if (name == "data") header.data = chunk;
	}
	if (header.channel_count == 0 || header.channel_count > max_channel_count || header.sample_rate < 1000 || header.sample_rate > 200000 || header.data.empty()) throw formats::FormatError("The sound has no valid format");
	return header;
}

void write_kind(BitWriter& writer, uint32_t kind)
{
	writer.write(kind, 8);
	for (const char letter : std::string_view("vorbis")) writer.write(uint8_t(letter), 8);
}

std::vector<std::byte> make_identification(const Header& header)
{
	BitWriter writer;
	write_kind(writer, 1);
	writer.write(0, 32);
	writer.write(header.channel_count, 8);
	writer.write(header.sample_rate, 32);
	// how much data there is per second isn't needed
	for (int i = 0; i < 3; i++) writer.write(0, 32);
	writer.write(header.short_block, 4);
	writer.write(header.long_block, 4);
	writer.write(1, 1);
	return writer.data;
}

std::vector<std::byte> make_comment()
{
	BitWriter writer;
	write_kind(writer, 3);
	writer.write(0, 32);
	writer.write(0, 32);
	writer.write(1, 1);
	return writer.data;
}

// What is always the same has been left out of the game's sounds.
std::vector<std::byte> make_setup(std::span<const std::byte> packet, const Header& header, const Codebooks& codebooks)
{
	// in older banks, the tables are there
	BitReader start_reader(packet);
	start_reader.read(8);
	const bool has_tables = start_reader.read(24) == codebook_mark;
	BitWriter writer;
	BitReader reader(packet);
	const auto copy = [&](uint32_t count)
	{
		const uint32_t value = reader.read(count);
		writer.write(value, count);
		return value;
	};
	write_kind(writer, 5);
	const uint32_t book_count = copy(8) + 1;
	for (uint32_t i = 0; i < book_count; i++)
	{
		if (has_tables) copy_codebook(reader, writer);
		else codebooks.write(reader.read(10), writer);
	}
	// a time domain transform, which means nothing
	writer.write(0, 6);
	writer.write(0, 16);
	// in older banks, nothing else is missing
	if (has_tables)
	{
		while (reader.get_remaining() > 0) copy(1);
		return writer.data;
	}

	const uint32_t floor_count = copy(6) + 1;
	for (uint32_t i = 0; i < floor_count; i++)
	{
		writer.write(1, 16);
		const uint32_t partition_count = copy(5);
		std::vector<uint32_t> classes(partition_count);
		for (uint32_t& number : classes) number = copy(4);
		std::array<uint32_t, 16> dimensions{};
		const uint32_t class_count = classes.empty() ? 0 : *std::ranges::max_element(classes) + 1;
		for (uint32_t j = 0; j < class_count; j++)
		{
			dimensions[j] = copy(3) + 1;
			const uint32_t subclasses = copy(2);
			if (subclasses > 0) copy(8);
			for (uint32_t k = 0; k < (1u << subclasses); k++) copy(8);
		}
		copy(2);
		const uint32_t range_bits = copy(4);
		for (const uint32_t number : classes)
		{
			for (uint32_t j = 0; j < dimensions[number]; j++) copy(range_bits);
		}
	}

	const uint32_t residue_count = copy(6) + 1;
	for (uint32_t i = 0; i < residue_count; i++)
	{
		writer.write(reader.read(2), 16);
		for (int j = 0; j < 3; j++) copy(24);
		const uint32_t classification_count = copy(6) + 1;
		copy(8);
		uint32_t cascade_count = 0;
		for (uint32_t j = 0; j < classification_count; j++)
		{
			cascade_count += uint32_t(std::popcount(copy(3)));
			if (copy(1) != 0) cascade_count += uint32_t(std::popcount(copy(5)));
		}
		for (uint32_t j = 0; j < cascade_count; j++) copy(8);
	}

	const uint32_t mapping_count = copy(6) + 1;
	for (uint32_t i = 0; i < mapping_count; i++)
	{
		writer.write(0, 16);
		const uint32_t submap_count = copy(1) != 0 ? copy(4) + 1 : 1;
		if (copy(1) != 0)
		{
			const uint32_t step_count = copy(8) + 1;
			const uint32_t channel_bits = uint32_t(std::bit_width(header.channel_count - 1));
			for (uint32_t j = 0; j < 2 * step_count; j++) copy(channel_bits);
		}
		copy(2);
		if (submap_count > 1)
		{
			for (uint32_t j = 0; j < header.channel_count; j++) copy(4);
		}
		for (uint32_t j = 0; j < 3 * submap_count; j++) copy(8);
	}

	const uint32_t mode_count = copy(6) + 1;
	for (uint32_t i = 0; i < mode_count; i++)
	{
		copy(1);
		writer.write(0, 32);
		copy(8);
	}
	writer.write(1, 1);
	return writer.data;
}
} // namespace

struct SoundDecoder::Vorbis
{
	vorbis_info info{};
	vorbis_comment comment{};
	vorbis_dsp_state state{};
	vorbis_block block{};
	bool has_state = false;

	Vorbis()
	{
		vorbis_info_init(&info);
		vorbis_comment_init(&comment);
	}
	~Vorbis()
	{
		end();
		vorbis_comment_clear(&comment);
		vorbis_info_clear(&info);
	}
	Vorbis(const Vorbis&) = delete;
	Vorbis& operator=(const Vorbis&) = delete;

	void begin()
	{
		end();
		if (vorbis_synthesis_init(&state, &info) != 0) throw formats::FormatError("The sound can't be unpacked");
		vorbis_block_init(&state, &block);
		has_state = true;
	}
	void end()
	{
		if (!has_state) return;
		vorbis_block_clear(&block);
		vorbis_dsp_clear(&state);
		has_state = false;
	}
	void read_header(std::vector<std::byte> data, int number)
	{
		ogg_packet packet{};
		packet.packet = reinterpret_cast<unsigned char*>(data.data());
		packet.bytes = long(data.size());
		packet.b_o_s = number == 0 ? 1 : 0;
		packet.packetno = number;
		if (vorbis_synthesis_headerin(&info, &comment, &packet) != 0) throw formats::FormatError("The sound has a damaged header");
	}
};

SoundDecoder::SoundDecoder(std::span<const std::byte> file, const Codebooks& codebooks)
{
	const Header header = read_header(file);
	data = header.data;
	channel_count = header.channel_count;
	sample_rate = header.sample_rate;
	sample_count = header.sample_count;
	if (header.codec == plain_codec)
	{
		sample_count = uint32_t(data.size() / sizeof(int16_t) / channel_count);
		return;
	}
	if (header.codec != vorbis_codec) throw formats::FormatError(std::format("The sound is packed in another way ({})", header.codec));
	formats::ByteReader reader(data);
	reader.read_bytes(header.setup);
	const uint32_t setup_size = reader.read_u16();
	reader.read_u32();
	const std::span<const std::byte> setup = reader.read_bytes(setup_size);
	vorbis = std::make_unique<Vorbis>();
	vorbis->read_header(make_identification(header), 0);
	vorbis->read_header(make_comment(), 1);
	vorbis->read_header(make_setup(setup, header, codebooks), 2);
	start = header.first_packet;
	rewind();
}

SoundDecoder::~SoundDecoder() = default;

void SoundDecoder::rewind()
{
	position = start;
	given_count = 0;
	if (vorbis) vorbis->begin();
}

std::vector<float> SoundDecoder::read()
{
	std::vector<float> samples;
	if (!vorbis)
	{
		constexpr std::size_t max_frame_count = 2048;
		const std::size_t frame_count = std::min<std::size_t>(max_frame_count, sample_count - given_count);
		formats::ByteReader reader(data.subspan(std::size_t(given_count) * channel_count * sizeof(int16_t)));
		for (std::size_t i = 0; i < frame_count * channel_count; i++) samples.push_back(float(int16_t(reader.read_u16())) / 32768.0f);
		given_count += uint32_t(frame_count);
		return samples;
	}
	// the first packet gives nothing yet
	while (samples.empty() && position + packet_header_size <= data.size() && given_count < sample_count)
	{
		formats::ByteReader reader(data.subspan(position));
		const std::size_t size = reader.read_u16();
		reader.read_u32();
		// the end may have been cut off
		if (size > reader.get_remaining()) break;
		const std::span<const std::byte> bytes = reader.read_bytes(size);
		position += packet_header_size + size;
		std::vector<std::byte> copy(bytes.begin(), bytes.end());
		ogg_packet packet{};
		packet.packet = reinterpret_cast<unsigned char*>(copy.data());
		packet.bytes = long(copy.size());
		packet.granulepos = -1;
		// what is damaged is left out
		if (vorbis_synthesis(&vorbis->block, &packet) != 0) continue;
		vorbis_synthesis_blockin(&vorbis->state, &vorbis->block);
		float** channels = nullptr;
		for (int count = vorbis_synthesis_pcmout(&vorbis->state, &channels); count > 0; count = vorbis_synthesis_pcmout(&vorbis->state, &channels))
		{
			const uint32_t used = std::min(uint32_t(count), sample_count - given_count);
			for (uint32_t i = 0; i < used; i++)
			{
				for (uint32_t j = 0; j < channel_count; j++) samples.push_back(channels[j][i]);
			}
			given_count += used;
			vorbis_synthesis_read(&vorbis->state, count);
		}
	}
	return samples;
}
} // namespace audio
