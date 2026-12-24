#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <variant>
#include <vector>

#include <glm/glm.hpp>

#include "audio/mixer.hpp"
#include "formats/game_files.hpp"

namespace app
{
struct Settings;

// Plays the sounds and the music of the game. Everything happens on threads of its own, so nothing has to wait for it. Without sound, or if it can't be played, all of it does nothing.
class SoundPlayer
{
public:
	using Object = audio::Mixer::Object;

	// The files have to outlive it.
	SoundPlayer(const formats::GameFiles& files, const std::filesystem::path& game_directory, bool has_sound);
	~SoundPlayer();
	SoundPlayer(const SoundPlayer&) = delete;
	SoundPlayer& operator=(const SoundPlayer&) = delete;

	// By its name, such as "MU_TitleScreen". It stays until it has been unloaded as often as loaded.
	void load_bank(std::string_view name);
	void unload_bank(std::string_view name);
	// Those of banks that are still being loaded are played as soon as possible. Nothing happens if there is no such event.
	void post(std::string_view event, Object object = audio::Mixer::no_object);
	// the first one that there is
	void post(std::span<const std::string> events, Object object);
	void stop(Object object, float seconds);
	void stop_all(float seconds);
	// in meters
	void set_listener(glm::vec3 position, glm::vec3 right);
	void set_position(Object object, glm::vec3 position);
	void forget(Object object);
	void set_volumes(const Settings& settings);
	// Everything stops until it goes on, such as during a video.
	void set_paused(bool value) { is_paused = value; }
	// also if it is only about to be
	bool is_playing(Object object) const;

private:
	struct AddBank
	{
		std::string name;
		std::vector<std::byte> data;
	};
	struct RemoveBank
	{
		std::string name;
	};
	struct Event
	{
		std::vector<uint32_t> ids;
		Object object = audio::Mixer::no_object;
	};
	struct Stop
	{
		// everything if there is none
		std::optional<Object> object;
		float seconds = 0.0f;
	};
	struct Listener
	{
		glm::vec3 position{0.0f};
		glm::vec3 right{1.0f, 0.0f, 0.0f};
	};
	struct Position
	{
		Object object = audio::Mixer::no_object;
		glm::vec3 position{0.0f};
	};
	struct Forget
	{
		Object object = audio::Mixer::no_object;
	};
	struct Volumes
	{
		float music = 1.0f;
		float speech = 1.0f;
		float effects = 1.0f;
	};
	using Command = std::variant<AddBank, RemoveBank, Event, Stop, Listener, Position, Forget, Volumes>;

	const formats::GameFiles& files;
	bool has_sound = true;
	std::atomic<bool> is_paused = false;
	// how often each bank has been loaded; only for the thread that uses the player
	std::map<std::string, uint32_t> bank_uses;

	mutable std::mutex mutex;
	std::condition_variable_any has_banks_to_read;
	std::vector<std::string> banks_to_read;
	// those that are to be read, or have been, but aren't in the mixer yet
	std::size_t missing_bank_count = 0;
	std::vector<Command> commands;
	std::unordered_set<Object> playing;

	// they use everything above
	std::jthread reader;
	std::jthread player;

	void give(Command command);
	void read_banks(const std::stop_token& stop);
	void play(const std::stop_token& stop, const std::filesystem::path& program_path);
};
} // namespace app
