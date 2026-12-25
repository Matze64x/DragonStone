#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

#include "formats/game_files.hpp"
#include "model/model.hpp"
#include "model/texture_cache.hpp"

namespace world
{
struct Lamp
{
	// for the story, which switches some of them; in lower case
	std::string name;
	bool is_on = true;
	glm::vec3 position{0.0f};
	glm::vec3 color{0.0f};
	// in meters: full light up to the first one, none from the second one on
	float inner_radius = 0.0f;
	float outer_radius = 0.0f;
};

// the color of one that the story adds, as bright as the others of the original
glm::vec3 make_lamp_color(glm::vec3 color, float strength);

// The light and the air of a level at a time of the day. All colors are linear.
struct Lighting
{
	// towards the sun or moon, of length 1
	glm::vec3 sun_direction{0.0f, 0.0f, 1.0f};
	// black if there is none
	glm::vec3 sun_color{0.0f};
	// what comes from above and from below
	glm::vec3 sky_light{0.0f};
	glm::vec3 ground_light{0.0f};
	glm::vec3 fog_color{0.0f};
	// how much of the light is lost per meter
	float fog_density = 0.0f;
	// a panorama of what is above the horizon
	std::optional<model::Texture> sky;
	// in turns
	float sky_rotation = 0.0f;
	std::vector<Lamp> lamps;
};

// the names of those that a level has, such as "Day" and "Night"; empty for some levels
std::vector<std::string> find_lightings(const formats::GameFiles& files, std::string_view level_directory);
// throws a FormatError if its files aren't valid
Lighting load_lighting(const formats::GameFiles& files, std::string_view level_directory, std::string_view name, model::TextureCache& textures);
} // namespace world
