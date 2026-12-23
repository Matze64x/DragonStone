#include "app/level_viewer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <string_view>

#include <imgui.h>
#include <spdlog/spdlog.h>

#include "model/loader.hpp"
#include "model/texture_cache.hpp"

namespace app
{
namespace
{
std::string to_lower(std::string_view text)
{
	std::string lower(text);
	for (char& c : lower)
	{
		if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
	}
	return lower;
}

// where most of the scenery is; the ground reaches much further
glm::vec3 find_middle(const world::Level& level)
{
	if (level.placements.empty()) return glm::vec3(0.0f);
	glm::vec3 middle(0.0f);
	for (int axis = 0; axis < 3; axis++)
	{
		std::vector<float> values;
		for (const world::Placement& placement : level.placements) values.push_back(placement.transform[3][axis]);
		const auto median = values.begin() + std::ptrdiff_t(values.size() / 2);
		std::ranges::nth_element(values, median);
		middle[axis] = *median;
	}
	return middle;
}
} // namespace

LevelViewer::LevelViewer(const formats::GameFiles& files, render::Renderer& renderer, const Start& start) : files(files), renderer(renderer), catalog(model::load_character_catalog(files)), names(world::find_levels(files))
{
	environment.fog_density = 0.0011f;
	if (names.empty()) return;
	const auto found = std::ranges::find_if(names, [&](const std::string& name) { return to_lower(name).contains(to_lower(start.level_name)); });
	if (found == names.end()) spdlog::warn("The game has no level whose name contains \"{}\"", start.level_name);
	load(found == names.end() ? 0 : std::size_t(found - names.begin()));
	if (start.position) camera.position = {(*start.position)[0], (*start.position)[1], (*start.position)[2]};
	if (start.direction)
	{
		camera.yaw = camera.pitch = 0.0f;
		camera.turn(glm::radians(glm::vec2((*start.direction)[0], (*start.direction)[1])));
	}
}

void LevelViewer::load(std::size_t name)
{
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	current_name = name;
	error.clear();
	world::Level level;
	model::TextureCache textures(files);
	try
	{
		level = world::load_level(files, catalog, names[name], textures);
	}
	catch (const std::exception& e)
	{
		error = e.what();
		spdlog::error("{}: {}", names[name], error);
	}
	for (const std::string& problem : level.problems) spdlog::warn("{}", problem);
	instances.clear();
	node_places.clear();
	renderer.clear_models();
	std::vector<uint32_t> models;
	for (const model::Model& model : level.models)
	{
		models.push_back(renderer.add_model(model));
		node_places.push_back(model.place_nodes(model.get_poses()));
	}
	for (const world::Placement& placement : level.placements) instances.push_back({.model = models[placement.model], .transform = placement.transform, .nodes = node_places[placement.model], .max_distance = placement.max_distance});
	constexpr float height_above_middle = 12.0f;
	camera.position = find_middle(level) + glm::vec3(0.0f, 0.0f, height_above_middle);
	spdlog::info("Loaded {} in {:.1f} s", names[name], std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count());
}

void LevelViewer::update(const vkte::EventHandler& event_handler, float seconds)
{
	constexpr float radians_per_pixel = 0.003f;
	constexpr float fast_factor = 5.0f;
	constexpr float speed_per_step = 1.2f;
	if (next_name) load(*next_name);
	next_name.reset();
	is_turning = event_handler.is_key_down(vkte::Key::MouseRight);
	if (is_turning)
	{
		const vkte::MouseVector motion = event_handler.get_mouse_motion();
		camera.turn(glm::vec2(motion.x, -motion.y) * radians_per_pixel);
	}
	speed = std::clamp(speed * std::pow(speed_per_step, event_handler.get_mouse_wheel_motion().y), 1.0f, 500.0f);
	const auto get_direction = [&](vkte::Key forwards, vkte::Key backwards) { return float(event_handler.is_key_down(forwards)) - float(event_handler.is_key_down(backwards)); };
	const glm::vec3 direction(get_direction(vkte::Key::D, vkte::Key::A), get_direction(vkte::Key::W, vkte::Key::S), get_direction(vkte::Key::E, vkte::Key::Q));
	camera.move(direction * speed * (event_handler.is_key_down(vkte::Key::Shift) ? fast_factor : 1.0f) * seconds);
	environment.seconds += seconds;
}

render::View LevelViewer::get_view(vk::Extent2D resolution) const
{
	return {.camera = {.view_projection = camera.get_view_projection(float(resolution.width) / float(resolution.height)), .position = camera.position}, .environment = environment, .instances = instances};
}

void LevelViewer::draw_debug_ui()
{
	constexpr ImVec2 list_size(460.0f, 260.0f);
	if (names.empty()) return;
	ImGui::Text("%s", names[current_name].c_str());
	if (!error.empty()) ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", error.c_str());
	ImGui::Text("%zu objects, %zu draw calls", instances.size(), renderer.get_draw_count());
	ImGui::Text("At %.1f, %.1f, %.1f, looking %.0f, %.0f", double(camera.position.x), double(camera.position.y), double(camera.position.z), double(glm::degrees(camera.yaw)), double(glm::degrees(camera.pitch)));
	ImGui::Text("Right mouse button to look, WASD, Q and E to move, wheel for %.0f m/s", double(speed));
	ImGui::SliderFloat("Fog", &environment.fog_density, 0.0f, 0.01f, "%.4f");
	if (!ImGui::CollapsingHeader("Levels")) return;
	if (ImGui::BeginListBox("##levels", list_size))
	{
		for (std::size_t i = 0; i < names.size(); i++)
		{
			if (ImGui::Selectable(names[i].c_str(), i == current_name)) next_name = i;
		}
		ImGui::EndListBox();
	}
}
} // namespace app
