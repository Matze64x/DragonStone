#include "world/lighting.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <set>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
// The original's numbers are for its own way of drawing. These make the usual daylight as bright as a picture needs it.
constexpr float sun_strength = 3.5f;
constexpr float sky_strength = 6.0f;
constexpr float ground_strength = 2.0f;
constexpr float lamp_strength = 2.5f;
// Without a sky, there is more light from everywhere: in the original's own pictures of its rooms (the cube maps next to the levels), a wall next to a
// lamp is only about four times as bright as one in a corner.
constexpr float indoor_strength = 5.0f;
// It also calculates with the values for the display, by which its lights look less colorful than they would with linear ones.
constexpr float light_gamma = 1.2f;
constexpr float fog_depth_to_density = 0.005f;

struct Light
{
	glm::vec3 color{0.0f};
	glm::vec3 position{0.0f};
	bool is_on = true;
};

// the part that lamps and the sun have in common; none if it isn't a light for surfaces
std::optional<Light> read_light(const formats::XmlElement& parent)
{
	const std::optional<formats::XmlElement> light = parent.find_child("light");
	const std::optional<formats::XmlElement> source = light ? light->find_child("GBLight") : std::nullopt;
	if (!source || light->find_attribute("m_bSpecularOnly").value_or("0") == "1") return std::nullopt;
	Light result{.is_on = light->find_attribute("m_bActive").value_or("1") != "0"};
	if (const std::optional<formats::XmlElement> color = source->find_child("diffuse_color")) result.color = read_color(*color, light_gamma) * parse_float(source->find_attribute("dimmer").value_or("1"));
	if (const std::optional<formats::XmlElement> position = source->find_child("translate")) result.position = read_vector(*position);
	return result;
}

void read_sun(const formats::XmlElement& sun, Lighting& lighting)
{
	const std::optional<formats::XmlElement> source = sun.find_child("dir_light");
	const std::optional<Light> light = source ? read_light(*source) : std::nullopt;
	if (!light || !light->is_on) return;
	const float height = -parse_float(get_attribute(*source, "angle_y"));
	const float direction = parse_float(get_attribute(*source, "angle_z"));
	lighting.sun_direction = {std::cos(height) * std::cos(direction), std::cos(height) * std::sin(direction), std::sin(height)};
	lighting.sun_color = light->color * sun_strength;
}

// lights are wrapped into elements for pointers, some of them several times
void collect_lamps(const formats::XmlElement& parent, std::vector<Lamp>& lamps, int depth)
{
	constexpr int max_depth = 8;
	if (depth > max_depth) return;
	for (const formats::XmlElement child : parent.get_children())
	{
		if (!child.has_name("point_light"))
		{
			collect_lamps(child, lamps, depth + 1);
			continue;
		}
		const std::optional<Light> light = read_light(child);
		if (!light) continue;
		const float outer_radius = parse_float(get_attribute(child, "m_fMaxAttenuationRadius"));
		if (outer_radius > 0.0f) lamps.push_back({.name = formats::to_lower(child.find_attribute("Name").value_or("")), .is_on = light->is_on, .position = light->position, .color = light->color * lamp_strength, .inner_radius = std::clamp(parse_float(get_attribute(child, "m_fMinAttenuationRadius")), 0.0f, outer_radius), .outer_radius = outer_radius});
	}
}

void read_atmosphere(const formats::XmlElement& atmosphere, Lighting& lighting, model::TextureCache& textures)
{
	// the others are only for a part of the level
	if (const std::optional<formats::XmlElement> settings = atmosphere.find_child("atmosphere_settingscollection"))
	{
		float ambient_brightness = 0.4f;
		for (const formats::XmlElement setting : settings->get_children())
		{
			const std::string_view name = setting.find_attribute("Name").value_or("");
			const std::optional<formats::XmlElement> color = setting.find_child("Color");
			if (color && name == "SkyColor") lighting.sky_light = read_color(*color) * sky_strength;
			else if (color && name == "GroundColor") lighting.ground_light = read_color(*color) * ground_strength;
			else if (color && name == "CFColor") lighting.fog_color = read_color(*color);
			else if (name == "CFDepth") lighting.fog_density = std::max(parse_float(get_attribute(setting, "Value")), 0.0f) * fog_depth_to_density;
			else if (name == "AmbientBrightness") ambient_brightness = parse_float(get_attribute(setting, "Value"));
		}
		constexpr float usual_ambient_brightness = 0.4f;
		lighting.sky_light *= ambient_brightness / usual_ambient_brightness;
		lighting.ground_light *= ambient_brightness / usual_ambient_brightness;
	}
	const std::optional<formats::XmlElement> sky = atmosphere.find_child("skybox");
	if (!sky || sky->find_attribute("bEnabled").value_or("0") == "0")
	{
		lighting.sky_light *= indoor_strength;
		lighting.ground_light *= indoor_strength;
		return;
	}
	model::Texture texture{.name = model::TextureCache::to_file_name(sky->find_attribute("sSurfaceTexture").value_or("")), .pixels = nullptr, .repeats_v = false};
	texture.pixels = textures.load(texture.name);
	if (!texture.pixels) return;
	lighting.sky = std::move(texture);
	lighting.sky_rotation = parse_float(sky->find_attribute("fRotation").value_or("0")) / 360.0f;
}
} // namespace

glm::vec3 make_lamp_color(glm::vec3 color, float strength)
{
	return glm::pow(glm::max(color, glm::vec3(0.0f)), glm::vec3(light_gamma)) * std::max(strength, 0.0f) * lamp_strength;
}

std::vector<std::string> find_lightings(const formats::GameFiles& files, std::string_view level_directory)
{
	const std::string start = formats::to_lower(level_directory) + "/lights/";
	constexpr std::string_view ending = "/lights.xml";
	std::set<std::string> names;
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		const std::string name = formats::to_lower(entry.name);
		if (name.size() > start.size() + ending.size() && name.starts_with(start) && name.ends_with(ending)) names.insert(entry.name.substr(start.size(), entry.name.size() - start.size() - ending.size()));
	}
	return {names.begin(), names.end()};
}

Lighting load_lighting(const formats::GameFiles& files, std::string_view level_directory, std::string_view name, model::TextureCache& textures)
{
	Lighting lighting;
	const std::string directory = std::format("{}/Lights/{}/", level_directory, name);
	if (const std::optional<formats::XmlDocument> document = read_xml(files, directory + "lights.xml"))
	{
		if (const std::optional<formats::XmlElement> manager = document->get_root().find_child("light_manager"))
		{
			if (const std::optional<formats::XmlElement> sun = manager->find_child("Sun")) read_sun(*sun, lighting);
			if (const std::optional<formats::XmlElement> lamps = manager->find_child("Lights")) collect_lamps(*lamps, lighting.lamps, 0);
		}
	}
	if (const std::optional<formats::XmlDocument> document = read_xml(files, directory + "atmosphere.xml"))
	{
		if (const std::optional<formats::XmlElement> atmosphere = document->get_root().find_child("atmosphere")) read_atmosphere(*atmosphere, lighting, textures);
	}
	return lighting;
}
} // namespace world
