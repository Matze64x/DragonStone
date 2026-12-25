#include "app/game_sounds.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <utility>

#include "formats/text.hpp"

namespace app
{
namespace
{
constexpr float fade_seconds = 0.1f;
constexpr const char* player_tag = "Player";
constexpr const char* dragon_tag = "PlayerDragon";
// what the player's character does, and other people
constexpr std::array<const char*, 4> player_banks{"Player_General_01", "HumanMale", "HumanFemale", "Player_Dragon"};

// Characters, items and places are told apart by the first letter.
SoundPlayer::Object make_object(char kind, const std::string& name)
{
	return std::max<SoundPlayer::Object>(std::hash<std::string>()(kind + name), 1);
}
} // namespace

GameSounds::GameSounds(const formats::GameFiles& files, SoundPlayer& player) : files(files), player(player), ground_names(world::load_ground_names(files))
{
	for (const char* const bank : player_banks) player.load_bank(bank);
}

GameSounds::~GameSounds()
{
	clear();
	for (const char* const bank : player_banks) player.unload_bank(bank);
}

void GameSounds::clear()
{
	leave();
	for (const std::string& bank : story_banks) player.unload_bank(bank);
	story_banks.clear();
}

void GameSounds::leave()
{
	player.stop_all(fade_seconds);
	for (auto& [dialog, talk] : talks) end_talk(talk);
	talks.clear();
	for (const std::string& bank : level_banks) player.unload_bank(bank);
	for (const world::LevelSounds::Point& point : sounds.points) player.forget(make_object('p', point.name));
	for (const world::LevelSounds::Noise& noise : sounds.noises) player.forget(make_object('p', noise.name));
	for (const std::string& bank : character_banks) player.unload_bank(bank);
	character_banks.clear();
	known_character_count = 0;
	level_banks.clear();
	is_in_music.clear();
	sounds = {};
}

void GameSounds::enter(const game::Game& game, const world::Level& level)
{
	leave();
	sounds = world::load_level_sounds(files, game.get_episode(), level.name);
	level_banks = sounds.banks;
	for (const std::string& bank : level_banks) player.load_bank(bank);
	player.post(sounds.event);
	for (const world::LevelSounds::Point& point : sounds.points)
	{
		if (game.is_sound_point_on(point.name).value_or(point.is_active)) start(point);
	}
	for (const world::LevelSounds::Noise& noise : sounds.noises) player.post(noise.event, make_object('p', noise.name));
	is_in_music.assign(sounds.music.size(), false);
}

void GameSounds::start(const world::LevelSounds::Point& point)
{
	const SoundPlayer::Object object = make_object('p', point.name);
	player.set_position(object, point.position);
	player.post(point.event, object);
}

void GameSounds::end_talk(Talk& talk)
{
	if (talk.voice.line) player.stop(talk.voice.object, fade_seconds);
	talk.voice.line = nullptr;
	for (const std::string& bank : talk.banks) player.unload_bank(bank);
}

void GameSounds::update_talk(const game::DialogPlayer& dialog, bool is_near, const game::Game& game)
{
	Talk& talk = talks[&dialog];
	talk.is_present = true;
	if (talk.name != dialog.get_dialog().name)
	{
		end_talk(talk);
		talk.name = dialog.get_dialog().name;
		talk.banks = world::find_voice_banks(files, dialog.get_dialog());
		for (const std::string& bank : talk.banks) player.load_bank(bank);
	}
	const world::Dialog::Line* const line = dialog.is_over() ? nullptr : &dialog.get_line();
	if (line != talk.voice.line)
	{
		if (talk.voice.line) player.stop(talk.voice.object, fade_seconds);
		talk.voice.line = line;
		// each line has its own, so that stopping the last one doesn't stop it
		if (line) talk.voice.object = make_object('v', dialog.get_dialog().name + line->sound);
		if (line && !line->sound.empty()) player.post(line->sound, talk.voice.object);
	}
	// whom the player talks to is always heard well
	if (!line || is_near) return;
	if (const std::optional<game::Game::Speaker> speaker = game.find_speaker(dialog, line->speaker)) player.set_position(talk.voice.object, speaker->position);
}

void GameSounds::perform(const game::Game::Sound& sound, const game::Game& game)
{
	using Kind = game::Game::Sound::Kind;
	switch (sound.kind)
	{
		case Kind::Event:
		{
			if (sound.object.empty())
			{
				player.post(sound.name);
				break;
			}
			const SoundPlayer::Object object = make_object(sound.is_item ? 'i' : 'c', sound.object);
			if (const std::optional<glm::vec3> position = game.find_place(sound)) player.set_position(object, *position);
			player.post(std::array{sound.name, sound.other_name}, object);
			break;
		}
		case Kind::LoadBank:
			if (std::ranges::contains(story_banks, sound.name)) break;
			player.load_bank(sound.name);
			story_banks.push_back(sound.name);
			break;
		case Kind::UnloadBank:
			if (std::erase(story_banks, sound.name) > 0) player.unload_bank(sound.name);
			break;
		case Kind::StopPoint: player.stop(make_object('p', sound.name), fade_seconds); break;
		case Kind::StartPoint:
			if (const auto point = std::ranges::find(sounds.points, sound.name, &world::LevelSounds::Point::name); point != sounds.points.end()) start(*point);
			break;
	}
}

void GameSounds::play_cues(const std::vector<CharacterView::Cue>& cues, const std::string& tag, const std::string& weapon, const std::string& name, glm::vec3 position, const sim::Collision& collision)
{
	if (cues.empty() || tag.empty()) return;
	const SoundPlayer::Object object = make_object('c', name);
	player.set_position(object, position);
	for (const CharacterView::Cue& cue : cues)
	{
		std::vector<std::string> events{std::format("{}_{}", tag, cue.name)};
		// the more exact one comes first
		if (cue.is_animation && !weapon.empty()) events.insert(events.begin(), events.front() + weapon);
		if (!cue.is_animation)
		{
			const std::string ground = world::find_ground_name(ground_names, collision.find_ground_texture(position));
			if (!ground.empty()) events.insert(events.begin(), std::format("{}_{}", events.front(), ground));
		}
		// the player's character has the voice of the others
		if (tag == player_tag) events.push_back(std::format("{}_{}", is_female ? "HumanFemale" : "HumanMale", cue.name));
		player.post(events, object);
	}
}

void GameSounds::update_characters(game::Game& game, CharacterScene& characters, CharacterView& player_view, glm::vec3 player_position)
{
	// further away, nothing can be heard
	constexpr float max_distance = 60.0f;
	const sim::Collision& collision = *game.get_collision();
	is_female = game.get_hero(0).is_female;
	play_cues(player_view.take_cues(), game.is_dragon(0) ? dragon_tag : player_tag, game.is_dragon(0) ? std::string() : game.get_weapon_sound(0), "player", player_position, collision);
	player.set_position(make_object('c', "player"), player_position);
	const sim::Characters& all = *game.get_simulation()->get_characters();
	for (; known_character_count < all.get_count(); known_character_count++)
	{
		for (const std::string& bank : all.get_source(known_character_count).sound_banks)
		{
			if (character_banks.insert(formats::to_lower(bank)).second) player.load_bank(bank);
		}
	}
	for (std::size_t i = 0; i < all.get_count(); i++)
	{
		const std::vector<CharacterView::Cue> cues = characters.take_cues(i);
		const glm::vec3 position = all.get_state(i).position;
		const world::Character& source = all.get_source(i);
		// flyers are larger
		if (glm::distance(position, player_position) > (source.flies ? max_distance * 3.0f : max_distance)) continue;
		const std::string name = formats::to_lower(source.name);
		player.set_position(make_object('c', name), position);
		play_cues(cues, source.sound_tag, source.weapon_sound, name, position, collision);
	}
}

void GameSounds::update(game::Game& game, glm::vec3 listener, glm::vec3 right)
{
	player.set_listener(listener, right);
	for (const world::LevelSounds::Noise& noise : sounds.noises) player.set_position(make_object('p', noise.name), world::find_closest(noise.area, listener));
	for (std::size_t i = 0; i < sounds.music.size(); i++)
	{
		const world::LevelSounds::Music& music = sounds.music[i];
		const bool is_in = music.area.contains(listener);
		if (is_in == is_in_music[i]) continue;
		is_in_music[i] = is_in;
		player.post(music.name + (is_in ? "_enter" : "_exit"));
	}
	for (const game::Game::Sound& sound : game.take_sounds()) perform(sound, game);

	for (auto& [dialog, talk] : talks) talk.is_present = false;
	if (game.get_dialog()) update_talk(*game.get_dialog(), true, game);
	for (const std::unique_ptr<game::DialogPlayer>& remark : game.get_remarks()) update_talk(*remark, false, game);
	std::erase_if(talks, [&](auto& entry)
	{
		if (!entry.second.is_present) end_talk(entry.second);
		return !entry.second.is_present;
	});
}
} // namespace app
