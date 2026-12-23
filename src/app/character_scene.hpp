#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "app/character_view.hpp"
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
	CharacterScene() = default;
	// loads the models; those that can't be loaded are logged and not shown
	CharacterScene(const std::vector<world::Character>& characters, model::CharacterLibrary& library, render::Renderer& renderer);

	// for each character, what the simulation needs to know
	std::vector<std::shared_ptr<const sim::AnimationTimes>> get_animation_times() const;
	// before every tick of the simulation
	void remember(const sim::Characters& characters);
	// after the ticks; part is how far it is from the last to the next one
	void update(const sim::Characters& characters, float part, float seconds, glm::vec3 camera_position);
	// valid until the next update
	void add_instances(std::vector<render::ModelInstance>& instances) const;

private:
	struct Shown
	{
		// none if its model can't be loaded
		std::optional<CharacterView> view;
		std::shared_ptr<const model::CharacterModel> model;
		glm::vec3 last_position{0.0f};
		float last_yaw = 0.0f;
		glm::vec3 position{0.0f};
		float yaw = 0.0f;
		bool is_visible = false;
	};

	std::vector<Shown> shown;
};
} // namespace app
