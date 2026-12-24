#include "app/effect_scene.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <numbers>
#include <string_view>
#include <utility>

#include <spdlog/spdlog.h>

#include "formats/text.hpp"

namespace app
{
namespace
{
// The pictures of the original's shield aren't among its files, so this one is a bubble like the barriers.
model::Model make_shield()
{
	constexpr std::string_view name = "shield";
	constexpr float radius = 6.0f;
	constexpr float middle_height = 2.2f;
	constexpr uint32_t row_count = 24;
	constexpr uint32_t column_count = 48;
	model::Mesh mesh{.name = std::string(name)};
	for (uint32_t row = 0; row <= row_count; row++)
	{
		for (uint32_t column = 0; column <= column_count; column++)
		{
			const float height = std::numbers::pi_v<float> * float(row) / float(row_count);
			const float turn = 2.0f * std::numbers::pi_v<float> * float(column) / float(column_count);
			const glm::vec3 normal(std::sin(height) * std::cos(turn), std::sin(height) * std::sin(turn), std::cos(height));
			mesh.vertices.push_back({.position = normal * radius + glm::vec3(0.0f, 0.0f, middle_height), .normal = normal});
		}
	}
	for (uint32_t row = 0; row < row_count; row++)
	{
		for (uint32_t column = 0; column < column_count; column++)
		{
			const uint32_t first = row * (column_count + 1) + column;
			const uint32_t below = first + column_count + 1;
			for (const uint32_t index : {first, below, first + 1, first + 1, below, below + 1}) mesh.indices.push_back(index);
		}
	}
	mesh.material.is_force_field = true;
	mesh.material.is_two_sided = true;
	mesh.material.emission = {0.25f, 0.6f, 1.0f};
	model::Model shield;
	shield.nodes.push_back({.name = std::string(name)});
	shield.meshes.push_back(std::move(mesh));
	return shield;
}
} // namespace

void EffectScene::clear()
{
	stop_all();
	kinds.clear();
}

void EffectScene::stop_all()
{
	playing.clear();
	lasting.clear();
}

const EffectScene::Kind* EffectScene::find_kind(const std::string& name)
{
	const world::EffectData::Kind* const known = data.find(name);
	if (!known) return nullptr;
	const auto [found, is_new] = kinds.try_emplace(known->model_file);
	if (!is_new) return found->second.get();
	try
	{
		auto kind = std::make_unique<Kind>();
		if (formats::normalize_path(known->model_file).contains("/dragonshield/")) kind->source.model = make_shield();
		else kind->source = model::load_model_alone(files, catalog, known->model_file, textures);
		kind->renderer_model = renderer.add_model(kind->source.model);
		kind->looks = find_particle_looks(renderer, kind->source.model);
		if (!kind->source.animations.empty()) kind->nodes = kind->source.animations.front().find_nodes(kind->source.model);
		kind->has_changes = std::ranges::any_of(kind->source.model.meshes, [](const model::Mesh& mesh) { return !mesh.material.is_constant(); });
		found->second = std::move(kind);
	}
	catch (const std::exception& e)
	{
		spdlog::warn("The effect {}: {}", name, e.what());
	}
	return found->second.get();
}

uint64_t EffectScene::begin(const std::string& name, const glm::mat4& transform, float max_seconds)
{
	const Kind* const kind = find_kind(name);
	if (!kind) return 0;
	Playing effect{.kind = kind, .transform = transform, .max_seconds = max_seconds, .poses = kind->source.model.get_poses(), .places = {}, .materials = {}, .clouds = {}, .sprites = std::vector<std::vector<model::ParticleSprite>>(kind->looks.size())};
	for (const ParticleLook& look : kind->looks) effect.clouds.emplace_back(*look.source, uint32_t(next_number * 31 + effect.clouds.size()));
	playing.emplace(next_number, std::move(effect));
	return next_number++;
}

bool EffectScene::move(uint64_t number, const glm::mat4& transform)
{
	const auto effect = playing.find(number);
	if (effect == playing.end()) return false;
	effect->second.transform = transform;
	return true;
}

void EffectScene::show(const std::string& key, const std::string& name, const glm::mat4& transform)
{
	auto found = lasting.find(key);
	if (found == lasting.end())
	{
		const uint64_t number = begin(name, transform);
		if (number == 0) return;
		playing.at(number).is_lasting = true;
		found = lasting.emplace(key, number).first;
	}
	Playing& effect = playing.at(found->second);
	effect.transform = transform;
	effect.is_wanted = true;
}

bool EffectScene::advance(Playing& effect, float seconds)
{
	const model::AnimatedModel& source = effect.kind->source;
	const model::Animation* const animation = source.animations.empty() ? nullptr : &source.animations.front();
	// without one, the particles tell nothing about the end
	constexpr float usual_duration = 2.0f;
	const float duration = std::min(animation && animation->get_duration() > 0.0f ? animation->get_duration() : usual_duration, effect.max_seconds);
	effect.seconds += seconds;
	if (!effect.is_ending && (effect.is_lasting ? !effect.is_wanted : effect.seconds >= duration))
	{
		effect.is_ending = true;
		for (model::ParticleCloud& cloud : effect.clouds) cloud.stop();
	}
	const bool is_repeated = effect.is_lasting && (!animation || animation->is_repeated());
	// only its meshes stay as they are at the end
	if (!is_repeated && effect.seconds >= duration)
	{
		for (model::ParticleCloud& cloud : effect.clouds) cloud.stop();
	}
	// what repeats itself would begin again there
	const float shown_seconds = is_repeated ? effect.seconds : std::min(effect.seconds, duration * 0.999f);
	if (animation) animation->apply(shown_seconds, effect.kind->nodes, effect.poses);
	effect.places = source.model.place_nodes(effect.poses);
	if (effect.kind->has_changes)
	{
		effect.materials.clear();
		for (const model::Mesh& mesh : source.model.meshes) effect.materials.push_back(model::get_state(mesh.material, shown_seconds));
	}
	bool has_particles = false;
	for (std::size_t i = 0; i < effect.clouds.size(); i++)
	{
		effect.clouds[i].update(effect.transform, effect.places, seconds);
		effect.sprites[i].clear();
		if (effect.is_close) effect.clouds[i].collect(effect.sprites[i]);
		has_particles = has_particles || !effect.clouds[i].is_empty();
	}
	return !effect.is_ending || has_particles;
}

void EffectScene::update(glm::vec3 camera_position, float seconds)
{
	constexpr float max_distance = 150.0f;
	// a longer step would throw the particles around
	seconds = std::min(seconds, 0.1f);
	for (auto effect = playing.begin(); effect != playing.end();)
	{
		effect->second.is_close = glm::distance(glm::vec3(effect->second.transform[3]), camera_position) < max_distance;
		const bool goes_on = advance(effect->second, seconds);
		effect = goes_on ? std::next(effect) : playing.erase(effect);
	}
	std::erase_if(lasting, [&](const auto& entry)
	{
		const auto effect = playing.find(entry.second);
		if (effect == playing.end() || effect->second.is_ending) return true;
		// it has to be wanted again in the next frame
		effect->second.is_wanted = false;
		return false;
	});
}

void EffectScene::add_instances(std::vector<render::ModelInstance>& instances) const
{
	for (const auto& [number, effect] : playing)
	{
		if (effect.is_close && !effect.is_ending && !effect.places.empty()) instances.push_back({.model = effect.kind->renderer_model, .transform = effect.transform, .nodes = effect.places, .materials = effect.materials, .casts_shadow = false});
	}
}

void EffectScene::add_batches(std::vector<render::ParticleBatch>& batches) const
{
	for (const auto& [number, effect] : playing)
	{
		for (std::size_t i = 0; i < effect.sprites.size(); i++)
		{
			const ParticleLook& look = effect.kind->looks[i];
			if (!effect.sprites[i].empty()) batches.push_back({.texture = look.texture, .blend = look.blend, .ignores_alpha = look.ignores_alpha, .sprites = effect.sprites[i]});
		}
	}
}
} // namespace app
