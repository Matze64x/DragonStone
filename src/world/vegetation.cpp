#include "world/vegetation.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <exception>
#include <format>
#include <map>
#include <numbers>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include "formats/error.hpp"
#include "formats/nif.hpp"
#include "formats/spt.hpp"
#include "model/loader.hpp"
#include "world/tree_builder.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
// a square of the ground with its own map of what grows there
constexpr int cell_size = 32;
constexpr std::size_t cell_byte_size = std::size_t(cell_size) * cell_size * 4;

float get_random(std::mt19937& random, float min, float max)
{
	return min + (max - min) * float(random() & 0xffffff) / float(0xffffff);
}

// calls the function for all elements with the name, however deep they are
template<class Function>
void visit(const formats::XmlElement& element, std::string_view name, const Function& function)
{
	for (const formats::XmlElement child : element.get_children())
	{
		if (child.has_name(name)) function(child);
		else visit(child, name, function);
	}
}

struct TreeKind
{
	std::string file;
	float size = 0.0f;
	float size_variation = 0.0f;
};

std::unordered_map<std::string, TreeKind> read_tree_kinds(const formats::GameFiles& files)
{
	std::unordered_map<std::string, TreeKind> kinds;
	const std::optional<formats::XmlDocument> document = read_xml(files, "forest-settings.xml");
	if (!document) return kinds;
	visit(document->get_root(), "ForestData", [&](const formats::XmlElement& forest)
	{
		const std::string directory(forest.find_attribute("basepath").value_or(""));
		visit(forest, "CTreeModel", [&](const formats::XmlElement& tree)
		{
			const std::string file = directory + std::string(get_attribute(tree, "model"));
			if (files.find(file)) kinds.try_emplace(std::string(get_attribute(tree, "name")), TreeKind{.file = file, .size = parse_float(get_attribute(tree, "size")), .size_variation = parse_float(tree.find_attribute("treesizevariation").value_or("0"))});
		});
	});
	return kinds;
}

// a kind of plant, and how many of them are in a cell that is full of the template
struct GrassEntry
{
	// among the models of the level; none for a gap
	std::optional<std::size_t> model;
	float scale = 1.0f;
	uint32_t count = 0;
};

struct GrassTemplate
{
	std::vector<GrassEntry> entries;
	uint32_t count = 0;
	float min_size = 1.0f;
	float max_size = 1.0f;
};

// the models of all plants, by name; they are together in one file
std::unordered_map<std::string, std::size_t> add_plants(const formats::GameFiles& files, model::TextureCache& textures, Level& level)
{
	std::unordered_map<std::string, std::size_t> plants;
	const std::string name = level.name + "/Vegetation.nif";
	const formats::GameFiles::Entry* const entry = files.find(name);
	if (!entry) return plants;
	const formats::NifFile file = formats::read_nif(files.read(*entry));
	for (const uint32_t root : file.roots)
	{
		const formats::NifNode* const node = file.find<formats::NifNode>(root);
		if (!node) continue;
		for (const uint32_t child : node->children)
		{
			const formats::NifNode* const plant = file.find<formats::NifNode>(child);
			if (!plant) continue;
			model::Model model = model::build_model(file, child, name, textures);
			for (model::Mesh& mesh : model.meshes)
			{
				mesh.material.is_two_sided = true;
				// the materials don't tell that their textures have holes
				mesh.material.blend = model::Material::Blend::None;
				mesh.material.alpha_threshold = 0.35f;
				// grass looks best with the light of the ground it stands on, unlike stones
				const std::optional<model::Texture>& color = mesh.material.color;
				if (color && color->pixels->format != formats::NifPixels::Format::Bc1)
				{
					mesh.material.has_soft_normals = true;
					for (model::Vertex& vertex : mesh.vertices)
					{
						vertex.normal = glm::vec3(0.0f, 0.0f, 1.0f);
						// these are for how the wind moves it
						vertex.color = glm::vec4(1.0f);
					}
				}
				mesh.material.specular_color = glm::vec3(0.0f);
				mesh.material.normal.reset();
			}
			level.models.push_back(std::move(model));
			plants.emplace(plant->name, level.models.size() - 1);
		}
	}
	return plants;
}

std::map<uint32_t, GrassTemplate> read_grass_templates(const formats::GameFiles& files, const std::unordered_map<std::string, std::size_t>& plants, const Level& level)
{
	std::map<uint32_t, GrassTemplate> templates;
	const std::optional<formats::XmlDocument> kind_document = read_xml(files, level.name + "/vegetationtemplatedata.xml");
	const std::optional<formats::XmlDocument> document = read_xml(files, level.name + "/vegetationtemplates.xml");
	if (!kind_document || !document) return templates;
	struct Kind
	{
		std::size_t model = 0;
		float scale = 1.0f;
	};
	std::unordered_map<std::string_view, Kind> kinds;
	visit(kind_document->get_root(), "TemplateData", [&](const formats::XmlElement& kind)
	{
		const auto plant = plants.find(std::string(kind.find_attribute("sNifFile").value_or("")));
		if (plant != plants.end()) kinds.emplace(get_attribute(kind, "sName"), Kind{.model = plant->second, .scale = parse_float(kind.find_attribute("fScale").value_or("1"))});
	});
	visit(document->get_root(), "Layer", [&](const formats::XmlElement& layer)
	{
		GrassTemplate result;
		visit(layer, "TemplateEntries", [&](const formats::XmlElement& entries)
		{
			result.min_size = parse_float(entries.find_attribute("MinSize").value_or("1"));
			result.max_size = parse_float(entries.find_attribute("MaxSize").value_or("1"));
			visit(entries, "TemplateEntry", [&](const formats::XmlElement& entry)
			{
				const auto kind = kinds.find(entry.find_attribute("sTemplateDataName").value_or(""));
				GrassEntry& added = result.entries.emplace_back(GrassEntry{.model = std::nullopt, .scale = 1.0f, .count = read_index(entry, "iInstanceCount")});
				if (kind != kinds.end())
				{
					added.model = kind->second.model;
					added.scale = kind->second.scale;
				}
				result.count += added.count;
			});
		});
		if (result.count > 0) templates.emplace(read_index(layer, "iLayer"), std::move(result));
	});
	return templates;
}

// of a name such as "VM_-12_8.tga"
std::optional<glm::ivec2> parse_cell(std::string_view name)
{
	glm::ivec2 cell(0);
	const char* const end = name.data() + name.size();
	const auto [x_end, x_error] = std::from_chars(name.data(), end, cell.x);
	if (x_error != std::errc() || x_end == end || *x_end != '_') return std::nullopt;
	const auto [y_end, y_error] = std::from_chars(x_end + 1, end, cell.y);
	if (y_error != std::errc()) return std::nullopt;
	return cell;
}

GrassCell build_cell(glm::ivec2 cell, std::span<const std::byte> pixels, const std::map<uint32_t, GrassTemplate>& templates)
{
	GrassCell result{.center = glm::vec3(glm::vec2(cell * cell_size), 0.0f), .placements = {}};
	const auto get_byte = [&](int x, int y, int channel) { return std::to_integer<uint32_t>(pixels[std::size_t((y * cell_size + x) * 4 + channel)]); };
	// the height of the ground, from -1000 to 1000 meters
	const auto get_height = [&](int x, int y) { return float(int16_t(get_byte(x, y, 0) << 8 | get_byte(x, y, 3))) * 1000.0f / 32768.0f; };
	std::mt19937 random(uint32_t(cell.x) * 73856093u ^ uint32_t(cell.y) * 19349663u);
	float height_sum = 0.0f;
	for (int y = 0; y < cell_size; y++)
	{
		for (int x = 0; x < cell_size; x++)
		{
			// always the same number of random numbers, so that a change at one place doesn't move all the others
			const glm::vec2 shift(get_random(random, 0.0f, 1.0f), get_random(random, 0.0f, 1.0f));
			const uint32_t choice = random();
			const float size = get_random(random, 0.0f, 1.0f);
			const float angle = get_random(random, 0.0f, 2.0f * std::numbers::pi_v<float>);
			const float presence = get_random(random, 0.0f, 255.0f);
			// how much grows there
			if (float(get_byte(x, y, 1)) <= presence) continue;
			// the number of the layer counts from the brightest value down
			constexpr float layer_step = 12.75f;
			constexpr uint32_t brightest_layer = 20;
			const auto grass = templates.find(brightest_layer - uint32_t(std::lround(float(get_byte(x, y, 2)) / layer_step)));
			if (grass == templates.end()) continue;
			uint32_t remaining = choice % grass->second.count;
			const auto entry = std::ranges::find_if(grass->second.entries, [&](const GrassEntry& candidate)
			{
				if (remaining < candidate.count) return true;
				remaining -= candidate.count;
				return false;
			});
			if (entry == grass->second.entries.end() || !entry->model) continue;
			// where the ground is known at the next places as well, it is between them
			const float height = get_height(x, y);
			const auto get_slope = [&](int next_x, int next_y)
			{
				if (next_x >= cell_size || next_y >= cell_size || get_byte(next_x, next_y, 1) == 0) return 0.0f;
				return std::clamp(get_height(next_x, next_y) - height, -2.0f, 2.0f);
			};
			const glm::vec3 position(glm::vec2(cell * cell_size - cell_size / 2 + glm::ivec2(x, y)) + shift, height + get_slope(x + 1, y) * shift.x + get_slope(x, y + 1) * shift.y);
			constexpr float meters_per_unit = 0.01f;
			const glm::mat4 transform = glm::rotate(glm::translate(glm::mat4(1.0f), position), angle, glm::vec3(0.0f, 0.0f, 1.0f));
			result.placements.push_back({.model = *entry->model, .transform = glm::scale(transform, glm::vec3(meters_per_unit * entry->scale * glm::mix(grass->second.min_size, grass->second.max_size, size)))});
			height_sum += position.z;
		}
	}
	if (!result.placements.empty()) result.center.z = height_sum / float(result.placements.size());
	return result;
}
} // namespace

void add_trees(const formats::GameFiles& files, model::TextureCache& textures, Level& level)
{
	const std::optional<formats::XmlDocument> document = read_xml(files, level.name + "/trees.xml");
	if (!document) return;
	const std::unordered_map<std::string, TreeKind> kinds = read_tree_kinds(files);
	// a few different ones of each kind are enough to look like many
	constexpr uint32_t variant_count = 3;
	std::map<std::pair<std::string, uint32_t>, std::optional<std::size_t>> models;
	uint32_t number = 0;
	visit(document->get_root(), "CGameLogic_Tree", [&](const formats::XmlElement& tree)
	{
		std::vector<glm::vec3> vectors;
		for (const formats::XmlElement child : tree.get_children())
		{
			if (child.has_name("NiPoint3")) vectors.push_back(read_vector(child));
		}
		const std::string name(get_attribute(tree, "model"));
		const auto kind = kinds.find(name);
		const uint32_t variant = number++ % variant_count;
		if (kind == kinds.end() || vectors.size() != 2)
		{
			level.problems.push_back(std::format("The tree {} has an unknown kind or no place", name));
			return;
		}
		const auto [model, is_new] = models.try_emplace({name, variant});
		if (is_new)
		{
			try
			{
				model::Model built = build_tree(formats::read_spt(files.read(*files.find(kind->second.file))), kind->second.size, variant + 1, textures);
				if (built.meshes.empty()) level.problems.push_back(std::format("The tree {} has nothing to see", name));
				level.models.push_back(std::move(built));
				model->second = level.models.size() - 1;
			}
			catch (const formats::FormatError& e)
			{
				level.problems.push_back(std::format("{}: {}", kind->second.file, e.what()));
			}
		}
		if (!model->second) return;
		// the first vector is random: the first number for the size, the last one for the direction
		const float scale = 1.0f + kind->second.size_variation * (glm::clamp(vectors[0].x, 0.0f, 1.0f) - 0.5f);
		const glm::mat4 transform = glm::rotate(glm::translate(glm::mat4(1.0f), vectors[1]), vectors[0].z * 2.0f * std::numbers::pi_v<float>, glm::vec3(0.0f, 0.0f, 1.0f));
		constexpr float max_distance = 700.0f;
		level.placements.push_back({.model = *model->second, .transform = glm::scale(transform, glm::vec3(scale)), .max_distance = max_distance});
	});
}

void add_grass(const formats::GameFiles& files, model::TextureCache& textures, Level& level)
{
	const std::unordered_map<std::string, std::size_t> plants = add_plants(files, textures, level);
	const std::map<uint32_t, GrassTemplate> templates = read_grass_templates(files, plants, level);
	if (templates.empty()) return;
	const std::string start = level.name + "/Vegetation/VM_";
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		if (!entry.name.starts_with(start)) continue;
		const std::optional<glm::ivec2> cell = parse_cell(std::string_view(entry.name).substr(start.size()));
		if (!cell) continue;
		// a TGA file: a header whose first byte is the length of a text behind it, then 4 bytes per pixel
		constexpr std::size_t header_byte_size = 18;
		const std::vector<std::byte> data = files.read(entry);
		const std::size_t first_pixel = data.empty() ? 0 : header_byte_size + std::to_integer<std::size_t>(data[0]);
		if (data.size() < first_pixel + cell_byte_size)
		{
			level.problems.push_back(std::format("{} is no map of grass", entry.name));
			continue;
		}
		GrassCell built = build_cell(*cell, std::span(data).subspan(first_pixel, cell_byte_size), templates);
		if (!built.placements.empty()) level.grass.push_back(std::move(built));
	}
}
} // namespace world
