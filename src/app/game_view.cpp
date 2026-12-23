#include "app/game_view.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <random>

#include <imgui.h>
#include <spdlog/spdlog.h>

#include "formats/text.hpp"
#include "sim/geometry.hpp"

namespace app
{
namespace
{
constexpr const char* character_file = "Win32/Characters/Templates/PlayerHumanMale.cat";
constexpr const char* character_animations = "Win32/Characters/HumanMale/Player_M_Base.kfm";
// what the camera looks at, above the feet
constexpr float eye_height = 1.55f;
// a slow machine shows fewer pictures, but then the game runs slower as well instead of trying to catch up forever
constexpr float max_seconds_per_frame = 0.1f;

float to_yaw(glm::vec3 direction)
{
	return std::atan2(direction.x, direction.y);
}
} // namespace

GameView::GameView(const formats::GameFiles& files, LevelScene& scene, render::Renderer& renderer, const Start& start) : files(files), scene(scene), renderer(renderer), library(files, scene.get_catalog(), scene.get_textures()), lighting_name(start.lighting_name)
{
	const std::vector<std::string> levels = world::find_levels(files);
	const auto level = std::ranges::find_if(levels, [&](const std::string& name) { return formats::to_lower(name).contains(formats::to_lower(start.level_name)); });
	if (level == levels.end()) throw std::runtime_error("The game has no level whose name contains \"" + start.level_name + "\"");
	points = world::load_triggers(files, world::get_episode(*level)).points;
	episode = world::get_episode(*level);
	paths = world::load_paths(files, episode);
	// in front of the tavern if it is there, or at any other place with a name
	const world::Point* place = nullptr;
	for (const auto& [name, point] : points)
	{
		if (formats::to_lower(point.level_directory) != formats::to_lower(*level)) continue;
		if (!place || name == "bv_tavern_o") place = &point;
		if (name == "bv_tavern_o") break;
	}
	glm::vec3 position = place ? place->position : glm::vec3(0.0f);
	float yaw = place ? to_yaw(place->direction) : 0.0f;
	if (start.position) position = {(*start.position)[0], (*start.position)[1], (*start.position)[2]};
	if (start.direction) yaw = glm::radians((*start.direction)[0]);
	enter(*level, position, yaw);
	if (start.direction) camera_pitch = glm::radians((*start.direction)[1]);
}

void GameView::enter(const std::string& level_directory, glm::vec3 position, float yaw)
{
	// first what uses the old level
	simulation.reset();
	navigation.reset();
	collision.reset();
	near_door.reset();
	// some doors lead to another place in the same level
	if (formats::to_lower(level_directory) != formats::to_lower(scene.get_level().name))
	{
		show_message(scene.load(episode, level_directory, lighting_name).value_or(""));
		const std::shared_ptr<const model::CharacterModel> player_model = library.load(character_file, character_animations);
		player_view.emplace(player_model, renderer.add_model(player_model->model));
		characters = CharacterScene(scene.get_level().characters, library, renderer);
		library.clean_up();
	}
	const sim::Geometry geometry = sim::build_geometry(scene.get_level());
	collision = std::make_unique<sim::Collision>(geometry);
	navigation = std::make_unique<sim::Navigation>(geometry);
	simulation = std::make_unique<sim::Simulation>(*collision);
	simulation->set_characters(make_characters());
	own_player = simulation->add_player(position + glm::vec3(0.0f, 0.0f, 0.1f), yaw);
	last_state = simulation->get_player(own_player);
	shown_position = position;
	shown_yaw = yaw;
	remaining_seconds = 0.0f;
	camera_yaw = yaw;
	camera_pitch = -0.15f;
	camera_distance = wanted_distance;
	scene.adapt_exposure(position, {});
}

std::unique_ptr<sim::Characters> GameView::make_characters()
{
	const auto read_script = [this](const std::string& name) -> std::optional<std::string>
	{
		const formats::GameFiles::Entry* const entry = files.find("Scripts/" + name);
		if (!entry) return std::nullopt;
		const std::vector<std::byte> data = files.read(*entry);
		return std::string(reinterpret_cast<const char*>(data.data()), data.size());
	};
	return std::make_unique<sim::Characters>(*collision, *navigation, sim::Characters::Setup{.level_directory = scene.get_level().name, .characters = scene.get_level().characters, .animation_times = characters.get_animation_times(), .points = points, .paths = paths, .read_script = read_script, .seed = std::random_device()()});
}

void GameView::update(const vkte::EventHandler& event_handler, float seconds)
{
	constexpr float radians_per_pixel = 0.0028f;
	constexpr float min_pitch = -1.3f;
	constexpr float max_pitch = 0.9f;
	if (event_handler.was_key_pressed(vkte::Key::Escape)) is_mouse_captured = !is_mouse_captured;
	if (event_handler.was_key_pressed(vkte::Key::Tab)) walks = !walks;
	if (is_mouse_captured)
	{
		const vkte::MouseVector motion = event_handler.get_mouse_motion();
		camera_yaw += motion.x * radians_per_pixel;
		camera_pitch = std::clamp(camera_pitch - motion.y * radians_per_pixel, min_pitch, max_pitch);
	}
	wanted_distance = std::clamp(wanted_distance - event_handler.get_mouse_wheel_motion().y * 0.5f, 1.5f, 9.0f);
	const auto get_direction = [&](vkte::Key forwards, vkte::Key backwards) { return float(event_handler.is_key_down(forwards)) - float(event_handler.is_key_down(backwards)); };
	const float right = get_direction(vkte::Key::D, vkte::Key::A);
	const float forward = get_direction(vkte::Key::W, vkte::Key::S);
	const glm::vec2 direction = glm::vec2(std::cos(camera_yaw), -std::sin(camera_yaw)) * right + glm::vec2(std::sin(camera_yaw), std::cos(camera_yaw)) * forward;
	wants_jump = wants_jump || event_handler.was_key_pressed(vkte::Key::Space);

	seconds = std::min(seconds, max_seconds_per_frame);
	remaining_seconds += seconds;
	while (remaining_seconds >= sim::seconds_per_tick)
	{
		last_state = simulation->get_player(own_player);
		characters.remember(*simulation->get_characters());
		simulation->set_input(own_player, {.direction = direction, .walks = walks, .jumps = wants_jump});
		wants_jump = false;
		simulation->tick();
		remaining_seconds -= sim::seconds_per_tick;
	}
	const sim::PlayerState& state = simulation->get_player(own_player);
	const float part = remaining_seconds / sim::seconds_per_tick;
	shown_position = glm::mix(last_state.position, state.position, part);
	shown_yaw = last_state.yaw + std::remainder(state.yaw - last_state.yaw, 2.0f * std::acos(-1.0f)) * part;
	player_view->update({.speed = glm::length(glm::vec2(state.velocity)), .is_on_ground = state.is_on_ground, .air_seconds = state.air_seconds, .vertical_speed = state.velocity.z, .animation = {}}, seconds);
	for (const std::string& problem : simulation->get_characters()->take_problems()) spdlog::warn("{}", problem);

	find_door();
	if (near_door && event_handler.was_key_pressed(vkte::Key::E)) use_door(world::Item(scene.get_level().items[*near_door]));
	message_seconds = std::max(message_seconds - seconds, 0.0f);
	place_camera(seconds);
	scene.get_environment().seconds += seconds;
	scene.adapt_exposure(shown_position, seconds);
	std::vector<render::ModelInstance>& all = scene.collect_instances(camera.position);
	// one would look into the body
	constexpr float min_distance = 0.8f;
	if (camera_distance > min_distance) all.push_back(player_view->get_instance(shown_position, shown_yaw));
	characters.update(*simulation->get_characters(), part, seconds, camera.position);
	characters.add_instances(all);
	instances = all;
}

void GameView::find_door()
{
	constexpr float max_distance = 2.8f;
	near_door.reset();
	float distance = max_distance;
	const std::vector<world::Item>& items = scene.get_level().items;
	for (std::size_t i = 0; i < items.size(); i++)
	{
		if (items[i].type != "Door" || items[i].destination.empty()) continue;
		const glm::vec3 way = glm::vec3(items[i].transform[3]) - shown_position;
		// the origin of some doors is at their top or side
		const float door_distance = glm::length(glm::vec3(way.x, way.y, std::max(std::abs(way.z) - 2.0f, 0.0f)));
		if (door_distance >= distance) continue;
		distance = door_distance;
		near_door = i;
	}
}

void GameView::use_door(const world::Item& door)
{
	const auto point = points.find(formats::to_lower(door.destination));
	if (point == points.end()) show_message("This door leads nowhere.");
	else enter(point->second.level_directory, point->second.position, to_yaw(point->second.direction));
}

void GameView::show_message(const std::string& text)
{
	constexpr float message_duration = 4.0f;
	message = text;
	message_seconds = message_duration;
}

void GameView::place_camera(float seconds)
{
	constexpr float camera_radius = 0.2f;
	constexpr float return_speed = 6.0f;
	camera.yaw = camera_yaw;
	camera.pitch = camera_pitch;
	const glm::vec3 eye = shown_position + glm::vec3(0.0f, 0.0f, eye_height);
	const glm::vec3 backwards = -glm::vec3(std::cos(camera_pitch) * std::sin(camera_yaw), std::cos(camera_pitch) * std::cos(camera_yaw), std::sin(camera_pitch));
	// comes closer at once if something is in the way, and goes back slowly
	const float free_distance = collision->cast_sphere(eye, camera_radius, backwards, wanted_distance).value_or(wanted_distance);
	camera_distance = std::min(free_distance, camera_distance + return_speed * seconds);
	camera.position = eye + backwards * camera_distance;
}

render::View GameView::get_view(vk::Extent2D resolution) const
{
	return {.camera = {.view_projection = camera.get_view_projection(float(resolution.width) / float(resolution.height)), .position = camera.position}, .environment = scene.get_environment(), .instances = instances};
}

void GameView::draw_debug_ui()
{
	const sim::PlayerState& state = simulation->get_player(own_player);
	ImGui::Text("%s", scene.get_level().name.c_str());
	ImGui::Text("At %.1f, %.1f, %.1f, %.1f m/s, %s", double(state.position.x), double(state.position.y), double(state.position.z), double(glm::length(state.velocity)), state.is_on_ground ? "on the ground" : "in the air");
	ImGui::Text("WASD to move, Space to jump, Tab to %s, E to use doors", walks ? "run" : "walk");
	ImGui::Text("Escape %s", is_mouse_captured ? "releases the mouse" : "gives the mouse to the camera");
}

void GameView::draw_overlay()
{
	std::string text;
	if (near_door)
	{
		const world::Item& door = scene.get_level().items[*near_door];
		text = std::format("E: {}", door.title.empty() ? "Door" : door.title);
	}
	else if (message_seconds > 0.0f) text = message;
	if (text.empty()) return;
	ImDrawList* const list = ImGui::GetForegroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float size = std::max(screen.y / 36.0f, 14.0f);
	const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(size, screen.x, 0.0f, text.c_str());
	const ImVec2 position((screen.x - extent.x) / 2.0f, screen.y * 0.72f);
	const float margin = size * 0.4f;
	list->AddRectFilled(ImVec2(position.x - margin, position.y - margin), ImVec2(position.x + extent.x + margin, position.y + extent.y + margin), IM_COL32(0, 0, 0, 150), margin);
	list->AddText(ImGui::GetFont(), size, position, IM_COL32(255, 240, 210, 255), text.c_str());
}
} // namespace app
