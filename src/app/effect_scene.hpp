#pragma once

#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "app/particle_scene.hpp"
#include "formats/character_catalog.hpp"
#include "formats/game_files.hpp"
#include "model/loader.hpp"
#include "model/texture_cache.hpp"
#include "render/renderer.hpp"
#include "world/effects.hpp"

namespace app
{
// Plays effects: models that move, glow and make particles for a while, or as long as they are wanted.
class EffectScene
{
public:
	// they have to outlive it
	EffectScene(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, model::TextureCache& textures, render::Renderer& renderer) : files(files), catalog(catalog), textures(textures), renderer(renderer), data(world::load_effect_data(files)) {}

	// for a new level, when the renderer has forgotten its models
	void clear();
	// shows effects as they are in the original, without what this engine changes about them
	void set_original(bool is_original);
	bool is_original() const { return shows_original; }
	void stop_all();
	// Plays one once. The matrix leads from the effect into the world. Returns what move() needs, 0 if there is no such effect.
	uint64_t begin(const std::string& name, const glm::mat4& transform, float max_seconds = std::numeric_limits<float>::max());
	// Throws the pieces of a model around, until they lie on the ground and vanish after a while.
	void burst(const std::string& file, const glm::mat4& transform, float ground);
	// returns false if it is over
	bool move(uint64_t number, const glm::mat4& transform);
	// One that lasts as long as this is called in every frame. The key is different for all of them.
	void show(const std::string& key, const std::string& name, const glm::mat4& transform);
	// once per frame, after the others
	void update(glm::vec3 camera_position, float seconds);
	// valid until the next update
	void add_instances(std::vector<render::ModelInstance>& instances) const;
	void add_batches(std::vector<render::ParticleBatch>& batches) const;
	// What the effects light up. They were made for how they look on the screen, so they are as bright by day as by night: the brightness is that of white there.
	void add_lamps(std::vector<render::Lamp>& lamps, float brightness) const;

private:
	// what an effect lights up
	struct Light
	{
		glm::vec3 color{0.0f};
		float radius = 0.0f;
		// it flares up and is over soon
		bool is_flash = false;
	};
	struct Kind
	{
		std::optional<Light> light;
		model::AnimatedModel source;
		uint32_t renderer_model = 0;
		std::vector<ParticleLook> looks;
		// of the first animation
		std::vector<std::optional<uint32_t>> nodes;
		bool has_changes = false;
		bool is_dust = false;
	};
	// a part of something that has burst, in the world
	struct Piece
	{
		uint32_t node = 0;
		glm::mat4 start{1.0f};
		glm::vec3 position{0.0f};
		glm::vec3 velocity{0.0f};
		glm::vec3 axis{0.0f, 0.0f, 1.0f};
		float turn = 0.0f;
		float turn_speed = 0.0f;
	};
	struct Playing
	{
		const Kind* kind = nullptr;
		glm::mat4 transform{1.0f};
		float seconds = 0.0f;
		// it may end earlier than its animation
		float max_seconds = std::numeric_limits<float>::max();
		bool is_lasting = false;
		// of a lasting one: whether it is still wanted
		bool is_wanted = true;
		bool is_ending = false;
		bool is_close = false;
		std::vector<model::Pose> poses;
		std::vector<glm::mat4> places;
		std::vector<model::MaterialState> materials;
		std::vector<model::ParticleCloud> clouds;
		std::vector<std::vector<model::ParticleSprite>> sprites;
		std::vector<Piece> pieces;
		float ground = 0.0f;
	};

	const formats::GameFiles& files;
	const formats::CharacterCatalog& catalog;
	model::TextureCache& textures;
	render::Renderer& renderer;
	world::EffectData data;
	bool shows_original = false;
	// by file, and whether it is as in the original; null if it can't be loaded
	std::map<std::pair<std::string, bool>, std::unique_ptr<Kind>> kinds;
	std::map<uint64_t, Playing> playing;
	std::map<std::string, uint64_t> lasting;
	uint64_t next_number = 1;

	static std::optional<Light> find_light(const std::string& file);
	const Kind* find_kind(const std::string& name);
	// returns false if it is over
	static bool advance(Playing& effect, float seconds);
	static bool advance_pieces(Playing& effect, float seconds);
};
} // namespace app
