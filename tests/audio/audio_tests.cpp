#include <cstdint>
#include <random>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "audio/codebooks.hpp"
#include "audio/sound_decoder.hpp"
#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/sound_bank.hpp"

namespace
{
using Bytes = std::vector<std::byte>;

void append(Bytes& data, const Bytes& more)
{
	data.insert(data.end(), more.begin(), more.end());
}

// four words of two bits, and the values 0 to 3
Bytes make_table()
{
	audio::BitWriter writer;
	writer.write(1, 4);
	writer.write(4, 14);
	// not in order, with lengths of two bits, all of them used
	writer.write(0, 1);
	writer.write(2, 3);
	writer.write(0, 1);
	for (int i = 0; i < 4; i++) writer.write(1, 2);
	writer.write(1, 1);
	writer.write(0, 32);
	writer.write(0, 32);
	writer.write(1, 4);
	writer.write(0, 1);
	for (uint32_t i = 0; i < 4; i++) writer.write(i, 2);
	return writer.data;
}

Bytes make_program(std::size_t table_count)
{
	std::mt19937 random(7);
	Bytes program;
	for (int i = 0; i < 1000; i++) program.push_back(std::byte(random() & 0xff));
	for (std::size_t i = 0; i < table_count; i++) append(program, make_table());
	append(program, Bytes(50));
	return program;
}

// two channels with three samples each
Bytes make_plain_sound()
{
	Bytes file;
	append_text(file, "RIFF");
	append_u32(file, 0);
	append_text(file, "WAVEfmt ");
	append_u32(file, 16);
	append_u16(file, 0xfffe);
	append_u16(file, 2);
	append_u32(file, 24000);
	append(file, Bytes(8));
	append_text(file, "data");
	append_u32(file, 12);
	for (const int value : {0, 16384, -16384, 0, 32767, -32768}) append_u16(file, std::size_t(uint16_t(value)));
	return file;
}

Bytes make_bank(const Bytes& sound)
{
	Bytes bank;
	append_text(bank, "BKHD");
	append_u32(bank, 8);
	append_u32(bank, 48);
	append_u32(bank, formats::get_sound_id("Test"));
	append_text(bank, "DIDX");
	append_u32(bank, 12);
	append_u32(bank, 77);
	append_u32(bank, 4);
	append_u32(bank, sound.size());
	append_text(bank, "DATA");
	append_u32(bank, sound.size() + 4);
	append_u32(bank, 0);
	append(bank, sound);
	append_text(bank, "HIRC");
	append_u32(bank, 4 + 8 + 4 + 2);
	append_u32(bank, 1);
	append_u32(bank, 4);
	append_u32(bank, 6);
	append_u32(bank, 99);
	append_u16(bank, 5);
	return bank;
}
} // namespace

TEST_CASE("names of sounds have numbers")
{
	// the one of a bank of the game
	CHECK(formats::get_sound_id("MU_TitleScreen") == 0x6fc59920);
	CHECK(formats::get_sound_id("mu_titlescreen") == 0x6fc59920);
}

TEST_CASE("banks have sounds and objects")
{
	const Bytes sound = make_plain_sound();
	const Bytes data = make_bank(sound);
	const formats::SoundBank bank = formats::read_sound_bank(data);
	CHECK(bank.id == formats::get_sound_id("test"));
	REQUIRE(bank.sounds.size() == 1);
	CHECK(bank.sounds[0].id == 77);
	CHECK(bank.sounds[0].data.size() == sound.size());
	REQUIRE(bank.objects.size() == 1);
	CHECK(bank.objects[0].kind == 4);
	CHECK(bank.objects[0].id == 99);
	CHECK(bank.objects[0].data.size() == 2);
	check_damaged(data, [](std::span<const std::byte> bytes) { formats::read_sound_bank(bytes); });
}

TEST_CASE("the tables are found in the program and written like in a Vorbis file")
{
	const audio::Codebooks codebooks(make_program(400));
	CHECK(codebooks.get_count() == 400);
	audio::BitWriter writer;
	codebooks.write(399, writer);
	audio::BitReader reader(writer.data);
	CHECK(reader.read(24) == 0x564342);
	CHECK(reader.read(16) == 1);
	CHECK(reader.read(24) == 4);
	CHECK(reader.read(2) == 0);
	for (int i = 0; i < 4; i++) CHECK(reader.read(5) == 1);
	CHECK(reader.read(4) == 1);
	audio::BitReader second_reader(writer.data);
	audio::BitWriter copy;
	audio::copy_codebook(second_reader, copy);
	CHECK(copy.data == writer.data);
	CHECK_THROWS_AS(codebooks.write(400, writer), formats::FormatError);
	CHECK_THROWS_AS(audio::Codebooks(make_program(20)), formats::FormatError);
}

TEST_CASE("sounds that aren't packed are read as they are")
{
	const audio::Codebooks codebooks(make_program(400));
	const Bytes file = make_plain_sound();
	audio::SoundDecoder decoder(file, codebooks);
	CHECK(decoder.get_channel_count() == 2);
	CHECK(decoder.get_seconds() == Catch::Approx(3.0 / 24000.0));
	const std::vector<float> samples = decoder.read();
	REQUIRE(samples.size() == 6);
	CHECK(samples[1] == 0.5f);
	CHECK(samples[5] == -1.0f);
	CHECK(decoder.read().empty());
	decoder.rewind();
	CHECK(decoder.read().size() == 6);
	check_damaged(file, [&](std::span<const std::byte> bytes)
	{
		audio::SoundDecoder damaged(bytes, codebooks);
		while (!damaged.read().empty()) {}
	});
}
