#include "game/packets.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>

#include "formats/error.hpp"
#include "game/archive.hpp"

namespace game
{
// names of items, skills and meshes; everything longer is made up
constexpr std::size_t max_name_size = 200;

template<class Archive>
void transfer(Archive& archive, glm::vec2& value)
{
	for (int i = 0; i < 2; i++) transfer(archive, value[i]);
}

template<class Archive>
void transfer_name(Archive& archive, std::string& name)
{
	transfer(archive, name);
	require(name.size() <= max_name_size);
}

template<class Archive>
void transfer(Archive& archive, PlayerInput::Command& value)
{
	transfer_enum(archive, value.kind, PlayerInput::Command::Kind::ChangeForm);
	transfer(archive, value.number);
	transfer_name(archive, value.slot);
	transfer_name(archive, value.target);
}

template<class Archive>
void transfer(Archive& archive, HeroLook& value)
{
	transfer(archive, value.is_female);
	for (std::string* const name : {&value.head, &value.hair, &value.voice}) transfer_name(archive, *name);
}

template<class Archive>
void transfer(Archive& archive, PlayerInput& value)
{
	// most inputs have nothing but a direction
	bool* const flags[] = {&value.movement.walks, &value.movement.jumps, &value.movement.attacks, &value.interacts, &value.skips, &value.ends_video};
	uint32_t bits = 0;
	for (std::size_t i = 0; i < std::size(flags); i++) bits |= uint32_t(*flags[i]) << i;
	archive.transfer_word(bits);
	require(bits >> std::size(flags) == 0);
	for (std::size_t i = 0; i < std::size(flags); i++) *flags[i] = (bits >> i & 1u) != 0;
	transfer_all(archive, value.movement.direction, value.movement.climb, value.movement.aim, value.choice, value.command, value.skill, value.look);
	// nobody is faster than the others
	constexpr float max_length = 1.001f;
	require(glm::length(value.movement.direction) <= max_length && std::abs(value.movement.climb) <= max_length && glm::length(value.movement.aim) <= max_length);
}

template<class Archive>
void transfer(Archive& archive, Tick::Seat& value)
{
	transfer_all(archive, value.input, value.last_number);
}

template<class Archive>
void transfer(Archive& archive, Tick& value)
{
	transfer(archive, value.seats);
}

template<class Archive>
void transfer(Archive& archive, Snapshot::Seat& value)
{
	transfer_all(archive, value.player, value.hero, value.place);
}

template<class Archive>
void transfer(Archive& archive, Snapshot& value)
{
	// like a file, with its version and its checksum
	std::string file;
	if constexpr (!Archive::is_reading)
	{
		const std::vector<std::byte> data = write_save(value.save);
		file.assign(reinterpret_cast<const char*>(data.data()), data.size());
	}
	transfer_all(archive, file, value.seed, value.seats);
	require(!value.seats.empty());
	if constexpr (Archive::is_reading) value.save = read_save(std::as_bytes(std::span(file)));
}

namespace
{
// Two keys at once make a direction longer, and an aim is as long as the way there. The game only needs where they lead.
PlayerInput shorten(PlayerInput input)
{
	const auto limit = [](auto& way)
	{
		const float length = glm::length(way);
		if (!std::isfinite(length)) way = {};
		else if (length > 1.0f) way /= length;
	};
	limit(input.movement.direction);
	limit(input.movement.aim);
	input.movement.climb = std::clamp(input.movement.climb, -1.0f, 1.0f);
	return input;
}

template<class T>
std::vector<std::byte> write(T value)
{
	Writer writer;
	transfer(writer, value);
	return std::move(writer.data);
}

template<class T>
T read(std::span<const std::byte> data)
{
	Reader reader(data, format_version);
	T value;
	transfer(reader, value);
	require(reader.is_at_end());
	return value;
}
} // namespace

std::vector<std::byte> write_input(uint32_t number, const PlayerInput& input) { return write(std::pair(number, shorten(input))); }
std::pair<uint32_t, PlayerInput> read_input(std::span<const std::byte> data) { return read<std::pair<uint32_t, PlayerInput>>(data); }
std::vector<std::byte> write_tick(const Tick& tick)
{
	Tick copy = tick;
	for (Tick::Seat& seat : copy.seats) seat.input = shorten(std::move(seat.input));
	return write(std::move(copy));
}
Tick read_tick(std::span<const std::byte> data) { return read<Tick>(data); }
std::vector<std::byte> write_hero(const rpg::Hero& hero) { return write(hero); }
rpg::Hero read_hero(std::span<const std::byte> data) { return read<rpg::Hero>(data); }
std::vector<std::byte> write_snapshot(const Snapshot& snapshot) { return write(snapshot); }
Snapshot read_snapshot(std::span<const std::byte> data) { return read<Snapshot>(data); }
} // namespace game
