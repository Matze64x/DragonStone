#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/character_scene.hpp"
#include "app/character_view.hpp"
#include "app/fly_camera.hpp"
#include "app/level_scene.hpp"
#include "app/viewer.hpp"
#include "model/character_library.hpp"
#include "sim/navigation.hpp"
#include "sim/simulation.hpp"
#include "world/items.hpp"
#include "world/triggers.hpp"

namespace app
{
// The game: a character walks through the levels, seen from behind.
class GameView : public Viewer
{
public:
	struct Start
	{
		// a part of the level's name
		std::string level_name;
		// instead of the usual place
		std::optional<std::array<float, 3>> position;
		// yaw and pitch of the camera in degrees
		std::optional<std::array<float, 2>> direction;
		std::string lighting_name;
	};

	// the scene has to outlive it
	GameView(const formats::GameFiles& files, LevelScene& scene, render::Renderer& renderer, const Start& start);

	void update(const vkte::EventHandler& event_handler, float seconds) override;
	render::View get_view(vk::Extent2D resolution) const override;
	void draw_debug_ui() override;
	void draw_overlay() override;
	bool captures_mouse() const override { return is_mouse_captured; }

private:
	const formats::GameFiles& files;
	LevelScene& scene;
	render::Renderer& renderer;
	model::CharacterLibrary library;
	std::optional<CharacterView> player_view;
	CharacterScene characters;
	std::string lighting_name;
	world::Episode episode = world::Episode::EgoDraconis;
	std::unordered_map<std::string, world::Point> points;
	std::unordered_map<std::string, world::Path> paths;
	// before the simulation, which uses it
	std::unique_ptr<sim::Collision> collision;
	std::unique_ptr<sim::Navigation> navigation;
	std::unique_ptr<sim::Simulation> simulation;
	// the one of whoever sits at this machine
	std::size_t own_player = 0;
	// between the last two ticks, for what is shown
	sim::PlayerState last_state;
	glm::vec3 shown_position{0.0f};
	float shown_yaw = 0.0f;
	// that isn't simulated yet
	float remaining_seconds = 0.0f;
	bool wants_jump = false;
	bool walks = false;
	bool is_mouse_captured = true;
	// around the character
	float camera_yaw = 0.0f;
	float camera_pitch = -0.15f;
	float wanted_distance = 4.5f;
	float camera_distance = 4.5f;
	FlyCamera camera;
	// of the scene, with the character
	std::span<const render::ModelInstance> instances;
	// the door that would be used
	std::optional<std::size_t> near_door;
	std::string message;
	float message_seconds = 0.0f;

	void enter(const std::string& level_directory, glm::vec3 position, float yaw);
	std::unique_ptr<sim::Characters> make_characters();
	void use_door(const world::Item& door);
	void show_message(const std::string& text);
	void place_camera(float seconds);
	void find_door();
};
} // namespace app
