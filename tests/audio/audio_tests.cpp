#include <cstdint>
#include <random>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "audio/codebooks.hpp"
#include "audio/mixer.hpp"
#include "audio/sound_decoder.hpp"
#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/sound_bank.hpp"
#include "formats/sound_objects.hpp"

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
	CHECK(formats::get_sound_seconds(sound) == Catch::Approx(3.0f / 24000.0f));
	CHECK(formats::get_sound_seconds(std::span(sound).first(20)) == 0.0f);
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

namespace
{
constexpr uint32_t far_curve = 40;

// the common part of all nodes
void append_common(Bytes& data, uint32_t parent, float volume, bool is_in_world)
{
	append_u16(data, 0);
	append_u32(data, 0);
	append_u32(data, parent);
	append_u32(data, 50);
	append_f32(data, {volume, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
	append_u32(data, 0);
	append_u8(data, is_in_world ? 1 : 0);
	if (is_in_world)
	{
		append(data, Bytes(12));
		append_u8(data, 1);
		append_u32(data, 3);
		append_u32(data, far_curve);
		append_u16(data, 1);
	}
	append(data, Bytes(16));
}

Bytes make_sound_node(uint32_t sound, uint32_t parent, uint32_t loop_count, float volume = 0.0f, bool is_in_world = false)
{
	Bytes data;
	append_u32(data, 0x40001);
	append_u32(data, 0);
	append_u32(data, sound);
	append(data, Bytes(13));
	append_common(data, parent, volume, is_in_world);
	append_u16(data, loop_count);
	append_u32(data, 0);
	return data;
}

Bytes make_container(std::initializer_list<uint32_t> entries, bool is_sequence, bool is_continuous, uint32_t avoid_count)
{
	Bytes data;
	append_common(data, 0, 0.0f, false);
	append_u16(data, 1);
	append(data, Bytes(12));
	append_u16(data, avoid_count);
	append_u16(data, 0);
	append_u8(data, is_sequence ? 1 : 0);
	append(data, Bytes(3));
	append_u8(data, is_continuous ? 1 : 0);
	append_u8(data, 1);
	append_u32(data, entries.size());
	for (const uint32_t entry : entries) append_u32(data, entry);
	append_u16(data, entries.size());
	for (const uint32_t entry : entries)
	{
		append_u32(data, entry);
		append_u8(data, 50);
	}
	return data;
}

Bytes make_action(uint32_t kind, uint32_t target, float value = 0.0f, std::vector<uint32_t> exceptions = {})
{
	Bytes data;
	append_u32(data, kind);
	append_u32(data, target);
	append(data, Bytes(12));
	append_u32(data, 33 + exceptions.size() * 4);
	append(data, Bytes(17));
	append_f32(data, {value});
	append(data, Bytes(8));
	append_u32(data, exceptions.size());
	for (const uint32_t exception : exceptions) append_u32(data, exception);
	return data;
}

Bytes make_event(uint32_t action)
{
	Bytes data;
	append_u32(data, 1);
	append_u32(data, action);
	return data;
}

// as loud as possible up to 10 meters, silent at 20
Bytes make_attenuation()
{
	Bytes data(6);
	append_u8(data, 1);
	append_u8(data, 2);
	append_u16(data, 2);
	append_f32(data, {10.0f, 0.0f});
	append_u32(data, 4);
	append_f32(data, {20.0f, -96.3f});
	append_u32(data, 4);
	append_u16(data, 0);
	return data;
}

// one channel of the same value
Bytes make_steady_sound(int value, std::size_t frame_count)
{
	Bytes file;
	append_text(file, "RIFF");
	append_u32(file, 0);
	append_text(file, "WAVEfmt ");
	append_u32(file, 16);
	append_u16(file, 0xfffe);
	append_u16(file, 1);
	append_u32(file, audio::Mixer::sample_rate);
	append(file, Bytes(8));
	append_text(file, "data");
	append_u32(file, frame_count * 2);
	for (std::size_t i = 0; i < frame_count; i++) append_u16(file, std::size_t(uint16_t(value)));
	return file;
}

struct ObjectData
{
	uint32_t kind = 0;
	uint32_t id = 0;
	Bytes data;
};

Bytes make_bank(uint32_t id, const std::vector<std::pair<uint32_t, Bytes>>& sounds, const std::vector<ObjectData>& objects)
{
	Bytes bank;
	append_text(bank, "BKHD");
	append_u32(bank, 8);
	append_u32(bank, 48);
	append_u32(bank, id);
	Bytes contents;
	append_text(bank, "DIDX");
	append_u32(bank, sounds.size() * 12);
	for (const auto& [sound, data] : sounds)
	{
		append_u32(bank, sound);
		append_u32(bank, contents.size());
		append_u32(bank, data.size());
		append(contents, data);
	}
	append_text(bank, "DATA");
	append_u32(bank, contents.size());
	append(bank, contents);
	Bytes list;
	append_u32(list, objects.size());
	for (const ObjectData& object : objects)
	{
		append_u32(list, object.kind);
		append_u32(list, object.data.size() + 4);
		append_u32(list, object.id);
		append(list, object.data);
	}
	append_text(bank, "HIRC");
	append_u32(bank, list.size());
	append(bank, list);
	return bank;
}

enum Events : uint32_t
{
	PlayShort = 100,
	PlayEndless,
	StopEndless,
	PlaySequence,
	PlayTurns,
	PlayInWorld,
	Quieten,
	StopOthers
};

// two sounds of 480 frames, with a quarter and half of the full value
Bytes make_test_bank()
{
	return make_bank(1, {{1, make_steady_sound(8192, 480)}, {2, make_steady_sound(16384, 480)}},
		{{2, 10, make_sound_node(1, 0, 1)}, {2, 11, make_sound_node(2, 0, 0)}, {2, 12, make_sound_node(1, 20, 1)}, {2, 13, make_sound_node(2, 20, 1)}, {5, 20, make_container({12, 13}, true, true, 0)}, {5, 21, make_container({10, 14}, false, false, 1)},
			{2, 14, make_sound_node(2, 0, 1)}, {2, 15, make_sound_node(2, 0, 0, 0.0f, true)}, {14, far_curve, make_attenuation()}, {3, 30, make_action(0x4011, 10)}, {3, 31, make_action(0x4011, 11)}, {3, 32, make_action(0x1011, 11)}, {3, 33, make_action(0x4011, 20)},
			{3, 34, make_action(0x4011, 21)}, {3, 35, make_action(0x4011, 15)}, {3, 36, make_action(0xa010, 11, -6.0206f)}, {3, 37, make_action(0x1040, 0, 0.0f, {11})}, {4, StopOthers, make_event(37)}, {4, PlayShort, make_event(30)}, {4, PlayEndless, make_event(31)}, {4, StopEndless, make_event(32)}, {4, PlaySequence, make_event(33)},
			{4, PlayTurns, make_event(34)}, {4, PlayInWorld, make_event(35)}, {4, Quieten, make_event(36)}});
}

std::vector<float> mix(audio::Mixer& mixer, std::size_t frame_count)
{
	std::vector<float> samples(frame_count * 2);
	mixer.mix(samples);
	return samples;
}
} // namespace

TEST_CASE("the objects of a bank are read")
{
	const Bytes data = make_test_bank();
	const formats::SoundBank bank = formats::read_sound_bank(data);
	formats::SoundObjects objects;
	CHECK(formats::add_sound_objects(bank, objects).empty());
	CHECK(objects.nodes.at(12).parent == 20);
	CHECK(objects.nodes.at(20).is_sequence);
	CHECK(objects.nodes.at(20).entries.size() == 2);
	CHECK(objects.nodes.at(15).attenuation == far_curve);
	CHECK(objects.attenuations.at(far_curve).volume.size() == 2);
	CHECK(objects.actions.at(36).value == Catch::Approx(-6.0206f));
	// what is damaged is left out
	check_damaged(data, [](std::span<const std::byte> bytes)
	{
		const formats::SoundBank damaged = formats::read_sound_bank(bytes);
		formats::SoundObjects others;
		formats::add_sound_objects(damaged, others);
	});
}

TEST_CASE("the mixer plays events")
{
	const audio::Codebooks codebooks(make_program(400));
	audio::Mixer mixer(codebooks, false);
	CHECK(mixer.add_bank(make_test_bank()) == 1);
	mixer.set_listener({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
	CHECK_FALSE(mixer.post(12345));

	SECTION("a sound ends")
	{
		CHECK(mixer.post(PlayShort));
		const std::vector<float> samples = mix(mixer, 600);
		CHECK(samples[200] == Catch::Approx(0.25f));
		CHECK(samples[201] == Catch::Approx(0.25f));
		CHECK(samples[1100] == 0.0f);
		CHECK_FALSE(mixer.is_playing(audio::Mixer::no_object));
	}
	SECTION("an endless one ends when it is stopped, but only for its object")
	{
		mixer.post(PlayEndless, 5);
		CHECK(mix(mixer, 5000)[9000] == Catch::Approx(0.5f));
		mixer.post(StopEndless, 6);
		CHECK(mix(mixer, 100)[190] == Catch::Approx(0.5f));
		mixer.post(StopEndless, 5);
		mix(mixer, 100);
		CHECK_FALSE(mixer.is_playing(5));
		CHECK(mix(mixer, 100)[50] == 0.0f);
	}
	SECTION("a sequence plays one after another without a gap")
	{
		mixer.post(PlaySequence);
		const std::vector<float> samples = mix(mixer, 1100);
		CHECK(samples[2 * 400] == Catch::Approx(0.25f));
		CHECK(samples[2 * 500] == Catch::Approx(0.5f));
		CHECK(samples[2 * 1000] == 0.0f);
	}
	SECTION("the same one isn't chosen twice in a row")
	{
		float last = 0.0f;
		for (int i = 0; i < 20; i++)
		{
			mixer.post(PlayTurns);
			const float now = mix(mixer, 600)[100];
			CHECK(now > 0.2f);
			CHECK(now != Catch::Approx(last));
			last = now;
		}
	}
	SECTION("what is far away is quiet, and the right side is on the right")
	{
		mixer.set_position(7, {8.0f, 0.0f, 0.0f});
		mixer.post(PlayInWorld, 7);
		std::vector<float> samples = mix(mixer, 100);
		CHECK(std::abs(samples[100]) < 0.01f);
		CHECK(samples[101] > 0.6f);
		mixer.set_position(7, {0.0f, 25.0f, 0.0f});
		mix(mixer, 100);
		CHECK(std::abs(mix(mixer, 100)[101]) < 0.001f);
	}
	SECTION("actions change the volume")
	{
		mixer.post(PlayEndless);
		mixer.post(Quieten);
		CHECK(mix(mixer, 100)[100] == Catch::Approx(0.25f).epsilon(0.01));
	}
	SECTION("everything but the exceptions is stopped")
	{
		mixer.post(PlayEndless, 5);
		mixer.post(PlayShort, 6);
		mix(mixer, 10);
		mixer.post(StopOthers);
		mix(mixer, 10);
		CHECK(mixer.is_playing(5));
		CHECK_FALSE(mixer.is_playing(6));
	}
	SECTION("without the bank, it is silent")
	{
		mixer.post(PlayEndless);
		mixer.remove_bank(1);
		CHECK(mix(mixer, 100)[100] == 0.0f);
		CHECK_FALSE(mixer.has_event(PlayEndless));
	}
}
