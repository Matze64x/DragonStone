#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "app/effect_scene.hpp"
#include "app/fly_camera.hpp"
#include "app/level_scene.hpp"
#include "app/viewer.hpp"
#include "formats/game_files.hpp"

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
		// shown again and again, with commas in between; the scene has to outlive the viewer if there are some
		std::string effect_names;
		EffectScene* effects = nullptr;
		// for automated checks, every frame lasts equally long for the effects
		bool has_fixed_steps = false;
	};

	// the scene has to outlive it
	LevelViewer(const formats::GameFiles& files, LevelScene& scene, render::Renderer& renderer, const Start& start);

	void update(const vkte::EventHandler& event_handler, float seconds) override;
	render::View get_view(vk::Extent2D resolution) const override;
	void draw_debug_ui() override;
	bool captures_mouse() const override { return is_turning; }

private:
	LevelScene& scene;
	render::Renderer& renderer;
	std::vector<std::string> names;
	std::size_t current_name = 0;
	// what the user has clicked on, for the next update
	std::optional<std::size_t> next_name;
	std::optional<std::size_t> next_lighting;
	std::string error;
	FlyCamera camera;
	// in meters per second
	float speed = 15.0f;
	bool is_turning = false;
	std::vector<render::ModelInstance> instances;
	std::vector<render::ParticleBatch> particles;
	std::vector<render::Lamp> lamps;
	EffectScene* effects = nullptr;
	std::vector<std::string> effect_names;
	float effect_seconds = 0.0f;
	bool has_fixed_steps = false;

	void show_effects(float seconds);
	void load(std::size_t name, const std::string& lighting_name);
};
} // namespace app
