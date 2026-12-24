#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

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
	GameSounds(const formats::GameFiles& files, SoundPlayer& player) : files(files), player(player) {}
	~GameSounds();
	GameSounds(const GameSounds&) = delete;
	GameSounds& operator=(const GameSounds&) = delete;

	// Everything becomes silent, for another game.
	void clear();
	void enter(world::Episode episode, const world::Level& level);
	// Once per frame. The listener is where the camera looks at, or the camera itself in dialogs.
	void update(game::Game& game, glm::vec3 listener, glm::vec3 right);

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
	// for each of the level's music areas, whether the player is in it
	std::vector<bool> is_in_music;
	// by what is being talked
	std::unordered_map<const game::DialogPlayer*, Talk> talks;

	// what belongs to the level
	void leave();
	void update_talk(const game::DialogPlayer& dialog, bool is_near, const game::Game& game);
	void end_talk(Talk& talk);
	void perform(const game::Game::Sound& sound, const game::Game& game);
};
} // namespace app
