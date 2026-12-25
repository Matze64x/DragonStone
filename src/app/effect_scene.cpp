#include "app/effect_scene.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <initializer_list>
#include <numbers>
#include <string_view>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

#include "app/own_effects.hpp"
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

void EffectScene::set_original(bool is_original)
{
	if (shows_original != is_original) stop_all();
	shows_original = is_original;
}

void EffectScene::stop_all()
{
	playing.clear();
	lasting.clear();
}

std::optional<EffectScene::Light> EffectScene::find_light(const std::string& file)
{
	const std::string name = formats::to_lower(file);
	const auto has = [&](std::initializer_list<std::string_view> words) { return std::ranges::any_of(words, [&](std::string_view word) { return name.contains(word); }); };
	// what is only matter, or shown by the thing that it belongs to
	if (has({"blood", "bleed", "water", "dust", "destruct", "debris", "loot", "waypoint", "arrow_a", "scenery"})) return std::nullopt;
	Light light;
	if (has({"poison", "green", "acid"})) light.color = {0.3f, 1.0f, 0.12f};
	else if (has({"fire", "burn", "explo", "flame", "meteor", "splitting"})) light.color = {1.0f, 0.42f, 0.1f};
	else if (has({"heal", "levelup", "level_up", "bless"})) light.color = {0.7f, 1.0f, 0.5f};
	else if (has({"stun", "lightning", "magicmissile", "magic_missile", "magicblast", "magic_blast", "manashield", "shock"})) light.color = {0.25f, 0.5f, 1.0f};
	else if (has({"summon", "curse", "fear", "charm", "undead", "ghost", "damned", "purple", "blind", "polymorph"})) light.color = {0.6f, 0.22f, 1.0f};
	else return std::nullopt;
	light.is_flash = has({"impact", "explo", "cast", "_start", "hit"});
	light.radius = has({"heavy", "explo", "zeppelin"}) ? 16.0f : has({"impact"}) ? 11.0f : 7.5f;
	return light;
}

void EffectScene::add_lamps(std::vector<render::Lamp>& lamps, float brightness) const
{
	constexpr float strength = 1.6f;
	constexpr float flash_seconds = 0.7f;
	constexpr float height = 0.6f;
	for (const auto& [number, effect] : playing)
	{
		if (!effect.kind->light || !effect.is_close) continue;
		float part = 1.0f;
		if (effect.kind->light->is_flash) part = std::max(1.0f - effect.seconds / flash_seconds, 0.0f);
		// as uneven as a flame
		else part = effect.is_ending ? 0.0f : std::min(effect.seconds * 5.0f, 1.0f) * (0.85f + 0.1f * std::sin(effect.seconds * 23.0f + float(number)) + 0.05f * std::sin(effect.seconds * 41.0f));
		if (part <= 0.0f) continue;
		lamps.push_back({.position = glm::vec3(effect.transform[3]) + glm::vec3(0.0f, 0.0f, height), .color = effect.kind->light->color * brightness * strength * part, .inner_radius = effect.kind->light->radius * 0.1f, .outer_radius = effect.kind->light->radius});
	}
}

const EffectScene::Kind* EffectScene::find_kind(const std::string& name)
{
	// some are only models
	const world::EffectData::Kind* const known = name.ends_with(".item") ? nullptr : data.find(name);
	if (!known && !name.ends_with(".item")) return nullptr;
	const std::string& file = known ? known->model_file : name;
	const auto [found, is_new] = kinds.try_emplace({file, shows_original});
	if (!is_new) return found->second.get();
	try
	{
		auto kind = std::make_unique<Kind>();
		if (formats::normalize_path(file).contains("/dragonshield/")) kind->source.model = make_shield();
		else kind->source = model::load_model_alone(files, catalog, file, textures);
		// they also have one for the time before
		std::ranges::stable_partition(kind->source.animations, [](const model::Animation& animation) { return formats::to_lower(animation.get_name()) == "destruct"; });
		if (!shows_original) improve_effect(file, kind->source.model);
		kind->renderer_model = renderer.add_model(kind->source.model);
		kind->light = find_light(file);
		kind->is_dust = formats::to_lower(file).ends_with("particlesdestruct.item");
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

void EffectScene::burst(const std::string& file, const glm::mat4& transform, float ground)
{
	const uint64_t number = begin(file, transform);
	if (number == 0) return;
	Playing& effect = playing.at(number);
	effect.ground = ground;
	effect.places = effect.kind->source.model.place_nodes(effect.poses);
	const std::vector<model::Node>& nodes = effect.kind->source.model.nodes;
	glm::vec3 middle(0.0f);
	for (uint32_t i = 0; i < nodes.size(); i++)
	{
		if (!formats::to_lower(nodes[i].name).starts_with("destruct_bone")) continue;
		effect.pieces.push_back({.node = i, .start = effect.places[i], .position = glm::vec3(transform * effect.places[i][3])});
		middle += effect.pieces.back().position;
	}
	if (effect.pieces.empty()) return;
	middle /= float(effect.pieces.size());
	// a number between 0 and 1 that looks random, but is the same each time
	const auto get_chance = [&](std::size_t piece, uint32_t kind) { const float value = std::sin(float(number % 1000) * 12.9898f + float(piece) * 78.233f + float(kind) * 37.719f) * 43758.547f; return value - std::floor(value); };
	for (std::size_t i = 0; i < effect.pieces.size(); i++)
	{
		Piece& piece = effect.pieces[i];
		const float angle = get_chance(i, 0) * 2.0f * std::numbers::pi_v<float>;
		const glm::vec3 away = piece.position - middle;
		piece.velocity = (glm::length(away) > 0.01f ? glm::normalize(away) : glm::vec3(0.0f)) * 1.8f + glm::vec3(std::cos(angle), std::sin(angle), 0.0f) * 0.9f + glm::vec3(0.0f, 0.0f, 1.5f + get_chance(i, 1) * 2.0f);
		piece.axis = glm::normalize(glm::vec3(std::sin(angle), -std::cos(angle), get_chance(i, 2) - 0.5f));
		piece.turn_speed = 3.0f + get_chance(i, 3) * 6.0f;
	}
}

bool EffectScene::advance_pieces(Playing& effect, float seconds)
{
	constexpr float gravity = 9.81f;
	constexpr float thickness = 0.06f;
	constexpr float duration = 6.0f;
	// then they sink away
	constexpr float vanishing_seconds = 1.0f;
	effect.seconds += seconds;
	const glm::mat4 into_effect = glm::inverse(effect.transform);
	const float sunk = std::max(effect.seconds - duration + vanishing_seconds, 0.0f) / vanishing_seconds * 0.4f;
	for (Piece& piece : effect.pieces)
	{
		piece.velocity.z -= gravity * seconds;
		piece.position += piece.velocity * seconds;
		piece.turn += piece.turn_speed * seconds;
		if (piece.position.z < effect.ground + thickness)
		{
			piece.position.z = effect.ground + thickness;
			piece.velocity = glm::vec3(piece.velocity.x * 0.5f, piece.velocity.y * 0.5f, piece.velocity.z < -1.0f ? piece.velocity.z * -0.3f : 0.0f);
			piece.turn_speed *= piece.velocity.z > 0.0f ? 0.5f : 0.0f;
		}
		const glm::vec3 origin(effect.transform * piece.start[3]);
		const glm::mat4 turned = glm::translate(glm::mat4(1.0f), piece.position - glm::vec3(0.0f, 0.0f, sunk)) * glm::rotate(glm::mat4(1.0f), piece.turn, piece.axis) * glm::translate(glm::mat4(1.0f), -origin);
		effect.places[piece.node] = into_effect * turned * effect.transform * piece.start;
	}
	return effect.seconds < duration;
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
		// dust doesn't shine, although nothing lights particles
		constexpr float dust_brightness = 0.3f;
		for (model::ParticleSprite& sprite : effect.sprites[i])
		{
			if (effect.kind->is_dust) sprite.color = glm::vec4(glm::vec3(sprite.color) * dust_brightness, sprite.color.a);
		}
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
		const bool goes_on = effect->second.pieces.empty() ? advance(effect->second, seconds) : advance_pieces(effect->second, seconds);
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
