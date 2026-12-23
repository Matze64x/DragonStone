#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "app/fly_camera.hpp"
#include "app/viewer.hpp"
#include "formats/character_catalog.hpp"
#include "formats/game_files.hpp"
#include "model/texture_cache.hpp"
#include "world/level.hpp"

namespace app
{
// Flies through any of the game's levels.
class LevelViewer : public Viewer
{
public:
	struct Start
	{
		// a part of the level's name
		std::string level_name;
		// instead of the middle of the level
		std::optional<std::array<float, 3>> position;
		// yaw and pitch in degrees
		std::optional<std::array<float, 2>> direction;
		// a part of the name of the light, such as "night"; daylight if there is none
		std::string lighting_name;
	};

	LevelViewer(const formats::GameFiles& files, render::Renderer& renderer, const Start& start);

	void update(const vkte::EventHandler& event_handler, float seconds) override;
	render::View get_view(vk::Extent2D resolution) const override;
	void draw_debug_ui() override;
	bool captures_mouse() const override { return is_turning; }

private:
	const formats::GameFiles& files;
	render::Renderer& renderer;
	formats::CharacterCatalog catalog;
	std::vector<std::string> names;
	std::size_t current_name = 0;
	// what the user has clicked on, for the next update
	std::optional<std::size_t> next_name;
	std::string error;
	FlyCamera camera;
	render::Environment environment;
	std::vector<std::string> lighting_names;
	std::size_t current_lighting = 0;
	std::optional<std::size_t> next_lighting;
	std::vector<render::Lamp> lamps;
	model::TextureCache textures;
	// in meters per second
	float speed = 15.0f;
	bool is_turning = false;
	// by model
	std::vector<std::vector<glm::mat4>> node_places;
	// those that are always there come first, then the grass around the camera
	std::vector<render::ModelInstance> instances;
	std::size_t lasting_count = 0;
	std::vector<world::GrassCell> grass;
	std::vector<uint32_t> models;

	void load(std::size_t name, const std::string& lighting_name);
	void load_lighting(std::size_t lighting);
	void place_grass();
};
} // namespace app
