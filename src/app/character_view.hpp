#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "app/level_scene.hpp"
#include "model/loader.hpp"
#include "render/renderer.hpp"
#include "sim/simulation.hpp"

namespace app
{
// How a player's character looks and moves.
class CharacterView
{
public:
	// throws like model::load_model()
	CharacterView(const formats::GameFiles& files, LevelScene& scene, const std::string& model_file, const std::string& animation_file);

	// the renderer forgets its models with every new level
	void add_to(render::Renderer& renderer) { renderer_model = renderer.add_model(source.model); }
	void update(const sim::PlayerState& state, float seconds);
	// valid until the next update
	render::ModelInstance get_instance(glm::vec3 position, float yaw) const;

private:
	struct Clip
	{
		const model::Animation* animation = nullptr;
		std::vector<std::optional<uint32_t>> nodes;
	};

	model::AnimatedModel source;
	std::unordered_map<std::string, Clip> clips;
	uint32_t renderer_model = 0;
	std::string current;
	float current_seconds = 0.0f;
	// what is being left, and how far
	std::vector<model::Pose> last_poses;
	std::vector<model::Pose> fade_poses;
	float fade_seconds = 0.0f;
	bool was_on_ground = true;
	std::vector<glm::mat4> node_places;

	void play(const std::string& name);
	bool is_over() const;
};
} // namespace app
