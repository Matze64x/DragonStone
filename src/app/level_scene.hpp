#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <string_view>
#include <vector>

#include "app/particle_scene.hpp"
#include "formats/character_catalog.hpp"
#include "formats/game_files.hpp"
#include "model/texture_cache.hpp"
#include "render/renderer.hpp"
#include "world/level.hpp"
#include "world/lighting.hpp"

namespace app
{
// A level as it is drawn and walked through. There is only one at a time, as it uses all models of the renderer.
class LevelScene
{
public:
	LevelScene(const formats::GameFiles& files, render::Renderer& renderer);

	// Replaces the level. The light is a part of its name; the usual one if it is empty or there is none. Returns what is wrong if the level can't
	// be used at all.
	std::optional<std::string> load(world::Episode episode, const std::string& directory, const std::string& lighting_name);
	// The two halves of it: get_level() is there after the first one, everything to look at after the second one.
	std::optional<std::string> read(world::Episode episode, const std::string& directory);
	void show(const std::string& lighting_name);
	void load_lighting(std::size_t index);
	// Shows only a part of the scenery and items. The first function gets names in lower case, the second one tells where an item is, if it is anywhere.
	void filter(const std::function<bool(const std::string&)>& is_scenery_visible, const std::function<std::optional<glm::mat4>(const world::Item&)>& place_item);

	const world::Level& get_level() const { return level; }
	const std::vector<std::string>& get_lighting_names() const { return lighting_names; }
	std::size_t get_current_lighting() const { return current_lighting; }
	// The eye gets used to the light around a place, within some seconds or at once.
	void adapt_exposure(glm::vec3 position, std::optional<float> seconds);
	render::Environment& get_environment() { return environment; }
	const formats::CharacterCatalog& get_catalog() const { return catalog; }
	model::TextureCache& get_textures() { return textures; }
	// everything that is there, with the grass around the camera; valid until the next call or the next level
	std::vector<render::ModelInstance>& collect_instances(glm::vec3 camera_position, std::optional<std::size_t> highlighted_item = std::nullopt);

	// Turns the weapon of a building, in radians: to the left, and up. Once per frame as well, as filter() turns it back.
	void turn_weapon(std::size_t item, float turn, float pitch);

	// These as well: shows an animation of an item after so many seconds, or at its end; and an item that is on its way.
	void animate_item(std::size_t item, const std::string& name, float seconds);
	void move_item(std::size_t item, const glm::mat4& transform);

	// Asks for each lamp with a name whether the story has switched it on or off.
	std::span<const render::Lamp> get_lamps() const { return lamps; }
	void switch_lamps(const std::function<std::optional<bool>(const std::string&)>& is_on);

	// Lets fires burn. Once per frame, after collect_instances().
	void update_particles(glm::vec3 camera_position, float seconds) { particles.update(std::span(instances).first(lasting_count), camera_position, seconds); }
	std::span<const render::ParticleBatch> get_particles() const { return particles.get_batches(); }

private:
	const formats::GameFiles& files;
	render::Renderer& renderer;
	ParticleScene particles;
	formats::CharacterCatalog catalog;
	model::TextureCache textures;
	world::Level level;
	std::vector<std::string> lighting_names;
	std::size_t current_lighting = 0;
	render::Environment environment;
	// all of them, and those that are on
	std::vector<world::Lamp> all_lamps;
	std::vector<render::Lamp> lamps;
	// by model of the level
	std::vector<uint32_t> models;
	std::vector<std::vector<glm::mat4>> node_places;
	// Of those whose materials change, one for each mesh; the others have none. All of a kind look the same.
	std::vector<std::vector<model::MaterialState>> material_states;
	// those that are always there come first
	std::vector<render::ModelInstance> instances;
	std::size_t lasting_count = 0;
	// among them, by item of the level
	std::vector<std::optional<std::size_t>> item_instances;
	// of those that turn, by item
	std::unordered_map<std::size_t, std::vector<glm::mat4>> turned_nodes;
	// a model that moves all the time
	struct Movement
	{
		std::size_t model = 0;
		// with the nodes of their tracks
		std::vector<std::pair<const model::Animation*, std::vector<std::optional<uint32_t>>>> animations;
	};
	std::vector<Movement> movements;
};
} // namespace app
