#include "app/level_viewer.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>
#include <spdlog/spdlog.h>

#include "formats/text.hpp"

namespace app
{
namespace
{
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

LevelViewer::LevelViewer(const formats::GameFiles& files, LevelScene& scene, render::Renderer& renderer, const Start& start) : scene(scene), renderer(renderer), names(world::find_levels(files)), effects(start.effects), has_fixed_steps(start.has_fixed_steps)
{
	for (std::string_view rest = start.effect_names; !rest.empty();)
	{
		const std::size_t end = std::min(rest.find(','), rest.size());
		effect_names.emplace_back(rest.substr(0, end));
		rest.remove_prefix(std::min(end + 1, rest.size()));
	}
	if (names.empty()) return;
	const auto found = std::ranges::find_if(names, [&](const std::string& name) { return formats::to_lower(name).contains(formats::to_lower(start.level_name)); });
	if (found == names.end()) spdlog::warn("The game has no level whose name contains \"{}\"", start.level_name);
	load(found == names.end() ? 0 : std::size_t(found - names.begin()), start.lighting_name);
	if (start.position) camera.position = {(*start.position)[0], (*start.position)[1], (*start.position)[2]};
	if (start.direction)
	{
		camera.yaw = camera.pitch = 0.0f;
		camera.turn(glm::radians(glm::vec2((*start.direction)[0], (*start.direction)[1])));
	}
}

void LevelViewer::load(std::size_t name, const std::string& lighting_name)
{
	constexpr float height_above_middle = 12.0f;
	current_name = name;
	if (effects) effects->clear();
	error = scene.load(world::get_episode(names[name]), names[name], lighting_name).value_or("");
	camera.position = find_middle(scene.get_level()) + glm::vec3(0.0f, 0.0f, height_above_middle);
}

void LevelViewer::update(const vkte::EventHandler& event_handler, float seconds)
{
	constexpr float radians_per_pixel = 0.003f;
	constexpr float fast_factor = 5.0f;
	constexpr float speed_per_step = 1.2f;
	if (next_name) load(*next_name, scene.get_lighting_names().empty() ? std::string() : scene.get_lighting_names()[scene.get_current_lighting()]);
	next_name.reset();
	if (next_lighting) scene.load_lighting(*next_lighting);
	next_lighting.reset();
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
	scene.get_environment().seconds += seconds;
	instances = scene.collect_instances(camera.position);
	scene.update_particles(camera.position, seconds);
	particles.assign(scene.get_particles().begin(), scene.get_particles().end());
	lamps.assign(scene.get_lamps().begin(), scene.get_lamps().end());
	show_effects(seconds);
	scene.get_environment().lamps = lamps;
}

void LevelViewer::show_effects(float seconds)
{
	constexpr float pause = 2.6f;
	constexpr float distance = 9.0f;
	constexpr float width = 4.5f;
	// how far what flies comes while it is shown
	constexpr float flight_length = 14.0f;
	constexpr float flight_seconds = 1.2f;
	if (!effects || effect_names.empty()) return;
	if (has_fixed_steps) seconds = 1.0f / 60.0f;
	const float last = std::floor(effect_seconds / pause);
	effect_seconds += seconds;
	const bool is_next = std::floor(effect_seconds / pause) != last || effect_seconds == seconds;
	const glm::vec3 forward(std::sin(camera.yaw) * std::cos(camera.pitch), std::cos(camera.yaw) * std::cos(camera.pitch), std::sin(camera.pitch));
	const glm::vec3 right(std::cos(camera.yaw), -std::sin(camera.yaw), 0.0f);
	for (std::size_t i = 0; i < effect_names.size(); i++)
	{
		const std::string name = formats::to_lower(effect_names[i]);
		const bool flies = name.contains("travel") || name.ends_with("_fly");
		const float lane = float(i) - float(effect_names.size() - 1) / 2.0f;
		glm::vec3 place = camera.position + forward * distance;
		if (flies)
		{
			const float part = std::fmod(effect_seconds, pause) / flight_seconds;
			place += right * (part - 0.5f) * flight_length - glm::vec3(0.0f, 0.0f, lane * 1.6f);
			if (part < 1.0f) effects->show(std::to_string(i), effect_names[i], glm::rotate(glm::translate(glm::mat4(1.0f), place), -camera.yaw - glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
		}
		else if (is_next) effects->begin(effect_names[i], glm::translate(glm::mat4(1.0f), place + right * lane * width));
	}
	effects->update(camera.position, seconds);
	effects->add_instances(instances);
	effects->add_batches(particles);
	effects->add_lamps(lamps, 1.0f / scene.get_environment().exposure);
}

render::View LevelViewer::get_view(vk::Extent2D resolution) const
{
	return {.camera = {.view_projection = camera.get_view_projection(float(resolution.width) / float(resolution.height)), .position = camera.position}, .environment = scene.get_environment(), .instances = instances, .particles = particles};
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
	render::Environment& environment = scene.get_environment();
	const std::vector<std::string>& lighting_names = scene.get_lighting_names();
	ImGui::SliderFloat("Fog", &environment.fog_density, 0.0f, 0.01f, "%.4f");
	ImGui::SliderFloat("Exposure", &environment.exposure, 0.1f, 10.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
	if (!lighting_names.empty() && ImGui::BeginCombo("Light", lighting_names[scene.get_current_lighting()].c_str()))
	{
		for (std::size_t i = 0; i < lighting_names.size(); i++)
		{
			if (ImGui::Selectable(lighting_names[i].c_str(), i == scene.get_current_lighting())) next_lighting = i;
		}
		ImGui::EndCombo();
	}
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
