#include "app/level_scene.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <span>
#include <utility>

#include <spdlog/spdlog.h>

#include "formats/text.hpp"
#include "model/loader.hpp"
#include "profile/profile.hpp"
#include "world/lighting.hpp"
#include "world/buildings.hpp"

namespace app
{
namespace
{
constexpr float max_shadow_distance = 450.0f;

float get_brightness(glm::vec3 color)
{
	return glm::dot(color, glm::vec3(0.21f, 0.72f, 0.07f));
}

float get_open_air_light(const render::Environment& environment)
{
	return get_brightness(environment.sun_color * 0.5f + environment.sky_light + environment.ground_light * 0.5f);
}

// of the lamps around a place, as they light a wall there on average
float get_lamp_light(std::span<const render::Lamp> lamps, glm::vec3 position)
{
	// what one sees is around the place, not only at it
	constexpr float view_radius = 4.0f;
	float light = 0.0f;
	for (const render::Lamp& lamp : lamps)
	{
		const float distance = std::max(glm::distance(lamp.position, position) - view_radius, 0.0f);
		light += get_brightness(lamp.color) * (1.0f - glm::smoothstep(lamp.inner_radius, std::max(lamp.outer_radius, lamp.inner_radius + 0.01f), distance));
	}
	return light * 0.5f;
}

// The eye gets used to the dark, but not completely, so that a night is still darker than a day.
float find_exposure(float light, float min_light)
{
	constexpr float usual_light = 2.0f;
	return 0.75f * std::clamp(std::sqrt(usual_light / std::max(light, min_light)), 0.5f, 12.0f);
}
} // namespace

LevelScene::LevelScene(const formats::GameFiles& files, render::Renderer& renderer) : files(files), renderer(renderer), particles(renderer), catalog(model::load_character_catalog(files)), textures(files) {}

std::optional<std::string> LevelScene::load(world::Episode episode, const std::string& directory, const std::string& lighting_name)
{
	std::optional<std::string> error = read(episode, directory);
	show(lighting_name);
	return error;
}

std::optional<std::string> LevelScene::read(world::Episode episode, const std::string& directory)
{
	std::optional<std::string> error;
	instances.clear();
	lasting_count = 0;
	item_instances.clear();
	turned_nodes.clear();
	node_places.clear();
	movements.clear();
	material_states.clear();
	models.clear();
	particles.clear();
	level = {};
	renderer.clear_models();
	try
	{
		const profile::Scope scope("load: level");
		level = world::load_level(files, catalog, episode, directory, textures);
	}
	catch (const std::exception& e)
	{
		error = e.what();
		spdlog::error("{}: {}", directory, *error);
	}
	level.name = directory;
	for (const std::string& problem : level.problems) spdlog::warn("{}", problem);
	return error;
}

void LevelScene::show(const std::string& lighting_name)
{
	std::vector<const model::Model*> sources;
	for (const model::Model& model : level.models) sources.push_back(&model);
	{
		const profile::Scope scope("load: models to the GPU");
		models = renderer.add_models(sources);
	}
	for (std::size_t i = 0; i < models.size(); i++)
	{
		const model::Model& model = level.models[i];
		particles.add_model(models[i], model);
		node_places.push_back(model.place_nodes(model.get_poses()));
		material_states.emplace_back(std::ranges::all_of(model.meshes, [](const model::Mesh& mesh) { return mesh.material.is_constant(); }) ? 0 : model.meshes.size());
	}
	for (const auto& [number, animations] : level.movements)
	{
		Movement& movement = movements.emplace_back(Movement{.model = number, .animations = {}});
		for (const model::Animation& animation : animations) movement.animations.emplace_back(&animation, animation.find_nodes(level.models[number]));
	}
	filter([](const std::string&) { return true; }, [](const world::Item& item) { return std::optional(item.transform); });

	lighting_names = world::find_lightings(files, level.name);
	const auto find_lighting = [&](std::string_view part) { return std::size_t(std::ranges::find_if(lighting_names, [&](const std::string& candidate) { return formats::to_lower(candidate).contains(formats::to_lower(part)); }) - lighting_names.begin()); };
	std::size_t lighting = lighting_name.empty() ? lighting_names.size() : find_lighting(lighting_name);
	if (lighting == lighting_names.size()) lighting = find_lighting("day");
	load_lighting(lighting == lighting_names.size() ? 0 : lighting);
}

void LevelScene::filter(const std::function<bool(const std::string&)>& is_scenery_visible, const std::function<std::optional<glm::mat4>(const world::Item&)>& place_item)
{
	instances.clear();
	const auto add_instance = [&](std::size_t model, const glm::mat4& transform, float max_distance) { instances.push_back({.model = models[model], .transform = transform, .nodes = node_places[model], .materials = material_states[model], .max_distance = max_distance, .is_still = !level.movements.contains(model)}); };
	for (const world::Placement& placement : level.placements)
	{
		if (!placement.is_visible) continue;
		if (placement.name.empty() || is_scenery_visible(formats::to_lower(placement.name))) add_instance(placement.model, placement.transform, placement.max_distance);
	}
	item_instances.assign(level.items.size(), std::nullopt);
	for (std::size_t i = 0; i < level.items.size(); i++)
	{
		// doors have to be seen from afar, but not every spoon
		constexpr float item_distance = 60.0f;
		constexpr float door_distance = 250.0f;
		constexpr float building_distance = 1500.0f;
		const std::optional<glm::mat4> transform = level.item_models[i] ? place_item(level.items[i]) : std::nullopt;
		if (!transform) continue;
		item_instances[i] = instances.size();
		add_instance(*level.item_models[i], *transform, level.items[i].type == "Door" ? door_distance : level.items[i].type == world::building_type ? building_distance : item_distance);
	}
	lasting_count = instances.size();
}

void LevelScene::load_lighting(std::size_t index)
{
	current_lighting = index;
	const float seconds = environment.seconds;
	environment = {};
	environment.seconds = seconds;
	all_lamps.clear();
	std::optional<model::Texture> sky;
	if (index < lighting_names.size())
	{
		try
		{
			const world::Lighting source = world::load_lighting(files, level.name, lighting_names[index], textures);
			environment.sun_direction = source.sun_direction;
			environment.sun_color = source.sun_color;
			environment.sky_light = source.sky_light;
			environment.ground_light = source.ground_light;
			environment.horizon_color = source.fog_color;
			environment.zenith_color = source.fog_color * 0.6f;
			environment.fog_density = source.fog_density;
			environment.sky_rotation = source.sky_rotation;
			sky = source.sky;
			all_lamps = source.lamps;
		}
		catch (const std::exception& e)
		{
			spdlog::error("The light {} can't be used: {}", lighting_names[index], e.what());
		}
	}
	renderer.set_sky(sky);
	switch_lamps([](const std::string&) { return std::optional<bool>(); });
	environment.shadow_distance = max_shadow_distance;
	// where there are lamps, they are what one sees by
	environment.exposure = find_exposure(get_open_air_light(environment), lamps.empty() ? 0.01f : 0.9f);
}

void LevelScene::adapt_exposure(glm::vec3 position, std::optional<float> seconds)
{
	constexpr float speed = 1.5f;
	if (lamps.empty()) return;
	const float exposure = find_exposure(get_open_air_light(environment) + get_lamp_light(lamps, position), 0.15f);
	environment.exposure = seconds ? glm::mix(exposure, environment.exposure, std::exp(-*seconds * speed)) : exposure;
}

std::vector<render::ModelInstance>& LevelScene::collect_instances(glm::vec3 camera_position, std::optional<std::size_t> highlighted_item)
{
	constexpr float max_distance = 75.0f;
	// from there on, it gets smaller instead of vanishing at once
	constexpr float fade_distance = 50.0f;
	instances.resize(lasting_count);
	for (std::size_t i = 0; i < material_states.size(); i++)
	{
		for (std::size_t j = 0; j < material_states[i].size(); j++) material_states[i][j] = model::get_state(level.models[i].meshes[j].material, environment.seconds);
	}
	for (const Movement& movement : movements)
	{
		const model::Model& model = level.models[movement.model];
		std::vector<model::Pose> poses = model.get_poses();
		for (const auto& [animation, nodes] : movement.animations) animation->apply(environment.seconds, nodes, poses);
		// the instances refer to these
		std::ranges::copy(model.place_nodes(poses), node_places[movement.model].begin());
	}
	for (std::size_t i = 0; i < item_instances.size(); i++)
	{
		if (item_instances[i]) instances[*item_instances[i]].highlight = highlighted_item == i ? 1.0f : 0.0f;
	}
	for (const world::GrassCell& cell : level.grass)
	{
		if (glm::distance(cell.center, camera_position) > max_distance + world::grass_cell_radius * 1.5f) continue;
		for (const world::Placement& plant : cell.placements)
		{
			const float distance = glm::distance(glm::vec3(plant.transform[3]), camera_position);
			if (distance >= max_distance) continue;
			glm::mat4 transform = plant.transform;
			const float size = std::min((max_distance - distance) / (max_distance - fade_distance), 1.0f);
			for (int i = 0; i < 3; i++) transform[i] *= size;
			instances.push_back({.model = models[plant.model], .transform = transform, .nodes = node_places[plant.model], .casts_shadow = false});
		}
	}
	return instances;
}

void LevelScene::turn_weapon(std::size_t item, float turn, float pitch)
{
	if (item >= item_instances.size() || !item_instances[item]) return;
	const model::Model& model = level.models[*level.item_models[item]];
	const std::optional<uint32_t> turning = model.find_node(world::turning_node);
	const std::optional<uint32_t> pitching = model.find_node(world::pitching_node);
	if (!turning) return;
	const std::vector<model::Pose> poses = model.get_poses();
	std::vector<glm::mat4>& places = turned_nodes[item];
	places.resize(model.nodes.size());
	// around the origin of the node, but along the axes of the model
	const auto rotate = [](glm::mat4& place, float angle, glm::vec3 axis)
	{
		const glm::vec4 origin = place[3];
		place = glm::rotate(glm::mat4(1.0f), angle, axis) * place;
		place[3] = origin;
	};
	for (std::size_t i = 0; i < model.nodes.size(); i++)
	{
		const glm::mat4 local = model::to_matrix(poses[i]);
		places[i] = model.nodes[i].parent ? places[*model.nodes[i].parent] * local : local;
		if (i == *turning) rotate(places[i], turn, glm::vec3(0.0f, 0.0f, 1.0f));
		if (pitching && i == *pitching) rotate(places[i], pitch, glm::vec3(std::cos(turn), std::sin(turn), 0.0f));
	}
	instances[*item_instances[item]].nodes = places;
	instances[*item_instances[item]].is_still = false;
}

void LevelScene::animate_item(std::size_t item, const std::string& name, float seconds)
{
	const model::Animation* const animation = level.find_animation(item, name);
	if (!animation || item >= item_instances.size() || !item_instances[item]) return;
	const model::Model& model = level.models[*level.item_models[item]];
	std::vector<model::Pose> poses = model.get_poses();
	animation->apply(animation->is_repeated() ? seconds : std::min(seconds, animation->get_duration() * 0.999f), animation->find_nodes(model), poses);
	std::vector<glm::mat4>& places = turned_nodes[item];
	places = model.place_nodes(poses);
	instances[*item_instances[item]].nodes = places;
	instances[*item_instances[item]].is_still = false;
}

void LevelScene::move_item(std::size_t item, const glm::mat4& transform)
{
	if (item >= item_instances.size() || !item_instances[item]) return;
	render::ModelInstance& instance = instances[*item_instances[item]];
	if (instance.transform == transform) return;
	instance.transform = transform;
	instance.is_still = false;
}

void LevelScene::switch_lamps(const std::function<std::optional<bool>(const std::string&)>& is_on)
{
	lamps.clear();
	for (const world::Lamp& lamp : all_lamps)
	{
		if (is_on(lamp.name).value_or(lamp.is_on)) lamps.push_back({.position = lamp.position, .color = lamp.color, .inner_radius = lamp.inner_radius, .outer_radius = lamp.outer_radius});
	}
	environment.lamps = lamps;
}
} // namespace app
