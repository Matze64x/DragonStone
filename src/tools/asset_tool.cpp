#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <print>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "audio/codebooks.hpp"
#include "audio/mixer.hpp"
#include "audio/sound_decoder.hpp"
#include "formats/character_catalog.hpp"
#include "formats/game_files.hpp"
#include "formats/gamebryo_file.hpp"
#include "formats/initial_save.hpp"
#include "formats/kfm.hpp"
#include "formats/nif.hpp"
#include "formats/osiris.hpp"
#include "formats/physics_scene.hpp"
#include "formats/sound_bank.hpp"
#include "formats/sound_objects.hpp"
#include "formats/spt.hpp"
#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "game/game.hpp"
#include "game/packets.hpp"
#include "game/visitors.hpp"
#include "model/animation.hpp"
#include "model/character_library.hpp"
#include "model/loader.hpp"
#include "model/model.hpp"
#include "model/texture_cache.hpp"
#include "sim/characters.hpp"
#include "sim/collision.hpp"
#include "sim/geometry.hpp"
#include "sim/navigation.hpp"
#include "rpg/random.hpp"
#include "sim/script_host.hpp"
#include "sim/simulation.hpp"
#include "story/story_machine.hpp"
#include "tools/xml_names.hpp"
#include "tools/review.hpp"
#include "tools/ways.hpp"
#include "world/items.hpp"
#include "world/dialogs.hpp"
#include "world/level.hpp"
#include "world/quests.hpp"
#include "world/triggers.hpp"

namespace
{
constexpr std::string_view usage =
	"Usage: asset_tool <command> <game directory> ...\n"
	"  list <game directory> [text]                 list the files whose names contain <text>, with their unpacked sizes\n"
	"  extract <game directory> <directory> [text]  unpack the files whose names contain <text>\n"
	"  xml <game directory> <name>                  print one of the game's XML files as text\n"
	"  animations <game directory> <name>           list the animations of a KFM or CAT file\n"
	"  sounds <game directory> <bank> <directory>   unpack the sounds of a bank as WAV files\n"
	"  play <game directory> <bank> <event> <seconds> <file>   play an event into a WAV file\n"
	"  verify-sounds <game directory>               unpack every sound\n"
	"  verify <game directory>                      unpack every file and parse the known formats\n"
	"  verify-models <game directory>               build the model and the animations of every file that has some\n"
	"  verify-scripts <game directory>              load every script\n"
	"  verify-story <game directory>                play the stories without a game\n"
	"  verify-game <game directory> [text]          play in every level whose name contains <text>\n"
	"  verify-coop <game directory> [text]          the same with two players\n"
	"  review <game directory> [text]               tell what looks wrong with the doors and people of every level whose name contains <text>\n"
	"  ways <game directory> [text]                 tell what players can't get to in every level whose name contains <text>\n"
	"  scene <game directory> <level> <commands> <seconds>   play a scene of the story and tell what happens\n"
	"  verify-levels <game directory> [text]        load every level whose name contains <text> and tell what is missing in it\n";

bool contains_text(const formats::GameFiles::Entry& entry, std::string_view text)
{
	return text.empty() || formats::to_lower(entry.name).contains(formats::to_lower(text));
}

// names come from the archives, so they must not lead out of the target directory
std::filesystem::path to_relative_path(const std::string& name)
{
	const std::filesystem::path path(name);
	const bool leaves_directory = std::ranges::any_of(path, [](const std::filesystem::path& part) { return part == ".."; });
	if (path.empty() || path.has_root_path() || leaves_directory || name.contains(':')) throw std::runtime_error(std::format("Refusing to write the file \"{}\"", name));
	return path;
}

void list(const formats::GameFiles& files, std::string_view text)
{
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		if (contains_text(entry, text)) std::println("{:>10}  {}  ({})", entry.unpacked_byte_size == 0 ? entry.stored_byte_size : entry.unpacked_byte_size, entry.name, files.get_archive(entry).filename().string());
	}
}

void extract(const formats::GameFiles& files, const std::filesystem::path& directory, std::string_view text)
{
	std::size_t count = 0;
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		if (!contains_text(entry, text)) continue;
		const std::filesystem::path path = directory / to_relative_path(entry.name);
		std::filesystem::create_directories(path.parent_path());
		const std::vector<std::byte> data = files.read(entry);
		std::ofstream file(path, std::ios::binary);
		file.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
		file.close();
		if (!file) throw std::runtime_error(std::format("Failed to write {}", path.string()));
		count++;
	}
	std::println("Extracted {} files", count);
}

std::string escape_xml(std::string_view text)
{
	std::string escaped;
	for (const char c : text)
	{
		if (c == '&') escaped += "&amp;";
		else if (c == '<') escaped += "&lt;";
		else if (c == '>') escaped += "&gt;";
		else if (c == '"') escaped += "&quot;";
		else escaped += c;
	}
	return escaped;
}

void print_xml(const formats::XmlElement& element, const tools::XmlNames& names, std::size_t depth)
{
	const std::string name = names.get(element.get_name_hash());
	std::print("{}<{}", std::string(depth, '\t'), name);
	for (std::size_t i = 0; i < element.get_attribute_count(); i++)
	{
		const formats::XmlElement::Attribute attribute = element.get_attribute(i);
		std::print(" {}=\"{}\"", names.get(attribute.name_hash), escape_xml(attribute.value));
	}
	// most of the texts are only what was between the tags to indent them
	const std::string_view text = element.get_text();
	const bool has_text = text.find_first_not_of(" \t\r\n") != std::string_view::npos;
	const formats::XmlElement::Children children = element.get_children();
	const bool has_children = children.begin() != children.end();
	std::print("{}", has_text || has_children ? ">" : "/>");
	if (has_text) std::print("{}", escape_xml(text));
	if (has_children)
	{
		std::println("");
		for (const formats::XmlElement child : children) print_xml(child, names, depth + 1);
		std::print("{}", std::string(depth, '\t'));
	}
	if (has_text || has_children) std::print("</{}>", name);
	std::println("");
}

void print_xml(const formats::GameFiles& files, const std::filesystem::path& game_directory, std::string_view name)
{
	const formats::GameFiles::Entry* const entry = files.find(name);
	if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", name));
	const formats::XmlDocument document(files.read(*entry));
	print_xml(document.get_root(), tools::XmlNames(game_directory / "bin" / "Divinity2.exe"), 0);
}

// throws if the data has a known format but isn't valid
void parse(std::string_view name, std::span<const std::byte> data)
{
	// a few XML files, which only the original's navigation needs, are plain text
	if (name.ends_with(".xml") && !name.contains("/ai/")) formats::XmlDocument{data};
	else if (name.ends_with(".kfm")) formats::read_kfm(data);
	else if (name.ends_with(".osi")) formats::read_osiris(data);
	else if (name.ends_with(".spt")) formats::read_spt(data);
	else if (name.ends_with("/physics.nxb")) formats::read_physics_scene(data);
	else if (name.ends_with("/init_savegame.dsg")) formats::read_map_markers(formats::unpack_initial_save(data));
	else if (formats::is_gamebryo_file(data)) formats::read_nif(data);
}

// Calls the function for all files, which may throw if there is something wrong with one; returns the number of those.
template<class Check>
std::size_t check_files(const formats::GameFiles& files, const Check& check)
{
	const std::span<const formats::GameFiles::Entry> entries = files.get_entries();
	std::atomic<std::size_t> next = 0;
	std::atomic<std::size_t> failure_count = 0;
	std::mutex output;
	const auto work = [&]
	{
		for (std::size_t i = next++; i < entries.size(); i = next++)
		{
			try
			{
				check(entries[i]);
			}
			catch (const std::exception& e)
			{
				const std::scoped_lock lock(output);
				std::println(stderr, "{}: {}", entries[i].name, e.what());
				failure_count++;
			}
		}
	};
	{
		// leaves something of the computer to others
		std::vector<std::jthread> threads;
		for (unsigned int i = 0; i < std::max(std::thread::hardware_concurrency() / 2, 1u); i++) threads.emplace_back(work);
	}
	return failure_count;
}

std::size_t verify(const formats::GameFiles& files)
{
	std::atomic<uint64_t> byte_size = 0;
	const std::size_t failure_count = check_files(files, [&](const formats::GameFiles::Entry& entry)
	{
		const std::vector<std::byte> data = files.read(entry);
		byte_size += data.size();
		parse(formats::to_lower(entry.name), data);
	});
	std::println("{} files, {} bytes unpacked, {} failures", files.get_entries().size(), byte_size.load(), failure_count);
	return failure_count;
}

// How much larger or smaller a mesh is when its bones place it than it was made. The skeleton stands differently, but it must not tear the mesh apart.
float find_distortion(const model::Model& model, const model::Mesh& mesh, std::span<const glm::mat4> places)
{
	model::Bounds made;
	for (const model::Vertex& vertex : mesh.vertices) made.add(vertex.position);
	const model::Bounds placed = model::find_bounds({.nodes = model.nodes, .meshes = {mesh}}, places);
	const float made_size = glm::length(made.max - made.min);
	const float placed_size = glm::length(placed.max - placed.min);
	return std::max(made_size, placed_size) / std::max(std::min(made_size, placed_size), 0.001f);
}

std::size_t verify_models(const formats::GameFiles& files)
{
	const formats::CharacterCatalog catalog = model::load_character_catalog(files);
	std::atomic<std::size_t> model_count = 0;
	std::atomic<std::size_t> mesh_count = 0;
	std::atomic<std::size_t> untextured_count = 0;
	std::atomic<std::size_t> animation_count = 0;
	const std::size_t failure_count = check_files(files, [&](const formats::GameFiles::Entry& entry)
	{
		const std::string name = formats::to_lower(entry.name);
		const bool is_model = name.ends_with(".cat") || name.ends_with(".item") || name.ends_with(".kf") || (name.ends_with(".nif") && !name.starts_with("win32/textures/"));
		if (!is_model) return;
		model::TextureCache textures(files);
		const model::AnimatedModel loaded = model::load_model(files, catalog, entry.name, textures);
		model_count++;
		mesh_count += loaded.model.meshes.size();
		untextured_count += std::size_t(std::ranges::count_if(loaded.model.meshes, [](const model::Mesh& mesh) { return !mesh.material.color; }));
		animation_count += loaded.animations.size();
		std::vector<model::Pose> poses = loaded.model.get_poses();
		const std::vector<glm::mat4> places = loaded.model.place_nodes(poses);
		for (const model::Mesh& mesh : loaded.model.meshes)
		{
			constexpr float max_distortion = 2.0f;
			// others are swarms of animals, or things that are smaller than they were made
			if (mesh.skinning.empty() || !name.starts_with("win32/characters/")) continue;
			const float distortion = find_distortion(loaded.model, mesh, places);
			if (!(distortion < max_distortion)) throw std::runtime_error(std::format("The bones change the size of the mesh \"{}\" by a factor of {:.2f}", mesh.name, distortion));
		}
		for (const model::Animation& animation : loaded.animations) animation.apply(animation.get_duration() / 2.0f, animation.find_nodes(loaded.model), poses);
		const model::Bounds bounds = model::find_bounds(loaded.model, loaded.model.place_nodes(poses));
		const glm::vec3 size = bounds.is_empty() ? glm::vec3(0.0f) : bounds.max - bounds.min;
		if (!std::isfinite(size.x + size.y + size.z)) throw std::runtime_error("The animated model has no valid size");
	});
	std::println("{} models, {} meshes ({} without a texture), {} animations, {} failures", model_count.load(), mesh_count.load(), untextured_count.load(), animation_count.load(), failure_count);
	return failure_count;
}

// a game in which nothing exists, but that does what the story waits for
class EmptyGame : public story::StoryHost
{
public:
	// raised one after the other
	std::vector<std::pair<std::string, story::Tuple>> events;
	std::map<std::string, std::size_t> call_counts;

	void call(const std::string& name, std::span<const story::Value> parameters) override
	{
		call_counts[name]++;
		const story::Tuple values(parameters.begin(), parameters.end());
		if (name == "SetGlobalEvent") events.emplace_back("EventGlobalEventSet", values);
		else if (name == "ClearGlobalEvent") events.emplace_back("EventGlobalEventCleared", values);
		else if (name == "LaunchTimer") events.emplace_back("EngineTimerFinished", story::Tuple{values[0], values[2]});
		else if (name == "StartDialog") events.emplace_back("EngineDialogEnds", story::Tuple{values[0], values[1], int32_t(1)});
	}
	bool query(const std::string&, std::span<story::Value> parameters) override
	{
		for (story::Value& parameter : parameters)
		{
			if (parameter.index() == 0) parameter = int32_t(1);
		}
		return true;
	}
};

std::size_t verify_story(const formats::GameFiles& files)
{
	std::size_t failure_count = 0;
	for (const world::Episode episode : {world::Episode::EgoDraconis, world::Episode::FlamesOfVengeance})
	{
		const std::string name = world::get_episode_directory(episode) + "/story/story.div.osi";
		const formats::GameFiles::Entry* const entry = files.find(name);
		if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", name));
		const formats::OsirisStory source = formats::read_osiris(files.read(*entry));
		const std::string dialog_directory = formats::normalize_path(world::get_episode_directory(episode) + "/Dialogs/");
		std::size_t dialog_count = 0;
		std::size_t line_count = 0;
		for (const formats::GameFiles::Entry& candidate : files.get_entries())
		{
			const std::string file = formats::normalize_path(candidate.name);
			if (!file.starts_with(dialog_directory)) continue;
			try
			{
				line_count += world::load_dialog(files, episode, file.substr(dialog_directory.size(), file.rfind('.') - dialog_directory.size()))->lines.size();
				dialog_count++;
			}
			catch (const std::exception& e)
			{
				std::println("  {}: {}", file, e.what());
				failure_count++;
			}
		}
		const world::Triggers triggers = world::load_triggers(files, episode);
		std::println("{}: {} dialogs with {} lines, {} quests, {} points, {} areas", world::get_episode_directory(episode), dialog_count, line_count, world::load_quests(files, episode).size(), triggers.points.size(), triggers.areas.size());
		EmptyGame game;
		story::StoryMachine machine(source, game);
		machine.start();
		const auto count_goals = [&](story::StoryMachine::GoalState wanted) { return std::ranges::count(machine.get_state().goals, wanted); };
		std::println("{}: {} goals, {} active at the beginning", name, source.goals.size() - 1, count_goals(story::StoryMachine::GoalState::Active));
		// timers can start each other without an end
		constexpr std::size_t max_events = 20000;
		// everything that a rule waits for, several times, as one thing leads to another
		constexpr int round_count = 3;
		std::size_t event_count = 0;
		for (int round = 0; round < round_count; round++)
		{
			for (const auto& [event, parameters] : story::find_expected_events(source))
			{
				machine.raise_event(event, parameters);
				event_count++;
				for (std::size_t i = 0; i < 100 && !game.events.empty() && event_count < max_events; i++)
				{
					const auto [next, next_parameters] = game.events.front();
					game.events.erase(game.events.begin());
					machine.raise_event(next, next_parameters);
					event_count++;
				}
				game.events.clear();
			}
		}
		std::size_t fact_count = 0;
		for (const auto& [database, facts] : machine.get_state().facts) fact_count += facts.size();
		std::size_t call_count = 0;
		for (const auto& [call, count] : game.call_counts) call_count += count;
		std::println("  after {} events: {} goals active, {} completed, {} facts, {} calls of {} functions", event_count, count_goals(story::StoryMachine::GoalState::Active), count_goals(story::StoryMachine::GoalState::Completed), fact_count, call_count, game.call_counts.size());
		const std::vector<std::string> problems = machine.take_problems();
		for (const std::string& problem : problems) std::println("  {}", problem);
		failure_count += problems.size();
	}
	std::println("{} failures", failure_count);
	return failure_count;
}

// what happens to a player who is put there; empty if it stays there
std::string try_place(sim::Collision& collision, glm::vec3 position)
{
	constexpr float height_above_ground = 0.1f;
	constexpr float max_change = 1.5f;
	sim::Simulation simulation(collision);
	const std::size_t player = simulation.add_player(position + glm::vec3(0.0f, 0.0f, height_above_ground), 0.0f);
	for (int i = 0; i < 2 * sim::ticks_per_second; i++) simulation.tick();
	const sim::PlayerState& state = simulation.get_player(player);
	const glm::vec3 change = state.position - position;
	if (state.is_on_ground && glm::length(change) < max_change) return {};
	return std::format("{} after moving by {:.1f}, {:.1f}, {:.1f} m", state.is_on_ground ? "stands" : "falls", change.x, change.y, change.z);
}

std::optional<std::string> read_script(const formats::GameFiles& files, const std::string& name)
{
	const formats::GameFiles::Entry* const entry = files.find("Scripts/" + name);
	if (!entry) return std::nullopt;
	const std::vector<std::byte> data = files.read(*entry);
	return std::string(reinterpret_cast<const char*>(data.data()), data.size());
}

// the program of the game has the tables for its sounds
audio::Codebooks load_codebooks(const std::filesystem::path& game_directory)
{
	const std::filesystem::path path = game_directory / "bin" / "Divinity2.exe";
	std::ifstream file(path, std::ios::binary);
	const std::vector<char> data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
	if (!file) throw std::runtime_error(path.string() + " can't be read");
	return audio::Codebooks(std::as_bytes(std::span(data)));
}

void write_wav(const std::filesystem::path& path, std::span<const float> samples, uint32_t channel_count, uint32_t sample_rate)
{
	std::ofstream file(path, std::ios::binary);
	const auto write = [&](uint32_t value, int size) { file.write(reinterpret_cast<const char*>(&value), size); };
	const uint32_t frame_size = channel_count * uint32_t(sizeof(int16_t));
	const uint32_t byte_size = uint32_t(samples.size() * sizeof(int16_t));
	file << "RIFF";
	write(36 + byte_size, 4);
	file << "WAVEfmt ";
	write(16, 4);
	write(1, 2);
	write(channel_count, 2);
	write(sample_rate, 4);
	write(sample_rate * frame_size, 4);
	write(frame_size, 2);
	write(16, 2);
	file << "data";
	write(byte_size, 4);
	for (const float sample : samples) write(uint32_t(uint16_t(int16_t(std::clamp(sample, -1.0f, 1.0f) * 32767.0f))), 2);
	if (!file) throw std::runtime_error(path.string() + " can't be written");
}

// plays an event of a bank into a WAV file
void render_event(const formats::GameFiles& files, const audio::Codebooks& codebooks, std::string_view bank, std::string_view event, double seconds, const std::filesystem::path& path)
{
	audio::Mixer mixer(codebooks);
	for (const std::string_view name : {std::string_view("Sound/Soundbanks/Win32/2009_1/Init.bnk"), bank})
	{
		const formats::GameFiles::Entry* const entry = files.find(name);
		if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", name));
		mixer.add_bank(files.read(*entry));
	}
	if (!mixer.post(formats::get_sound_id(event))) throw std::runtime_error(std::format("The bank has no event \"{}\"", event));
	std::vector<float> samples(std::size_t(seconds * audio::Mixer::sample_rate) * 2);
	constexpr std::size_t block_size = 1024;
	for (std::size_t i = 0; i < samples.size(); i += block_size) mixer.mix(std::span(samples).subspan(i, std::min(block_size, samples.size() - i)));
	write_wav(path, samples, 2, audio::Mixer::sample_rate);
}

// writes the sounds of a bank as WAV files
void extract_sounds(const formats::GameFiles& files, const audio::Codebooks& codebooks, std::string_view name, const std::filesystem::path& directory)
{
	const formats::GameFiles::Entry* const entry = files.find(name);
	if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", name));
	const std::vector<std::byte> data = files.read(*entry);
	const formats::SoundBank bank = formats::read_sound_bank(data);
	std::filesystem::create_directories(directory);
	for (const formats::SoundBank::Sound& sound : bank.sounds)
	{
		audio::SoundDecoder decoder(sound.data, codebooks);
		std::vector<float> samples;
		for (std::vector<float> part = decoder.read(); !part.empty(); part = decoder.read()) samples.insert(samples.end(), part.begin(), part.end());
		write_wav(directory / std::format("{}.wav", sound.id), samples, decoder.get_channel_count(), decoder.get_sample_rate());
		std::println("{}: {:.2f} s, {} channels, {} Hz", sound.id, decoder.get_seconds(), decoder.get_channel_count(), decoder.get_sample_rate());
	}
}

// unpacks every sound
std::size_t verify_sounds(const formats::GameFiles& files, const audio::Codebooks& codebooks)
{
	std::vector<const formats::GameFiles::Entry*> banks;
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		if (formats::to_lower(entry.name).ends_with(".bnk")) banks.push_back(&entry);
	}
	std::atomic<std::size_t> next = 0;
	std::atomic<std::size_t> sound_count = 0;
	std::atomic<std::size_t> object_count = 0;
	std::atomic<std::size_t> failure_count = 0;
	std::atomic<uint64_t> second_count = 0;
	std::mutex output;
	const auto fail = [&](const std::string& name, const std::string& what)
	{
		failure_count++;
		const std::scoped_lock lock(output);
		std::println("{}: {}", name, what);
	};
	const auto work = [&]
	{
		for (std::size_t i = next++; i < banks.size(); i = next++)
		{
			try
			{
				const std::vector<std::byte> data = files.read(*banks[i]);
				const formats::SoundBank bank = formats::read_sound_bank(data);
				object_count += bank.objects.size();
				formats::SoundObjects objects;
				for (const std::string& problem : formats::add_sound_objects(bank, objects)) fail(banks[i]->name, problem);
				for (const formats::SoundBank::Sound& sound : bank.sounds)
				{
					// a few are empty
					if (sound.data.empty()) continue;
					try
					{
						audio::SoundDecoder decoder(sound.data, codebooks);
						std::size_t count = 0;
						float loudest = 0.0f;
						for (std::vector<float> part = decoder.read(); !part.empty(); part = decoder.read())
						{
							count += part.size() / decoder.get_channel_count();
							for (const float sample : part) loudest = std::max(loudest, std::abs(sample));
						}
						sound_count++;
						second_count += uint64_t(decoder.get_seconds());
						const double seconds = double(count) / double(decoder.get_sample_rate());
						if (std::abs(seconds - decoder.get_seconds()) > 0.05) fail(banks[i]->name, std::format("{} has {:.2f} of {:.2f} s", sound.id, seconds, decoder.get_seconds()));
						// what isn't unpacked correctly is noise that is far too loud
						if (loudest > 3.0f) fail(banks[i]->name, std::format("{} is too loud ({:.1f})", sound.id, loudest));
					}
					catch (const std::exception& e)
					{
						fail(banks[i]->name, std::format("{} ({} bytes): {}", sound.id, sound.data.size(), e.what()));
					}
				}
			}
			catch (const std::exception& e)
			{
				fail(banks[i]->name, e.what());
			}
		}
	};
	std::vector<std::jthread> threads;
	for (unsigned i = 0; i < std::max(std::thread::hardware_concurrency() / 2, 1u); i++) threads.emplace_back(work);
	threads.clear();
	std::println("{} banks, {} sounds of {:.1f} hours, {} objects, {} failures", banks.size(), sound_count.load(), double(second_count.load()) / 3600.0, object_count.load(), failure_count.load());
	return failure_count;
}

// what the animations of a KFM file or a character are called, how long they take and what happens in them
void print_animations(const formats::GameFiles& files, std::string_view name)
{
	const bool is_character = formats::to_lower(name).ends_with(".cat");
	model::TextureCache textures(files);
	const formats::CharacterCatalog catalog = is_character ? model::load_character_catalog(files) : formats::CharacterCatalog();
	model::CharacterLibrary library(files, catalog, textures);
	const std::shared_ptr<const model::AnimationSet> set = is_character ? library.load(std::string(name))->animations : library.load_set({std::string(name)});
	for (const model::Animation& animation : set->get_animations())
	{
		std::print("{} {:.2f} s", animation.get_name(), animation.get_duration());
		for (const model::Animation::Event& event : animation.get_events()) std::print(", {:.2f} {}", event.time, event.text);
		std::println("");
	}
}

std::size_t verify_scripts(const formats::GameFiles& files)
{
	constexpr std::string_view directory = "scripts/";
	sim::ScriptHost scripts([&](const std::string& name) { return read_script(files, name); });
	// a few have lines outside of all functions that ask for this
	scripts.set_function("GetVarHandle", [](std::span<const sim::ScriptValue>) { return sim::ScriptHost::Result{.values = {-1.0}}; });
	std::size_t count = 0;
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		const std::string name = formats::normalize_path(entry.name);
		if (!name.starts_with(directory) || !name.ends_with(".lua") || name.ends_with("/corelibrary.lua")) continue;
		count++;
		if (!scripts.has_function(name.substr(directory.size()), "BehaveNormal")) std::println("{} has no normal behavior", name);
	}
	const std::vector<std::string> problems = scripts.take_problems();
	for (const std::string& problem : problems) std::println("{}", problem);
	std::println("{} scripts, {} failures", count, problems.size());
	return problems.size();
}

// lets the characters live for a while, as if players were everywhere
void try_characters(const sim::Collision& collision, sim::Navigation& navigation, sim::Characters::Setup setup)
{
	constexpr int seconds = 60;
	for (world::Character& character : setup.characters) character.max_distance = 1.0e6f;
	const std::vector<world::Character> sources = setup.characters;
	sim::Characters characters(collision, navigation, std::move(setup));
	const std::array<sim::PlayerBody, 1> players{};
	std::vector<bool> has_moved(sources.size());
	for (uint64_t tick = 1; tick <= uint64_t(seconds * sim::ticks_per_second); tick++)
	{
		characters.tick(tick, players);
		for (std::size_t i = 0; i < sources.size(); i++) has_moved[i] = has_moved[i] || characters.get_state(i).speed > 0.0f;
	}
	for (const std::string& problem : characters.take_problems()) std::println("  {}", problem);
	std::size_t lost_count = 0;
	for (std::size_t i = 0; i < sources.size(); i++)
	{
		const bool is_lost = has_moved[i] && !sources[i].flies && !navigation.find_ground(characters.get_state(i).position, 1.0f);
		if (is_lost && navigation.find_ground(sources[i].position, 1.0f)) lost_count++;
	}
	std::println("  {} of {} characters walked in a minute, {} got lost", std::ranges::count(has_moved, true), sources.size(), lost_count);
}

std::size_t verify_levels(const formats::GameFiles& files, std::string_view text)
{
	const formats::CharacterCatalog catalog = model::load_character_catalog(files);
	const std::array points{world::load_triggers(files, world::Episode::EgoDraconis).points, world::load_triggers(files, world::Episode::FlamesOfVengeance).points};
	const std::array paths{world::load_paths(files, world::Episode::EgoDraconis), world::load_paths(files, world::Episode::FlamesOfVengeance)};
	// where the doors of all levels lead to
	std::unordered_set<std::string> destinations;
	std::vector<std::pair<world::Episode, std::string>> levels;
	for (const std::string& name : world::find_levels(files))
	{
		for (const world::Episode episode : {world::Episode::EgoDraconis, world::Episode::FlamesOfVengeance})
		{
			std::vector<std::string> problems;
			const std::vector<world::Item> items = world::load_items(files, episode, name, problems);
			// some levels are in both of them
			if (episode == world::get_episode(name) || !items.empty()) levels.emplace_back(episode, name);
			for (const world::Item& item : items)
			{
				if (item.destination.empty()) continue;
				const std::string destination = formats::to_lower(item.destination);
				destinations.insert(destination);
				if (!points[std::size_t(episode)].contains(destination)) std::println("{}: the door {} leads to {}, which doesn't exist", name, item.name, item.destination);
			}
		}
	}
	std::size_t failure_count = 0;
	std::size_t arrival_count = 0;
	std::size_t bad_arrival_count = 0;
	for (const auto& [episode, name] : levels)
	{
		if (!formats::to_lower(name).contains(formats::to_lower(text))) continue;
		try
		{
			model::TextureCache textures(files);
			const world::Level level = world::load_level(files, catalog, episode, name, textures);
			std::size_t grass_count = 0;
			for (const world::GrassCell& cell : level.grass) grass_count += cell.placements.size();
			std::println("{}: {} models, {} placements, {} plants, {} items, {} characters, {} problems", name, level.models.size(), level.placements.size(), grass_count, level.items.size(), level.characters.size(), level.problems.size());
			for (const std::string& problem : level.problems) std::println("  {}", problem);
			const sim::Geometry geometry = sim::build_geometry(level);
			sim::Collision collision(geometry);
			const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
			sim::Navigation navigation(geometry);
			std::println("  {} polygons to walk on, {:.2f} s", navigation.get_polygon_count(), std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count());
			for (const world::Character& character : level.characters)
			{
				if (!character.flies && !navigation.find_ground(character.position, 1.0f)) std::println("  {} doesn't stand on the ground", character.name);
			}
			try_characters(collision, navigation, {.level_directory = name, .characters = level.characters, .points = points[std::size_t(episode)], .paths = paths[std::size_t(episode)], .read_script = [&](const std::string& script) { return read_script(files, script); }});
			for (const auto& [point_name, point] : points[std::size_t(episode)])
			{
				if (formats::to_lower(point.level_directory) != formats::to_lower(name) || !destinations.contains(point_name)) continue;
				arrival_count++;
				const std::string result = try_place(collision, point.position);
				if (result.empty()) continue;
				bad_arrival_count++;
				std::println("  Whoever arrives at {} ({:.1f}, {:.1f}, {:.1f}) {}", point_name, point.position.x, point.position.y, point.position.z, result);
			}
		}
		catch (const std::exception& e)
		{
			std::println(stderr, "{}: {}", name, e.what());
			failure_count++;
		}
	}
	std::println("{} places that doors lead to, {} without firm ground", arrival_count, bad_arrival_count);
	std::println("{} failures", failure_count);
	return failure_count;
}

// Plays without a picture: enters every area of a level, talks to everybody and chooses anything.
class Visitor
{
public:
	// a second player goes along, if wanted, and does anything at all
	Visitor(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, world::Episode episode, bool has_partner) : files(files), catalog(catalog), episode(episode), has_partner(has_partner), triggers(world::load_triggers(files, episode)), model_textures(files), library(files, catalog, model_textures), game(files, {.episode = episode, .seed = 1, .get_animation_times = [this](const std::string& file) { return get_animation_times(file); }})
	{
		// the same game on another machine
		if (has_partner) mirror = std::make_unique<game::Game>(files, game::Game::Setup{.episode = episode, .seed = 1, .get_animation_times = [this](const std::string& file) { return get_animation_times(file); }});
	}

	std::size_t visit(const std::vector<std::string>& levels)
	{
		for (const std::string& name : levels)
		{
			const game::LevelRequest place = find_beginning(name);
			if (!has_started) do_both([&](game::Game& one) { one.start(place); });
			has_started = true;
			// it also goes through fire
			do_both([](game::Game& one) { one.get_cheats().is_invulnerable = true; });
			follow(place);
			if (formats::to_lower(level.name) == formats::to_lower(name)) 
			{
				enemy_count += game.begin_all_encounters();
				if (mirror) mirror->begin_all_encounters();
			}
			std::size_t area_count = 0;
			for (const auto& [area_name, area] : triggers.areas)
			{
				if (area.kind != world::Area::Kind::Story || area.corners.empty() || formats::to_lower(area.level_directory) != formats::to_lower(name)) continue;
				glm::vec2 middle(0.0f);
				for (const glm::vec2 corner : area.corners) middle += corner / float(area.corners.size());
				go(name, glm::vec3(middle, area.bottom + 0.1f));
				area_count++;
			}
			std::size_t talk_count = 0;
			const std::size_t character_count = game.get_simulation()->get_characters()->get_count();
			for (std::size_t i = 0; i < character_count; i++)
			{
				// it may have been sent away in between
				if (formats::to_lower(level.name) != formats::to_lower(name)) follow(place);
				// those who came later aren't there anymore after a new beginning
				if (i >= game.get_simulation()->get_characters()->get_count()) break;
				const sim::CharacterState& state = game.get_simulation()->get_characters()->get_state(i);
				if (!state.is_on_stage) continue;
				go(name, state.position + glm::vec3(0.0f, -1.2f, 0.2f));
				const std::optional<game::Target> target = game.find_target(0);
				if (!target || target->kind != game::Target::Kind::Character) continue;
				tick({.interacts = true});
				talk_count++;
				finish_talk();
			}
			std::size_t use_count = 0;
			const std::vector<world::Item> items = formats::to_lower(level.name) == formats::to_lower(name) ? level.items : std::vector<world::Item>();
			for (const world::Item& item : items)
			{
				// doors lead away
				if (item.type == "Door" || !game.is_item_visible(item) || !(item.can_pick_up || item.can_be_used)) continue;
				go(name, glm::vec3(item.transform[3]) + glm::vec3(0.0f, -0.5f, 0.2f));
				if (!game.find_target(0)) continue;
				tick({.interacts = true});
				if (game.get_open_container(0)) tick({.command = game::PlayerInput::Command{.kind = game::PlayerInput::Command::Kind::TakeAll}});
				use_count++;
				finish_talk();
			}
			do_both([](game::Game& one) { one.get_cheats().is_invulnerable = false; });
			fight(place);
			dead_end_count += game.is_dead(0);
			const rpg::Hero& hero = game.get_hero(0);
			std::println("{}: {} areas, {} talks, {} uses, {} quests, {} lines, level {}, {} gold, {} kinds of things", name, area_count, talk_count, use_count, game.get_quests().size(), line_count, hero.level, hero.gold, hero.inventory.get_bag().size());
		}
		std::println("  {} trades, {} things bought, {} workshops", trade_count, bought_count, workshop_count);
		if (has_partner) std::println("  the same game twice: {} ticks compared, shared {} times", compared_count, share_count);
		if (has_partner) std::println("  the second player: level {}, {} gold, {} kinds of things, {} times loot, {} times helped", game.get_hero(1).level, game.get_hero(1).gold, game.get_hero(1).inventory.get_bag().size(), partner_loot_count, partner_help_count);
		std::println("  {} fights, {} enemies who fought back, {} who hit, {} who died, {} games loaded, {} enemies who weren't there at the beginning, {} levels left dead", fight_count, answer_count, hit_count, death_count, load_count, enemy_count, dead_end_count);
		for (const std::string& problem : problems) std::println("  {}", problem);
		for (const game::Game::QuestEntry& entry : game.get_quests()) std::println("  {}: {}", entry.quest->name, entry.status ? entry.status->name : "unknown status");
		return endless_count;
	}

private:
	const formats::GameFiles& files;
	const formats::CharacterCatalog& catalog;
	world::Episode episode;
	bool has_partner = false;
	world::Triggers triggers;
	world::Level level;
	model::TextureCache model_textures;
	model::CharacterLibrary library;
	std::unordered_map<std::string, std::shared_ptr<const sim::AnimationTimes>> animation_times;
	game::Game game;
	std::unique_ptr<game::Game> mirror;
	uint64_t compared_count = 0;
	bool has_differed = false;
	rpg::Random random{1};
	bool has_started = false;
	std::size_t line_count = 0;
	std::size_t trade_count = 0;
	std::size_t workshop_count = 0;
	std::size_t bought_count = 0;
	std::size_t endless_count = 0;
	std::size_t fight_count = 0;
	std::size_t answer_count = 0;
	std::size_t hit_count = 0;
	std::size_t death_count = 0;
	std::size_t load_count = 0;
	std::size_t enemy_count = 0;
	std::size_t dead_end_count = 0;
	std::size_t partner_loot_count = 0;
	std::size_t partner_help_count = 0;
	std::size_t share_count = 0;
	rpg::Random partner_random{2};
	game::PlayerInput partner_input;
	std::optional<std::vector<std::byte>> last_save;
	std::set<std::string> problems;

	std::shared_ptr<const sim::AnimationTimes> get_animation_times(const std::string& file)
	{
		const auto [times, is_new] = animation_times.try_emplace(file);
		if (is_new && !file.empty())
		{
			times->second = std::make_shared<const sim::AnimationTimes>(sim::read_animation_times(library.load(file)->animations->get_animations()));
			library.clean_up();
		}
		return times->second;
	}

	template<class Function>
	void do_both(const Function& function)
	{
		function(game);
		if (mirror) function(*mirror);
	}

	void compare()
	{
		if (!mirror || has_differed) return;
		compared_count++;
		if (game.get_checksum() == mirror->get_checksum()) return;
		has_differed = true;
		endless_count++;
		problems.insert(std::format("Two games with the same inputs aren't the same after {} ticks, in {}", compared_count, level.name));
	}

	game::LevelRequest find_beginning(const std::string& name) const
	{
		game::LevelRequest place{.level_directory = name};
		for (const auto& [point_name, point] : triggers.points)
		{
			if (point.is_beginning && formats::to_lower(point.level_directory) == formats::to_lower(name)) place.position = point.position;
		}
		return place;
	}

	// loads the level that the game wants, or else the given one
	void follow(const game::LevelRequest& place)
	{
		if (!game.get_level_request()) do_both([&](game::Game& one) { one.request_level(place); });
		const std::string directory = game.get_level_request()->level_directory;
		if (formats::to_lower(directory) != formats::to_lower(level.name))
		{
			model::TextureCache textures(files);
			level = world::load_level(files, catalog, episode, directory, textures);
		}
		do_both([&](game::Game& one)
		{
			one.enter(level);
			// or some lines would never be heard
			rpg::Hero hero = one.get_hero(0);
			hero.skills["mindread"] = std::max(rpg::get_learned_level(hero, "mindread"), 1);
			one.set_hero(std::move(hero));
			if (has_partner && one.get_player_count() == 1) one.add_player(game::prepare_visit(one.get_hero(0), one.get_item_data()));
		});
		finish_talk();
	}

	// Changes its mind now and then. Whatever it presses must not disturb what the first one does.
	game::PlayerInput find_partner_input()
	{
		using Kind = game::PlayerInput::Command::Kind;
		constexpr int patience = 40;
		partner_input.interacts = partner_input.skips = partner_input.movement.jumps = false;
		partner_input.command.reset();
		partner_input.choice.reset();
		partner_input.skill.reset();
		if (partner_random.next_int(0, patience) == 0)
		{
			const float angle = partner_random.next_float() * 6.28f;
			partner_input.movement.direction = glm::vec2(std::sin(angle), std::cos(angle)) * float(partner_random.next_int(0, 1));
			partner_input.movement.aim = glm::vec3(std::sin(angle), std::cos(angle), 0.0f);
			partner_input.movement.attacks = partner_random.next_int(0, 1) == 1;
			partner_input.movement.jumps = partner_random.next_int(0, 3) == 0;
			partner_input.skill = uint32_t(partner_random.next_int(0, 7));
			partner_input.choice = uint32_t(partner_random.next_int(0, 3));
			partner_input.skips = true;
		}
		partner_input.interacts = partner_random.next_int(0, patience / 4) == 0;
		// the first one can only watch then
		if ((game.get_dialog() && game.get_talker() == 1) || (game.get_message(1) && game.get_message(1)->player == 1))
		{
			partner_input.skips = true;
			partner_input.choice.reset();
			const std::size_t count = game.get_message(1) ? game.get_message(1)->buttons.size() : game.get_dialog()->get_choices().size();
			if (count > 0) partner_input.choice = uint32_t(partner_random.next_int(0, int(count) - 1));
		}
		if (const std::vector<rpg::ItemStack>* const contents = game.get_open_container(1); contents && !contents->empty())
		{
			partner_input.command = game::PlayerInput::Command{.kind = Kind::TakeAll};
			partner_loot_count++;
		}
		else if (game.get_trade(1)) partner_input.command = game::PlayerInput::Command{.kind = Kind::CloseTrade};
		else if (game.get_workshop(1)) partner_input.command = game::PlayerInput::Command{.kind = Kind::CloseWorkshop};
		else if (game.get_open_shrine(1)) partner_input.command = game::PlayerInput::Command{.kind = Kind::CloseShrine};
		// now and then, it leaves something behind for the first one
		else if (partner_random.next_int(0, 200) == 0 && !game.get_hero(1).inventory.get_bag().empty()) partner_input.command = game::PlayerInput::Command{.kind = Kind::Drop, .number = uint32_t(partner_random.next_int(0, int(game.get_hero(1).inventory.get_bag().size()) - 1))};
		partner_help_count += game.get_help_progress(1).value_or(0.0f) >= 0.99f ? 1 : 0;
		return partner_input;
	}

	void tick(const game::PlayerInput& input)
	{
		if (game.get_player_count() > 1)
		{
			// the way they come from other machines
			const game::Tick sent{.seats = {{.input = input}, {.input = find_partner_input()}}};
			std::vector<game::PlayerInput> inputs;
			for (game::Tick::Seat& seat : game::read_tick(game::write_tick(sent)).seats) inputs.push_back(std::move(seat.input));
			do_both([&](game::Game& one) { one.tick(inputs); });
			compare();
		}
		else game.tick(std::span(&input, 1));
		for (std::string& problem : game.take_problems()) problems.insert(std::move(problem));
	}

	void go(const std::string& name, glm::vec3 position)
	{
		if (formats::to_lower(level.name) != formats::to_lower(name) || game.get_level_request()) follow(find_beginning(name));
		if (game.get_level_request()) return;
		do_both([&](game::Game& one)
		{
			one.get_simulation()->move_player(0, position, 0.0f);
			if (has_partner) one.get_simulation()->move_player(1, position + glm::vec3(0.7f, 0.0f, 0.2f), 0.0f);
		});
		for (int i = 0; i < 5; i++) tick({});
		finish_talk();
	}

	// all go on from the state of one of them, as when somebody joins
	void share()
	{
		constexpr int max_ticks = 20 * sim::ticks_per_second;
		do_both([](game::Game& one) { one.get_cheats().is_invulnerable = true; });
		for (int i = 0; i < max_ticks && !game.can_share(0) && !game.get_level_request(); i++) tick({});
		do_both([](game::Game& one) { one.get_cheats().is_invulnerable = false; });
		if (!mirror || !game.can_share(0)) return;
		const std::vector<glm::vec3> places{game.get_simulation()->get_player(0).position, game.get_simulation()->get_player(1).position};
		constexpr std::array<uint32_t, 2> players{0, 3};
		const std::vector<std::byte> data = game::write_snapshot(game.take_snapshot(players));
		do_both([&](game::Game& one)
		{
			one.load(game::read_snapshot(data));
			one.enter(level);
		});
		share_count++;
		const bool are_there = game.get_player_count() == 2 && glm::distance(game.get_simulation()->get_player(0).position, places[0]) < 0.01f && glm::distance(game.get_simulation()->get_player(1).position, places[1]) < 0.01f;
		if (!are_there) problems.insert(std::format("The players aren't where they were after sharing {}", level.name));
		compare();
	}

	// walks up to some of the enemies in the level and strikes
	void fight(const game::LevelRequest& place)
	{
		if (has_partner) share();
		constexpr std::size_t max_fights = 8;
		constexpr int max_ticks = 10 * sim::ticks_per_second;
		std::size_t count = 0;
		for (std::size_t i = 0; count < max_fights; i++)
		{
			if (formats::to_lower(level.name) != formats::to_lower(place.level_directory)) follow(place);
			const sim::Characters& characters = *game.get_simulation()->get_characters();
			if (i >= characters.get_count()) return;
			const sim::CharacterState& state = characters.get_state(i);
			if (!state.is_on_stage || state.is_dead || !characters.are_enemies(0, sim::Characters::to_id(i))) continue;
			go(place.level_directory, state.position + glm::vec3(0.0f, -1.5f, 0.2f));
			if (formats::to_lower(level.name) != formats::to_lower(place.level_directory) || game.get_level_request()) continue;
			count++;
			fight_count++;
			// until the last fight is forgotten
			for (int tick_count = 0; tick_count < max_ticks && !game.can_save() && !game.is_dead(0) && !game.get_level_request(); tick_count++) tick({});
			if (game.can_save()) last_save = game::write_save(game.save());
			bool has_answered = false;
			const uint64_t last_hit_tick = game.get_last_hit_tick(0);
			for (int tick_count = 0; tick_count < max_ticks && !game.get_level_request(); tick_count++)
			{
				// the simulation may be a new one
				const sim::Characters& all = *game.get_simulation()->get_characters();
				if (i >= all.get_count() || all.get_state(i).is_dead || game.is_dead(0)) break;
				has_answered = has_answered || all.get_state(i).is_fighting;
				tick({.movement = {.attacks = true}});
				finish_talk();
			}
			if (game.get_level_request()) continue;
			answer_count += has_answered ? 1 : 0;
			hit_count += game.get_last_hit_tick(0) != last_hit_tick ? 1 : 0;
			const sim::Characters& all = *game.get_simulation()->get_characters();
			death_count += i < all.get_count() && all.get_state(i).is_dead ? 1 : 0;
			if (!last_save || !game.is_dead(0)) continue;
			do_both([&](game::Game& one) { one.load(game::read_save(*last_save)); });
			follow(place);
			load_count++;
			// everything has to be as it was
			// except for the copies of enemies, which are only there for several players, and the order of the items
			const auto simplify = [](game::SaveData data)
			{
				std::erase_if(data.characters, [](const game::SaveData::Present& present) { return present.name.contains("/copy/"); });
				// what somebody else carries of the story comes last, in the order of that one's bag
				rpg::Inventory& inventory = data.heroes.at(0).inventory;
				std::vector<rpg::ItemStack> bag = inventory.get_bag();
				std::ranges::sort(bag, {}, [](const rpg::ItemStack& stack) { return std::tie(stack.name, stack.prototype, stack.amount); });
				inventory = rpg::Inventory(std::move(bag), inventory.get_worn());
				return game::write_save(data);
			};
			if (!game.is_dead(0) && simplify(game.save()) == simplify(game::read_save(*last_save))) continue;
			problems.insert(std::format("A game that was saved in {} isn't the same after loading", level.name));
			endless_count++;
		}
	}

	// buys something and sells it again
	void check_trade()
	{
		using Kind = game::PlayerInput::Command::Kind;
		const auto act = [&](Kind kind, std::size_t number) { tick({.command = game::PlayerInput::Command{.kind = kind, .number = uint32_t(number)}}); };
		const auto expect = [&](bool is_right, std::string_view what)
		{
			if (is_right) return;
			problems.insert(std::format("The trade with {} goes wrong: {}", game.get_trade(0)->title, what));
			endless_count++;
		};
		const rpg::Hero& hero = game.get_hero(0);
		trade_count++;
		const std::vector<rpg::ItemStack>& goods = *game.get_trade(0)->goods;
		const auto wanted = std::ranges::find_if(goods, [&](const rpg::ItemStack& stack) { return stack.name.empty() && game.get_buying_price(0, stack) > 0 && game.get_buying_price(0, stack) <= hero.gold && game.get_selling_price(stack) > 0; });
		if (wanted != goods.end())
		{
			const std::string prototype = wanted->prototype;
			const int buying_price = game.get_buying_price(0, *wanted);
			const int selling_price = game.get_selling_price(*wanted);
			const int gold = hero.gold;
			const int count = hero.inventory.count(prototype);
			act(Kind::Buy, std::size_t(wanted - goods.begin()));
			expect(hero.gold == gold - buying_price && hero.inventory.count(prototype) == count + 1, "buying " + prototype);
			const std::vector<rpg::ItemStack>& bag = hero.inventory.get_bag();
			act(Kind::Sell, std::size_t(std::ranges::find(bag, prototype, &rpg::ItemStack::prototype) - bag.begin()));
			// the second player may have begun a dialog, which everybody watches
			if (game.get_trade(0)) expect(hero.gold == gold - buying_price + selling_price && hero.inventory.count(prototype) == count, "selling " + prototype);
			bought_count++;
		}
		act(Kind::CloseTrade, 0);
	}

	// takes whatever is possible
	void check_workshop()
	{
		using Kind = game::PlayerInput::Command::Kind;
		const auto act = [&](Kind kind, std::size_t number, std::string slot) { tick({.command = game::PlayerInput::Command{.kind = kind, .number = uint32_t(number), .slot = std::move(slot)}}); };
		workshop_count++;
		if (game.get_workshop(0)->kind == game::Game::Workshop::Kind::Training && game.get_lessons(0).empty()) problems.insert(std::format("{} teaches nothing", game.get_workshop(0)->trainer));
		for (std::size_t i = 0; i < game.get_lessons(0).size(); i++) act(Kind::TakeLesson, i, {});
		for (const std::string& formula : game.get_formulas(0, true)) act(Kind::Brew, 0, formula);
		for (const std::string& formula : game.get_formulas(0, false)) act(Kind::Enchant, 0, formula);
		act(Kind::CloseWorkshop, 0, {});
	}

	void finish_talk()
	{
		constexpr int max_steps = 10000;
		for (int i = 0; i < max_steps; i++)
		{
			if (game.get_level_request() || (!game.get_dialog() && !game.get_message(0) && !game.get_trade(0) && !game.get_workshop(0) && !game.is_cutscene())) return;
			if (game.get_workshop(0))
			{
				check_workshop();
				continue;
			}
			if (game.get_trade(0))
			{
				check_trade();
				continue;
			}
			game::PlayerInput input{.skips = true};
			if (!game.get_dialog() && !game.get_message(0))
			{
				tick(input);
				continue;
			}
			if (game.get_message(0)) input.choice = uint32_t(random.next_int(0, int(game.get_message(0)->buttons.size()) - 1));
			else if (const std::size_t count = game.get_dialog()->get_choices().size(); count > 0) input.choice = uint32_t(random.next_int(0, int(count) - 1));
			else line_count++;
			tick(input);
		}
		problems.insert(game.get_dialog() ? "The dialog " + game.get_dialog()->get_dialog().name + " doesn't end" : "A cutscene doesn't end while somebody says " + (game.get_remarks().empty() ? std::string("nothing") : game.get_remarks().front()->get_dialog().name));
		endless_count++;
	}
};

std::size_t verify_game(const formats::GameFiles& files, std::string_view text, bool has_partner)
{
	const formats::CharacterCatalog catalog = model::load_character_catalog(files);
	std::size_t failure_count = 0;
	for (const world::Episode episode : {world::Episode::EgoDraconis, world::Episode::FlamesOfVengeance})
	{
		std::vector<std::string> levels;
		for (const std::string& name : world::find_levels(files))
		{
			if (world::get_episode(name) == episode && formats::to_lower(name).contains(formats::to_lower(text))) levels.push_back(name);
		}
		if (!levels.empty()) failure_count += Visitor(files, catalog, episode, has_partner).visit(levels);
	}
	std::println("{} failures", failure_count);
	return failure_count;
}

int run(std::span<const char* const> arguments)
{
	const std::string_view command = arguments.empty() ? "" : arguments[0];
	const std::size_t count = arguments.size();
	const bool is_valid = (command == "list" && (count == 2 || count == 3)) || (command == "extract" && (count == 3 || count == 4)) || ((command == "xml" || command == "animations") && count == 3) || ((command == "verify" || command == "verify-models" || command == "verify-scripts" || command == "verify-story" || command == "verify-sounds") && count == 2) || (command == "sounds" && count == 4) || (command == "play" && count == 6) || ((command == "verify-levels" || command == "verify-game" || command == "verify-coop" || command == "review" || command == "ways") && (count == 2 || count == 3)) || (command == "scene" && count == 5);
	if (!is_valid)
	{
		std::print(stderr, "{}", usage);
		return EXIT_FAILURE;
	}
	const std::filesystem::path game_directory = arguments[1];
	const formats::GameFiles files(formats::find_archives(game_directory));
	if (command == "list") list(files, count == 3 ? arguments[2] : "");
	else if (command == "extract") extract(files, arguments[2], count == 4 ? arguments[3] : "");
	else if (command == "animations") print_animations(files, arguments[2]);
	else if (command == "play") render_event(files, load_codebooks(game_directory), arguments[2], arguments[3], std::stod(arguments[4]), arguments[5]);
	else if (command == "sounds") extract_sounds(files, load_codebooks(game_directory), arguments[2], arguments[3]);
	else if (command == "review") review(files, count == 3 ? arguments[2] : "");
	else if (command == "scene") play_scene(files, arguments[2], arguments[3], std::strtof(arguments[4], nullptr));
	else if (command == "ways") find_ways(files, count == 3 ? arguments[2] : "");
	else if (command == "xml") print_xml(files, game_directory, arguments[2]);
	else if ((command == "verify" ? verify(files) : command == "verify-sounds" ? verify_sounds(files, load_codebooks(arguments[1])) : command == "verify-models" ? verify_models(files) : command == "verify-scripts" ? verify_scripts(files) : command == "verify-game" || command == "verify-coop" ? verify_game(files, count == 3 ? arguments[2] : "", command == "verify-coop") : command == "verify-story" ? verify_story(files) : verify_levels(files, count == 3 ? arguments[2] : "")) > 0) return EXIT_FAILURE;
	return EXIT_SUCCESS;
}
} // namespace

int main(int argc, char** argv)
{
	try
	{
		return run(std::span<const char* const>(argv, std::size_t(argc)).subspan(argc > 0 ? 1 : 0));
	}
	catch (const std::exception& e)
	{
		std::println(stderr, "{}", e.what());
		return EXIT_FAILURE;
	}
}
