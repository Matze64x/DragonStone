#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "audio/codebooks.hpp"
#include "audio/sound_decoder.hpp"
#include "formats/sound_bank.hpp"
#include "formats/sound_objects.hpp"

namespace audio
{
// Plays the events of the banks that it has: chooses the sounds, and mixes them for two speakers. It only makes samples, whoever wants to hear them has to ask for them.
class Mixer
{
public:
	// what sounds are played for: a character, an item...; none is for those that aren't at any place
	using Object = uint64_t;
	static constexpr Object no_object = 0;
	static constexpr uint32_t sample_rate = 48000;

	// The tables have to outlive it. What the original does with everything together at the end can be left out.
	explicit Mixer(const Codebooks& codebooks, bool evens_out = true) : codebooks(codebooks), evens_out(evens_out) {}

	bool has_bank(uint32_t id) const { return banks.contains(id); }
	// Returns its number. One that is there already stays. Throws a FormatError if it isn't valid.
	uint32_t add_bank(std::vector<std::byte> data);
	// Sounds that need it end.
	void remove_bank(uint32_t id);

	bool has_event(uint32_t event) const { return objects.events.contains(event); }
	// Returns false if no bank has the event.
	bool post(uint32_t event, Object object = no_object);
	bool is_playing(Object object) const;
	// Everything that it plays ends within this time.
	void stop(Object object, float seconds);
	void stop_all(float seconds);

	// in meters, with the third axis up
	void set_listener(glm::vec3 position, glm::vec3 right);
	// sounds of objects without a position are heard as if they were at the listener
	void set_position(Object object, glm::vec3 position) { positions[object] = position; }
	void forget(Object object);
	// how loud a group of sounds and all below it are, 1 by default
	void set_group_gain(uint32_t bus, float gain) { group_gains[bus] = gain; }

	// adds nothing: the samples for left and right in turns are replaced
	void mix(std::span<float> samples);

private:
	struct Bank
	{
		std::vector<std::byte> data;
		formats::SoundBank contents;
	};
	struct Sound
	{
		uint32_t bank = 0;
		std::span<const std::byte> data;
	};
	// a value on its way to another one
	struct Fade
	{
		float value = 0.0f;
		float target = 0.0f;
		// per second
		float speed = 0.0f;

		void go_to(float new_target, float seconds);
		void advance(float seconds);
	};
	// a node that is being played; the last one of a voice makes the sound, those before have chosen it
	struct Level
	{
		uint32_t node = 0;
		uint32_t loops_left = 0;
		bool is_endless = false;
		// of its entries, in this round
		uint32_t played_count = 0;
	};
	struct Voice
	{
		uint32_t root = 0;
		Object object = no_object;
		uint64_t delay_frames = 0;
		Fade gain;
		bool ends_after_fade = false;
		bool is_paused = false;
		bool is_over = false;
		std::vector<Level> levels;

		// the current sound; null during a pause
		uint32_t bank = 0;
		std::unique_ptr<SoundDecoder> decoder;
		uint64_t silent_frames = 0;
		float random_volume = 0.0f;
		float random_pitch = 0.0f;
		// two channels, and how far they have been used, in frames
		std::vector<float> samples;
		double sample_position = 0.0;
		glm::vec2 filtered{0.0f};
		// what the last samples were multiplied with, so that nothing jumps
		glm::vec2 last_gain{-1.0f};
	};
	// what an event does only after a while
	struct Later
	{
		formats::SoundAction action;
		Object object = no_object;
		uint64_t frames = 0;
	};
	// what has been chosen before
	struct History
	{
		std::vector<uint32_t> last;
		uint32_t next = 0;
	};

	const Codebooks& codebooks;
	bool evens_out = true;
	std::map<uint32_t, std::unique_ptr<Bank>> banks;
	formats::SoundObjects objects;
	std::unordered_map<uint32_t, Sound> sounds;
	std::vector<std::unique_ptr<Voice>> voices;
	std::vector<Later> later_actions;
	std::unordered_map<Object, glm::vec3> positions;
	std::map<std::pair<uint32_t, Object>, Fade> volumes;
	std::unordered_map<uint32_t, History> histories;
	std::unordered_map<uint32_t, float> group_gains;
	glm::vec3 listener{0.0f};
	glm::vec3 listener_right{1.0f, 0.0f, 0.0f};
	std::minstd_rand random;
	// of everything together, as an average of the last moments
	float loudness = 0.0f;

	const formats::SoundNode* find_node(uint32_t id) const;
	bool is_below(uint32_t node, uint32_t ancestor) const;
	float choose(const formats::SoundValue& value);
	void act(const formats::SoundAction& action, Object object);
	// Goes down to a sound. Returns false if there is none.
	bool enter(Voice& voice, uint32_t node);
	std::optional<uint32_t> choose_entry(uint32_t id, const formats::SoundNode& node);
	// what comes after the current sound; the voice may be over then
	void go_on(Voice& voice);
	void collect(Voice& voice);
	void mix(Voice& voice, std::span<float> samples);
	void even_out(std::span<float> samples);
};
} // namespace audio
