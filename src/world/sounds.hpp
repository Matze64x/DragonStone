#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "formats/game_files.hpp"
#include "world/dialogs.hpp"
#include "world/episode.hpp"
#include "world/triggers.hpp"

namespace world
{
// What is heard in a level without anybody doing something. Events and banks are those of the game's sounds, see docs/formats/sounds.md.
struct LevelSounds
{
	struct Point
	{
		// in lower case, for the story
		std::string name;
		std::string event;
		glm::vec3 position{0.0f};
		bool is_active = true;
	};
	// a river or the like, which is heard from its closest place
	struct Noise
	{
		std::string name;
		std::string event;
		Area area;
	};
	// has events for entering and leaving it, which begin with its name
	struct Music
	{
		std::string name;
		Area area;
	};

	// that begins the music and the noises of the whole level
	std::string event;
	std::vector<std::string> banks;
	std::vector<Point> points;
	std::vector<Noise> noises;
	std::vector<Music> music;
};

LevelSounds load_level_sounds(const formats::GameFiles& files, Episode episode, std::string_view level_directory);
// What the ground of each texture is called in the names of sounds, such as "GRASS". The textures are in lower case, without the end of the file's name.
std::unordered_map<std::string, std::string> load_ground_names(const formats::GameFiles& files);
// The same for one texture. Many that the ground is painted with aren't in the list of the original; those are told by the words in their names. Empty if nothing fits.
std::string find_ground_name(const std::unordered_map<std::string, std::string>& names, const std::string& texture);
// the closest place in it
glm::vec3 find_closest(const Area& area, glm::vec3 position);
// The banks with what is said in a dialog, which has the names of the sounds. Empty if it is silent.
// The files with the gestures and the lips of a dialog, which are called like the banks.
std::vector<std::string> find_dialog_animation_files(const formats::GameFiles& files, Episode episode, const Dialog& dialog);
std::vector<std::string> find_voice_banks(const formats::GameFiles& files, const Dialog& dialog);
// fills in how long it takes to say the lines
void load_voice_lengths(const formats::GameFiles& files, Dialog& dialog);
} // namespace world
