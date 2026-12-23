#include "app/model_viewer.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <string_view>

#include <imgui.h>
#include <spdlog/spdlog.h>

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

bool is_model(std::string_view lower_name)
{
	if (lower_name.ends_with(".cat") || lower_name.ends_with(".item")) return true;
	return lower_name.ends_with(".nif") && !lower_name.starts_with("win32/textures/");
}
} // namespace

ModelViewer::ModelViewer(const formats::GameFiles& files, render::Renderer& renderer, const std::string& model_name, const std::string& animation_name, std::optional<float> time) : files(files), renderer(renderer), catalog(model::load_character_catalog(files)), textures(files)
{
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		if (is_model(to_lower(entry.name))) names.push_back(entry.name);
	}
	std::ranges::sort(names);
	if (names.empty()) return;
	const auto matches = [&](const std::string& name) { return to_lower(name).contains(to_lower(model_name)); };
	// complete characters rather than their parts
	auto first = std::ranges::find_if(names, [&](const std::string& name) { return matches(name) && to_lower(name).ends_with(".cat"); });
	if (first == names.end()) first = std::ranges::find_if(names, matches);
	if (first == names.end()) spdlog::warn("The game has no model whose name contains \"{}\"", model_name);
	load(first == names.end() ? 0 : std::size_t(first - names.begin()));
	if (!animation_name.empty())
	{
		const auto found = std::ranges::find_if(current.animations, [&](const model::Animation& candidate) { return to_lower(candidate.get_name()).contains(to_lower(animation_name)); });
		if (found == current.animations.end()) spdlog::warn("The model has no animation whose name contains \"{}\"", animation_name);
		else select_animation(std::size_t(found - current.animations.begin()));
	}
	if (time)
	{
		this->time = *time;
		is_paused = true;
	}
	update_pose();
	frame_model();
}

void ModelViewer::load(std::size_t name)
{
	current_name = name;
	error.clear();
	current = {};
	try
	{
		current = model::load_model(files, catalog, names[name], textures);
	}
	catch (const std::exception& e)
	{
		error = e.what();
		spdlog::error("{}: {}", names[name], error);
	}
	renderer.clear_models();
	instances = {{.model = renderer.add_model(current.model)}};
	is_paused = false;
	select_animation(current.animations.empty() ? std::nullopt : std::optional<std::size_t>(0));
	frame_model();
}

void ModelViewer::select_animation(std::optional<std::size_t> index)
{
	animation = index;
	animated_nodes = animation ? current.animations[*animation].find_nodes(current.model) : std::vector<std::optional<uint32_t>>();
	time = 0.0f;
	update_pose();
}

void ModelViewer::update_pose()
{
	std::vector<model::Pose> poses = current.model.get_poses();
	if (animation) current.animations[*animation].apply(time, animated_nodes, poses);
	node_places = current.model.place_nodes(poses);
	for (render::ModelInstance& instance : instances) instance.nodes = node_places;
}

void ModelViewer::frame_model()
{
	const model::Bounds bounds = model::find_bounds(current.model, node_places);
	if (!bounds.is_empty()) camera.frame((bounds.min + bounds.max) / 2.0f, glm::length(bounds.max - bounds.min) / 2.0f);
}

void ModelViewer::update(const vkte::EventHandler& event_handler, float seconds)
{
	constexpr float radians_per_pixel = 0.008f;
	if (next_name) load(*next_name);
	next_name.reset();
	if (event_handler.is_key_down(vkte::Key::MouseLeft))
	{
		const vkte::MouseVector motion = event_handler.get_mouse_motion();
		camera.rotate(glm::vec2(-motion.x, motion.y) * radians_per_pixel);
	}
	camera.zoom(event_handler.get_mouse_wheel_motion().y);
	if (!is_paused) time += seconds;
	update_pose();
}

render::View ModelViewer::get_view(vk::Extent2D resolution) const
{
	return {.camera = {.view_projection = camera.get_view_projection(float(resolution.width) / float(resolution.height)), .position = camera.get_position()}, .environment = {}, .instances = instances};
}

void ModelViewer::draw_debug_ui()
{
	constexpr ImVec2 list_size(560.0f, 260.0f);
	if (names.empty()) return;
	ImGui::Text("%s", names[current_name].c_str());
	if (!error.empty()) ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", error.c_str());
	std::size_t triangle_count = 0;
	for (const model::Mesh& mesh : current.model.meshes) triangle_count += mesh.indices.size() / 3;
	ImGui::Text("%zu meshes, %zu triangles, %zu nodes", current.model.meshes.size(), triangle_count, current.model.nodes.size());
	if (ImGui::CollapsingHeader("Models"))
	{
		ImGui::InputText("Filter", filter.data(), filter.size());
		const std::string text = to_lower(filter.data());
		if (ImGui::BeginListBox("##models", list_size))
		{
			for (std::size_t i = 0; i < names.size(); i++)
			{
				if (!text.empty() && !to_lower(names[i]).contains(text)) continue;
				if (ImGui::Selectable(names[i].c_str(), i == current_name)) next_name = i;
			}
			ImGui::EndListBox();
		}
	}
	if (current.animations.empty() || !ImGui::CollapsingHeader("Animations")) return;
	if (ImGui::BeginListBox("##animations", list_size))
	{
		if (ImGui::Selectable("(none)", !animation)) select_animation(std::nullopt);
		for (std::size_t i = 0; i < current.animations.size(); i++)
		{
			ImGui::PushID(int(i));
			if (ImGui::Selectable(current.animations[i].get_name().c_str(), animation == i)) select_animation(i);
			ImGui::PopID();
		}
		ImGui::EndListBox();
	}
	if (!animation) return;
	const float duration = current.animations[*animation].get_duration();
	ImGui::Checkbox("Pause", &is_paused);
	float position = duration > 0.0f ? std::fmod(time, duration) : 0.0f;
	if (ImGui::SliderFloat("Time", &position, 0.0f, duration)) time = position;
}
} // namespace app
