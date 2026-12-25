#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "model/character_library.hpp"
#include "render/view.hpp"

namespace app
{
// How a character looks while it moves.
class CharacterView
{
public:
	// what it does, whoever tells it to
	struct Motion
	{
		// horizontally, in meters per second
		float speed = 0.0f;
		// at which the animations for walking and running fit
		float walking_speed = 1.8f;
		float running_speed = 6.0f;
		bool is_on_ground = true;
		bool swims = false;
		// flies as a dragon; how much it goes forwards and to the right, from -1 to 1
		bool is_dragon = false;
		float forwards = 0.0f;
		float sideways = 0.0f;
		float air_seconds = 0.0f;
		float vertical_speed = 0.0f;
		// that it was told to play, in lower case; empty if there is none
		std::string animation;
		// a different one for each time that it was told
		uint64_t animation_start = 0;
		// for the weapon in its hands, such as "_1h"; may be empty
		std::string ending;
		// it stays at the end of the animation
		bool is_dead = false;
		// How it moves the lips, on top of everything else, and for how long already; empty if it doesn't.
		std::string face;
		float face_seconds = 0.0f;
	};

	CharacterView(std::shared_ptr<const model::CharacterModel> source, uint32_t renderer_model);

	void update(const Motion& motion, float seconds);
	// What it can do besides the usual animations while a dialog goes on; null for nothing.
	void set_dialog_animations(std::shared_ptr<const model::AnimationSet> animations);
	const std::string& get_body() const { return source->body; }
	// what should be heard: an animation that has begun, or a sound that belongs to its moment
	struct Cue
	{
		std::string name;
		bool is_animation = false;
	};
	// since the last call
	std::vector<Cue> take_cues() { return std::exchange(cues, {}); }
	// of the feet; valid until the next update
	render::ModelInstance get_instance(glm::vec3 position, float yaw) const;

private:
	struct Clip
	{
		// nullptr if there is none with this name
		const model::Animation* animation = nullptr;
		std::vector<std::optional<uint32_t>> nodes;
	};

	std::shared_ptr<const model::CharacterModel> source;
	std::shared_ptr<const model::AnimationSet> dialog_animations;
	uint32_t renderer_model = 0;
	std::unordered_map<std::string, Clip> clips;
	std::string current;
	uint64_t current_start = 0;
	std::vector<Cue> cues;
	float current_seconds = 0.0f;
	// what is being left, and how far
	std::vector<model::Pose> last_poses;
	std::vector<model::Pose> fade_poses;
	float fade_seconds = 0.0f;
	// that is still seen, and how much of it
	std::string face;
	float face_seconds = 0.0f;
	float face_part = 0.0f;
	bool was_swimming = false;
	bool was_on_ground = true;
	// whoever was dead from the beginning lies there already
	bool was_alive = false;
	std::vector<glm::mat4> node_places;

	const Clip& get_clip(const std::string& name);
	// those that belong to moments since then
	void add_sounds(const model::Animation& animation, float last_seconds, bool is_dead);
	// returns whether there is such an animation
	bool play(const std::string& name, uint64_t start = 0);
	// the one for the weapon if there is one
	bool play_variant(const std::string& name, const std::string& ending);
	bool is_over();
	void move_face(const Motion& motion, float seconds, std::vector<model::Pose>& poses);
	// returns how fast the animation has to go
	float choose(const Motion& motion);
};
} // namespace app
