#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "formats/sound_bank.hpp"

namespace formats
{
// a value, and how much may be added to it at random
struct SoundValue
{
	float value = 0.0f;
	float min = 0.0f;
	float max = 0.0f;
};

// What plays sounds: a single one, or others that it chooses from. The values of its parents are added to its own.
struct SoundNode
{
	enum class Kind : uint8_t
	{
		Sound,
		// a pause
		Silence,
		// plays its children one at a time
		Container,
		// only has values for its children
		Mixer
	};
	struct Entry
	{
		uint32_t node = 0;
		uint32_t weight = 0;
	};

	Kind kind = Kind::Sound;
	uint32_t parent = 0;
	// 0 if it is that of the parent
	uint32_t bus = 0;
	// in decibels
	SoundValue volume;
	// in hundredths of a semitone
	SoundValue pitch;
	// from 0 to 100
	SoundValue low_pass;
	// whether it has its own instead of that of the parent
	bool has_position = false;
	bool is_in_world = false;
	uint32_t attenuation = 0;

	// of a Sound, in a bank
	uint32_t sound = 0;
	// of a Silence
	SoundValue seconds;
	// 0 for no end
	uint32_t loop_count = 1;
	// of a Container
	bool is_sequence = false;
	// goes on with the next one by itself
	bool is_continuous = false;
	// how many of the last ones aren't chosen again
	uint32_t avoid_count = 0;
	std::vector<Entry> entries;
};

struct SoundAction
{
	enum class Kind : uint32_t
	{
		Stop = 0x10,
		Pause = 0x20,
		Resume = 0x30,
		Play = 0x40,
		SetVolume = 0xa0,
		ResetVolume = 0xb0
	};

	// others are possible
	Kind kind = Kind::Play;
	// only what the same object plays
	bool is_for_object = false;
	// 0 for everything but the exceptions
	uint32_t target = 0;
	std::vector<uint32_t> exceptions;
	uint32_t delay_milliseconds = 0;
	uint32_t fade_milliseconds = 0;
	float value = 0.0f;
};

// how a sound changes with the distance
struct SoundAttenuation
{
	struct Point
	{
		float x = 0.0f;
		float y = 0.0f;
	};

	// in decibels over meters
	std::vector<Point> volume;
	// from 0 to 100
	std::vector<Point> low_pass;
};

// a group of sounds, whose volume can be changed together
struct SoundBus
{
	uint32_t parent = 0;
	float volume = 0.0f;
};

// what the banks have, by their numbers
struct SoundObjects
{
	std::unordered_map<uint32_t, SoundNode> nodes;
	std::unordered_map<uint32_t, SoundAction> actions;
	// the actions of each event
	std::unordered_map<uint32_t, std::vector<uint32_t>> events;
	std::unordered_map<uint32_t, SoundAttenuation> attenuations;
	std::unordered_map<uint32_t, SoundBus> buses;
};

// Kinds that the game hardly uses are left out. What can't be read is left out as well, and described in the result.
std::vector<std::string> add_sound_objects(const SoundBank& bank, SoundObjects& objects);
} // namespace formats
