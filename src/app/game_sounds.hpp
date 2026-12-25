#pragma once

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "app/character_scene.hpp"
#include "app/character_view.hpp"
#include "app/sound_player.hpp"
#include "formats/game_files.hpp"
#include "game/game.hpp"
#include "world/level.hpp"
#include "world/sounds.hpp"

namespace app
{
// What is heard while a game goes on.
class GameSounds
{
public:
	// they have to outlive it
	GameSounds(const formats::GameFiles& files, SoundPlayer& player);
	~GameSounds();
	GameSounds(const GameSounds&) = delete;
	GameSounds& operator=(const GameSounds&) = delete;

	// Everything becomes silent, for another game.
	void clear();
	void enter(const game::Game& game, const world::Level& level);
	// Once per frame. The listener is where the camera looks at, or the camera itself in dialogs.
	void update(game::Game& game, glm::vec3 listener, glm::vec3 right);
	// something that is shown as long as it is in the list: a spell in the air, a wall of fire, somebody who burns
	struct ShownEffect
	{
		// different for all of them
		std::string key;
		std::string name;
		glm::vec3 position{0.0f};
	};
	void update_effects(std::span<const ShownEffect> effects);
	// one that is over soon, such as an explosion
	void begin_effect(const std::string& name, glm::vec3 position);
	// what a hero does
	struct Player
	{
		std::vector<CharacterView::Cue> cues;
		glm::vec3 position{0.0f};
	};
	// what the models do; only what is near the own player is heard
	void update_characters(game::Game& game, CharacterScene& characters, std::span<const Player> players, std::size_t own_player);

private:
	struct Voice
	{
		SoundPlayer::Object object = 0;
		const world::Dialog::Line* line = nullptr;
	};
	struct Talk
	{
		// of the dialog, as another one may be at the same place later
		std::string name;
		std::vector<std::string> banks;
		Voice voice;
		bool is_present = false;
	};

	const formats::GameFiles& files;
	SoundPlayer& player;
	world::LevelSounds sounds;
	std::vector<std::string> level_banks;
	// loaded by the story
	std::vector<std::string> story_banks;
	// the voice of the player's character
	std::string voice_bank;
	// by the keys of the effects, the event with which each ends
	std::unordered_map<std::string, std::string> shown_effects;
	uint32_t begun_effect_count = 0;
	// of the characters that are or were in the level
	std::set<std::string> character_banks;
	std::size_t known_character_count = 0;
	std::unordered_map<std::string, std::string> ground_names;
	// for each of the level's music areas, whether the player is in it
	std::vector<bool> is_in_music;
	// by what is being talked
	std::unordered_map<const game::DialogPlayer*, Talk> talks;

	// what belongs to the level
	void leave();
	void update_talk(const game::DialogPlayer& dialog, bool is_near, const game::Game& game);
	void start(const world::LevelSounds::Point& point);
	void end_talk(Talk& talk);
	void play_cues(const std::vector<CharacterView::Cue>& cues, const std::string& tag, const std::string& weapon, const std::string& name, glm::vec3 position, const sim::Collision& collision, bool is_female = false);
	void perform(const game::Game::Sound& sound, const game::Game& game);
};
} // namespace app
