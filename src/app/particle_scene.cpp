#include "app/particle_scene.hpp"

#include <algorithm>

namespace app
{
void ParticleScene::clear()
{
	sources.clear();
	places.clear();
	batches.clear();
}

void ParticleScene::add_model(uint32_t number, const model::Model& model)
{
	std::vector<Source> all;
	for (const model::ParticleSystem& system : model.particles)
	{
		if (!system.material.color) continue;
		all.push_back({.source = &system.source, .texture = renderer.add_particle_texture(*system.material.color), .is_additive = system.material.blend == model::Material::Blend::Additive, .ignores_alpha = system.material.ignores_alpha});
	}
	if (!all.empty()) sources.emplace(number, std::move(all));
}

void ParticleScene::update(std::span<const render::ModelInstance> instances, glm::vec3 camera_position, float seconds)
{
	constexpr float max_distance = 120.0f;
	// how long something has burned when one sees it for the first time
	constexpr float past_seconds = 3.0f;
	constexpr int past_steps = 45;
	// a longer step would throw them around
	seconds = std::min(seconds, 0.1f);
	batches.clear();
	std::size_t used = 0;
	for (auto& [key, place] : places) place.is_present = false;
	if (sources.empty()) return;
	for (const render::ModelInstance& instance : instances)
	{
		const auto found = sources.find(instance.model);
		if (found == sources.end()) continue;
		const glm::vec3 position(instance.transform[3]);
		if (glm::distance(position, camera_position) > std::min(instance.max_distance, max_distance)) continue;
		const auto [entry, is_new] = places.try_emplace(Key{instance.model, position.x, position.y, position.z});
		Place& place = entry->second;
		// two things at the same place
		if (place.is_present) continue;
		place.is_present = true;
		if (is_new)
		{
			for (const Source& source : found->second) place.clouds.emplace_back(*source.source, next_seed++);
			for (int i = 0; i < past_steps; i++)
			{
				for (model::ParticleCloud& cloud : place.clouds) cloud.update(instance.transform, instance.nodes, past_seconds / float(past_steps));
			}
		}
		for (std::size_t i = 0; i < place.clouds.size(); i++)
		{
			place.clouds[i].update(instance.transform, instance.nodes, seconds);
			if (used == sprites.size()) sprites.emplace_back();
			sprites[used].clear();
			place.clouds[i].collect(sprites[used]);
			if (sprites[used].empty()) continue;
			batches.push_back({.texture = found->second[i].texture, .is_additive = found->second[i].is_additive, .ignores_alpha = found->second[i].ignores_alpha, .sprites = {}});
			used++;
		}
	}
	// only now, as the lists don't move anymore
	for (std::size_t i = 0; i < batches.size(); i++) batches[i].sprites = sprites[i];
	std::erase_if(places, [](const auto& entry) { return !entry.second.is_present; });
}
} // namespace app
