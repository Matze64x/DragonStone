#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "app/orbit_camera.hpp"
#include "formats/character_catalog.hpp"
#include "formats/game_files.hpp"
#include "model/loader.hpp"
#include "model/texture_cache.hpp"
#include "render/renderer.hpp"
#include "vkte_window/event_handler.hpp"

namespace app
{
// Shows any of the game's models with its animations.
class ModelViewer
{
public:
	// Starts with the first model and animation whose names contain these. The animation stays at the time, if there is one.
	ModelViewer(const formats::GameFiles& files, render::Renderer& renderer, const std::string& model_name, const std::string& animation_name, std::optional<float> time);

	void update(const vkte::EventHandler& event_handler, float seconds);
	// valid until the next call of update()
	render::ModelView get_view(vk::Extent2D resolution) const;
	void draw_debug_ui();

private:
	const formats::GameFiles& files;
	render::Renderer& renderer;
	formats::CharacterCatalog catalog;
	model::TextureCache textures;
	OrbitCamera camera;
	// of the files, sorted
	std::vector<std::string> names;
	std::array<char, 100> filter{};
	std::size_t current_name = 0;
	// what the user has clicked on, for the next update
	std::optional<std::size_t> next_name;
	model::AnimatedModel current;
	// why it couldn't be loaded
	std::string error;
	std::optional<std::size_t> animation;
	std::vector<std::optional<uint32_t>> animated_nodes;
	float time = 0.0f;
	bool is_paused = false;
	std::vector<glm::mat4> node_places;
	std::vector<render::ModelInstance> instances;

	void load(std::size_t name);
	void select_animation(std::optional<std::size_t> index);
	void update_pose();
	void frame_model();
};
} // namespace app
