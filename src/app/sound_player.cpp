#include "app/sound_player.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <utility>

#include <SDL3/SDL.h>
#include <spdlog/spdlog.h>

#include "app/settings.hpp"
#include "formats/sound_bank.hpp"
#include "formats/text.hpp"

namespace app
{
namespace
{
constexpr std::string_view bank_directory = "Sound/Soundbanks/Win32/2009_1/";
// with the voices of the dialogs
constexpr std::string_view localized_directory = "English(US)/";

// The groups of sounds, by their numbers; their names aren't in the game.
constexpr std::array<uint32_t, 2> music_groups{350279043, 15312309};
constexpr std::array<uint32_t, 2> speech_groups{313184987, 339916493};
// interface, surroundings, fights and creatures, steps
constexpr std::array<uint32_t, 5> effect_groups{928152827, 651926185, 307102234, 180751767, 816130980};

struct StreamDeleter
{
	void operator()(SDL_AudioStream* stream) const { SDL_DestroyAudioStream(stream); }
};

template<class... Functions>
struct Overloaded : Functions...
{
	using Functions::operator()...;
};
} // namespace

SoundPlayer::SoundPlayer(const formats::GameFiles& files, const std::filesystem::path& game_directory, bool has_sound) : files(files), has_sound(has_sound)
{
	if (!has_sound) return;
	reader = std::jthread([this](const std::stop_token& stop) { read_banks(stop); });
	player = std::jthread([this, path = game_directory / "bin" / "Divinity2.exe"](const std::stop_token& stop)
	{
		try
		{
			play(stop, path);
		}
		catch (const std::exception& e)
		{
			spdlog::warn("There is no sound: {}", e.what());
		}
	});
	// what the original always has
	for (const std::string_view name : {"Init", "Interface_Win32", "General_Sounds", "Exp_General_Sounds"}) load_bank(name);
}

SoundPlayer::~SoundPlayer() = default;

void SoundPlayer::give(Command command)
{
	if (!has_sound) return;
	const std::scoped_lock lock(mutex);
	commands.push_back(std::move(command));
}

void SoundPlayer::load_bank(std::string_view name)
{
	if (!has_sound || name.empty()) return;
	const std::string key = formats::to_lower(name);
	if (bank_uses[key]++ > 0) return;
	{
		const std::scoped_lock lock(mutex);
		banks_to_read.push_back(key);
		missing_bank_count++;
	}
	has_banks_to_read.notify_one();
}

void SoundPlayer::unload_bank(std::string_view name)
{
	const std::string key = formats::to_lower(name);
	const auto found = bank_uses.find(key);
	if (found == bank_uses.end() || --found->second > 0) return;
	bank_uses.erase(found);
	{
		const std::scoped_lock lock(mutex);
		// it may not even have been read
		if (std::erase(banks_to_read, key) > 0)
		{
			missing_bank_count--;
			return;
		}
	}
	give(RemoveBank{key});
}

void SoundPlayer::post(std::string_view event, Object object)
{
	const std::string name(event);
	post(std::span(&name, 1), object);
}

void SoundPlayer::post(std::span<const std::string> events, Object object)
{
	if (!has_sound) return;
	Event event{.object = object};
	for (const std::string& name : events) event.ids.push_back(formats::get_sound_id(name));
	const std::scoped_lock lock(mutex);
	commands.push_back(std::move(event));
	if (object != audio::Mixer::no_object) playing.insert(object);
}

void SoundPlayer::stop(Object object, float seconds)
{
	give(Stop{.object = object, .seconds = seconds});
}

void SoundPlayer::stop_all(float seconds)
{
	give(Stop{.object = {}, .seconds = seconds});
}

void SoundPlayer::set_listener(glm::vec3 position, glm::vec3 right)
{
	give(Listener{.position = position, .right = right});
}

void SoundPlayer::set_position(Object object, glm::vec3 position)
{
	give(Position{.object = object, .position = position});
}

void SoundPlayer::forget(Object object)
{
	give(Forget{object});
}

void SoundPlayer::set_volumes(const Settings& settings)
{
	give(Volumes{.music = settings.music_volume, .speech = settings.speech_volume, .effects = settings.effect_volume});
}

bool SoundPlayer::is_playing(Object object) const
{
	const std::scoped_lock lock(mutex);
	return playing.contains(object);
}

void SoundPlayer::read_banks(const std::stop_token& stop)
{
	while (true)
	{
		std::string name;
		{
			std::unique_lock lock(mutex);
			if (!has_banks_to_read.wait(lock, stop, [&] { return !banks_to_read.empty(); })) return;
			name = std::move(banks_to_read.front());
			banks_to_read.erase(banks_to_read.begin());
		}
		std::vector<std::byte> data;
		try
		{
			const formats::GameFiles::Entry* entry = files.find(std::format("{}{}.bnk", bank_directory, name));
			if (!entry) entry = files.find(std::format("{}{}{}.bnk", bank_directory, localized_directory, name));
			if (entry) data = files.read(*entry);
			else spdlog::warn("There is no sound bank {}", name);
		}
		catch (const std::exception& e)
		{
			spdlog::warn("The sound bank {} can't be read: {}", name, e.what());
		}
		give(AddBank{.name = std::move(name), .data = std::move(data)});
	}
}

void SoundPlayer::play(const std::stop_token& stop, const std::filesystem::path& program_path)
{
	std::vector<char> program;
	{
		std::ifstream file(program_path, std::ios::binary);
		program.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}
	const audio::Codebooks codebooks(std::as_bytes(std::span(program)));
	program = {};
	audio::Mixer mixer(codebooks);

	if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) throw std::runtime_error(SDL_GetError());
	const SDL_AudioSpec spec{.format = SDL_AUDIO_F32, .channels = 2, .freq = int(audio::Mixer::sample_rate)};
	const std::unique_ptr<SDL_AudioStream, StreamDeleter> stream(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr));
	if (!stream) throw std::runtime_error(SDL_GetError());
	SDL_ResumeAudioStreamDevice(stream.get());

	std::map<std::string, uint32_t> bank_ids;
	// that have been unloaded before they were here
	std::multiset<std::string> unwanted_banks;
	// events whose bank may still come
	std::vector<Event> waiting;
	std::vector<Command> now;
	std::vector<float> samples(512 * 2);
	const int block_size = int(samples.size() * sizeof(float));
	// enough for the time that this thread may have to wait
	constexpr int block_count = 5;
	while (!stop.stop_requested())
	{
		bool may_come = false;
		{
			const std::scoped_lock lock(mutex);
			now.clear();
			std::swap(now, commands);
			for (const Command& command : now)
			{
				if (std::holds_alternative<AddBank>(command)) missing_bank_count--;
			}
			may_come = missing_bank_count > 0;
		}
		const auto set_groups = [&](std::span<const uint32_t> groups, float gain)
		{
			for (const uint32_t group : groups) mixer.set_group_gain(group, gain);
		};
		const Overloaded handle{
			[&](AddBank& bank)
			{
				if (const auto found = unwanted_banks.find(bank.name); found != unwanted_banks.end())
				{
					unwanted_banks.erase(found);
					return;
				}
				// it has been there even if it can't be used
				bank_ids[bank.name] = 0;
				if (bank.data.empty()) return;
				try
				{
					bank_ids[bank.name] = mixer.add_bank(std::move(bank.data));
				}
				catch (const std::exception& e)
				{
					spdlog::warn("The sound bank {} can't be used: {}", bank.name, e.what());
				}
			},
			[&](const RemoveBank& bank)
			{
				if (const auto found = bank_ids.find(bank.name); found != bank_ids.end())
				{
					mixer.remove_bank(found->second);
					bank_ids.erase(found);
				}
				else unwanted_banks.insert(bank.name);
			},
			[&](const Event& event) { waiting.push_back(event); },
			[&](const Stop& command)
			{
				std::erase_if(waiting, [&](const Event& event) { return !command.object || event.object == *command.object; });
				if (command.object) mixer.stop(*command.object, command.seconds);
				else mixer.stop_all(command.seconds);
			},
			[&](const Listener& listener) { mixer.set_listener(listener.position, listener.right); },
			[&](const Position& position) { mixer.set_position(position.object, position.position); },
			[&](const Forget& command) { mixer.forget(command.object); },
			[&](const Volumes& volumes)
			{
				set_groups(music_groups, volumes.music);
				set_groups(speech_groups, volumes.speech);
				set_groups(effect_groups, volumes.effects);
			}};
		for (Command& command : now)
		{
			std::visit(handle, command);
			// in the order that they were given in
			std::erase_if(waiting, [&](const Event& event) { return std::ranges::any_of(event.ids, [&](uint32_t id) { return mixer.post(id, event.object); }); });
		}
		if (!may_come) waiting.clear();

		while (SDL_GetAudioStreamQueued(stream.get()) < block_size * block_count)
		{
			if (is_paused) std::ranges::fill(samples, 0.0f);
			else mixer.mix(samples);
			if (!SDL_PutAudioStreamData(stream.get(), samples.data(), block_size)) throw std::runtime_error(SDL_GetError());
		}
		{
			const std::scoped_lock lock(mutex);
			std::erase_if(playing, [&](Object object)
			{
				const auto is_event = [&](const Event& event) { return event.object == object; };
				const bool is_coming = std::ranges::any_of(waiting, is_event) || std::ranges::any_of(commands, [&](const Command& command) { return std::holds_alternative<Event>(command) && is_event(std::get<Event>(command)); });
				return !is_coming && !mixer.is_playing(object);
			});
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(8));
	}
}
} // namespace app
