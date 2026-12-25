#pragma once

#include <cstddef>
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "formats/game_files.hpp"
#include "world/episode.hpp"

namespace world
{
// A conversation, or what characters say to each other without the player.
struct Dialog
{
	struct Animation
	{
		std::string speaker;
		std::string name;
		// in seconds since the beginning of the line
		float start = 0.0f;
		// 0 if it isn't known
		float length = 0.0f;
		// only moves a part of the body, such as the face
		bool is_layered = false;
	};
	struct Camera
	{
		float start = 0.0f;
		// The place is relative to the feet of this speaker, who looked in the direction of the yaw. Without one, it is a place in the level.
		std::string speaker;
		float speaker_yaw = 0.0f;
		glm::vec3 position{0.0f};
		// In radians, like those of the player's camera. The yaw is relative to that of the speaker.
		float yaw = 0.0f;
		float pitch = 0.0f;
		// across the picture in degrees
		float field_of_view = 65.0f;
	};
	// something that a character does or that happens to it
	struct Action
	{
		enum class Kind
		{
			// the target is the name of another speaker or character
			LookAtCharacter,
			// the target of these is a point of the level
			LookAtPoint,
			TurnLikePoint,
			Teleport,
			TeleportAndTurn,
			Show,
			Hide,
			// the target is the name of the effect
			Effect
		};

		Kind kind = Kind::Effect;
		std::string speaker;
		std::string target;
		float start = 0.0f;
		// of an effect, above the feet
		float height = 0.0f;
	};
	// the picture becomes black, or comes back
	struct Fade
	{
		float start = 0.0f;
		float length = 0.0f;
		bool is_out = false;
	};
	struct Line
	{
		// whether the player chooses it
		bool is_choice = false;
		bool is_end = false;
		// the choice to read the mind of whoever one talks to, which not everybody can. The original had a price in experience for it.
		bool reads_mind = false;
		std::string speaker;
		std::string text;
		// the event for its voice; may be empty
		std::string sound;
		// 0 if it isn't known, see load_voice_lengths()
		float voice_seconds = 0.0f;
		// how long it takes at least, even if nothing is said
		float min_seconds = 0.0f;
		// It is only possible if the first ones are set and the others aren't. Those that begin with "0;" belong to the dialog, the others are events of the story.
		std::vector<std::string> needed_flags;
		std::vector<std::string> forbidden_flags;
		std::vector<std::string> set_flags;
		std::vector<std::string> cleared_flags;
		// Among the lines. If characters go on, it is the first one that is possible; otherwise, the player chooses.
		std::vector<std::size_t> next;
		std::vector<Animation> animations;
		std::vector<Camera> cameras;
		std::vector<Action> actions;
		std::vector<Fade> fades;
	};

	std::string name;
	// nobody has to do anything, and the game goes on meanwhile
	bool is_automated = false;
	bool turns_characters = true;
	// whether one can go on while nothing is said
	bool can_skip_pauses = true;
	std::vector<Line> lines;
	// the first one that is possible begins
	std::vector<std::size_t> beginnings;
	// the names of the characters that belong to the speakers
	std::unordered_map<std::string, std::string> cast;

	// The player watches it, though nobody talks to the player.
	bool is_scene() const { return is_automated && std::ranges::any_of(lines, [](const Line& line) { return !line.cameras.empty(); }); }
};

// None if there is no such dialog. Throws a FormatError if it isn't valid.
std::optional<Dialog> load_dialog(const formats::GameFiles& files, Episode episode, std::string_view name);
} // namespace world
