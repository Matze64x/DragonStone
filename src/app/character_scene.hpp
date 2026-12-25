#pragma once

#include <memory>
#include <span>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "app/character_view.hpp"
#include "app/dialog_gestures.hpp"
#include "model/character_library.hpp"
#include "render/renderer.hpp"
#include "sim/characters.hpp"
#include "world/characters.hpp"

namespace app
{
// How the characters of a level look that no player controls.
class CharacterScene
{
public:
	// they have to outlive it
	CharacterScene(model::CharacterLibrary& library, render::Renderer& renderer) : library(library), renderer(renderer) {}

	// for a new level, when the renderer has forgotten its models
	void clear();
	// Loads the models of all of them at once, so that the other functions find them: with their weapons, or only what get_animation_times() needs.
	void prepare(std::span<const world::Character> characters, bool has_weapons);
	// What the simulation needs to know about the animations of a model. Null if it can't be loaded.
	std::shared_ptr<const sim::AnimationTimes> get_animation_times(const std::string& model_file);
	// Before every tick of the simulation. Loads the models of new characters.
	void remember(const sim::Characters& characters);
	// after the ticks; part is how far it is from the last to the next one
	// Without those on the ground, if a dragon flies: they are too small for it, and it can't do anything to them.
	void update(const sim::Characters& characters, float part, float seconds, glm::vec3 camera_position, bool hides_ground, const std::unordered_map<std::size_t, DialogGestures::Talk>& talks);
	// What should be heard of a character since the last call. Empty for those that can't be seen.
	std::vector<CharacterView::Cue> take_cues(std::size_t character) { return character < shown.size() && shown[character].view ? shown[character].view->take_cues() : std::vector<CharacterView::Cue>(); }
	// valid until the next update
	void add_instances(std::vector<render::ModelInstance>& instances, std::optional<std::size_t> highlighted_character) const;

private:
	struct Shown
	{
		// none if its model can't be loaded
		std::optional<CharacterView> view;
		bool holds_weapons = false;
		glm::vec3 last_position{0.0f};
		float last_yaw = 0.0f;
		glm::vec3 position{0.0f};
		float yaw = 0.0f;
		bool is_visible = false;
	};

	model::CharacterLibrary& library;
	render::Renderer& renderer;
	std::vector<Shown> shown;
	std::unordered_map<const model::CharacterModel*, uint32_t> renderer_models;
	std::unordered_map<const model::AnimationSet*, std::shared_ptr<const sim::AnimationTimes>> animation_times;

	void add(const world::Character& character);
	// null if it can't be loaded, which is logged once
	std::shared_ptr<const model::CharacterModel> load(const std::string& model_file, const model::Outfit& weapons = {});
	void dress(Shown& character, const world::Character& source);
};
} // namespace app
