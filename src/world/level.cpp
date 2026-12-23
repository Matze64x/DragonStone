#include "world/level.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <exception>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "formats/error.hpp"
#include "formats/nif.hpp"
#include "model/loader.hpp"

namespace world
{
namespace
{
// the scene with the ground and the buildings is in centimeters
constexpr float meters_per_unit = 0.01f;
constexpr int max_depth = 200;

std::string to_lower(std::string_view text)
{
	std::string lower(text);
	for (char& c : lower)
	{
		if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
		else if (c == '\\') c = '/';
	}
	return lower;
}

float parse_float(std::string_view text)
{
	float value = 0.0f;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || !std::isfinite(value)) throw formats::FormatError(std::format("\"{}\" is not a number", text));
	return value;
}

std::string_view get_attribute(const formats::XmlElement& element, std::string_view name)
{
	const std::optional<std::string_view> value = element.find_attribute(name);
	if (!value) throw formats::FormatError(std::format("An element has no \"{}\"", name));
	return *value;
}

uint32_t parse_index(const formats::XmlElement& element, std::string_view name)
{
	const std::string_view text = get_attribute(element, name);
	uint32_t value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || end != text.data() + text.size()) throw formats::FormatError(std::format("\"{}\" is not an index", text));
	return value;
}

std::optional<formats::XmlDocument> read_xml(const formats::GameFiles& files, std::string_view name)
{
	const formats::GameFiles::Entry* const entry = files.find(name);
	if (!entry) return std::nullopt;
	return formats::XmlDocument(files.read(*entry));
}

glm::mat4 to_matrix(const formats::NifTransform& transform)
{
	glm::mat4 matrix(glm::transpose(glm::make_mat3(transform.rotation.data())) * transform.scale);
	matrix[3] = glm::vec4(glm::make_vec3(transform.translation.data()), 1.0f);
	return matrix;
}

class Loader
{
public:
	Loader(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, std::string_view directory, model::TextureCache& textures) : files(files), catalog(catalog), directory(directory), textures(textures) {}

	Level load()
	{
		level.name = directory;
		const formats::GameFiles::Entry* const entry = files.find(directory + "/StaticMeshes.nif");
		if (!entry) throw std::runtime_error(std::format("The game has no level \"{}\"", directory));
		read_assets();
		read_grounds();
		const formats::NifFile scene = formats::read_nif(files.read(*entry));
		for (const uint32_t root : scene.roots) add_object(scene, root, glm::scale(glm::mat4(1.0f), glm::vec3(meters_per_unit)), {}, 0);
		add_scenery();
		return std::move(level);
	}

private:
	const formats::GameFiles& files;
	const formats::CharacterCatalog& catalog;
	std::string directory;
	model::TextureCache& textures;
	Level level;
	// of files that were loaded already, by name; none if that failed
	std::unordered_map<std::string, std::optional<std::size_t>> models;
	// the directories with the levels of detail: by the name of the asset in the scene and that of the node in it, in lower case
	std::map<std::pair<std::string, std::string>, std::string> assets;
	std::map<uint32_t, std::shared_ptr<const model::Ground>> grounds;

	std::size_t add_model(model::Model model)
	{
		level.models.push_back(std::move(model));
		return level.models.size() - 1;
	}

	// a problem with one file must not keep the rest of the level away
	std::optional<std::size_t> load_model(const std::string& name)
	{
		const auto [found, is_new] = models.try_emplace(name);
		if (!is_new) return found->second;
		try
		{
			found->second = add_model(model::load_model(files, catalog, name, textures).model);
		}
		catch (const std::exception& e)
		{
			level.problems.push_back(std::format("{}: {}", name, e.what()));
		}
		return found->second;
	}

	void read_assets()
	{
		const std::optional<formats::XmlDocument> document = read_xml(files, directory + "/StaticAssets.xml");
		const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("Assets") : std::nullopt;
		if (!list) return;
		for (const formats::XmlElement asset : list->get_children())
		{
			const std::optional<formats::XmlElement> nodes = asset.find_child("SubNodes");
			if (!nodes) continue;
			const std::string scene_name = to_lower(get_attribute(asset, "XRef"));
			for (const formats::XmlElement node : nodes->get_children())
			{
				const std::string node_name = to_lower(get_attribute(node, "name"));
				assets.emplace(std::pair(scene_name, node_name), std::format("win32/compiledassets/{}/{}", to_lower(get_attribute(asset, "filename")), node_name));
			}
		}
	}

	std::optional<model::Texture> load_texture(std::string name)
	{
		model::Texture texture{.name = std::move(name), .pixels = nullptr};
		texture.pixels = textures.load(texture.name);
		return texture.pixels ? std::optional(std::move(texture)) : std::nullopt;
	}

	// the files are named .dds, whatever the paths tell
	std::string to_local_file(std::string_view path) const
	{
		return to_lower(directory) + "/" + to_lower(path.substr(0, path.rfind('.'))) + ".dds";
	}

	void read_grounds()
	{
		const std::optional<formats::XmlDocument> document = read_xml(files, directory + "/Terrain.xml");
		const std::optional<formats::XmlElement> terrain = document ? document->get_root().find_child("Terrain") : std::nullopt;
		const std::optional<formats::XmlElement> texture_list = terrain ? terrain->find_child("Textures") : std::nullopt;
		if (!texture_list) return;
		std::vector<std::optional<model::Ground::Layer>> layers;
		for (const formats::XmlElement source : texture_list->get_children())
		{
			std::optional<model::Texture> color = load_texture(model::TextureCache::to_file_name(get_attribute(source, "path")));
			if (!color) level.problems.push_back(std::format("The ground has no texture {}", get_attribute(source, "path")));
			std::optional<model::Ground::Layer>& layer = layers.emplace_back();
			if (color) layer = model::Ground::Layer{.color = std::move(*color), .normal = load_texture(model::TextureCache::to_file_name(source.find_attribute("path_NM").value_or(""))), .tiling = parse_float(get_attribute(source, "TextureTiling")), .mask_channel = std::nullopt};
		}
		// the number of a layer counts from the end of the list
		std::ranges::reverse(layers);

		const auto read_path = [](const formats::XmlElement& parent, std::string_view name)
		{
			const std::optional<formats::XmlElement> element = parent.find_child(name);
			return element ? element->find_attribute("path").value_or("") : std::string_view();
		};
		for (const formats::XmlElement patch : terrain->get_children())
		{
			const std::optional<formats::XmlElement> masks = patch.find_child("AlphaHeap");
			if (!patch.has_name("TerrainPatch") || !masks || layers.empty() || !layers[0]) continue;
			model::Ground ground;
			ground.normal = load_texture(to_local_file(read_path(patch, "MegaTexture_NM")));
			// by the number of the layer
			std::map<uint32_t, uint32_t> channels;
			for (const formats::XmlElement mask : masks->get_children())
			{
				const std::optional<formats::XmlElement> ids = mask.find_child("Layers");
				if (!ids) continue;
				for (const formats::XmlElement id : ids->get_children())
				{
					const uint32_t mask_index = parse_index(id, "AlphaMapIndex");
					const uint32_t channel = parse_index(id, "MaskIndex");
					if (mask_index >= ground.masks.size() || channel >= 4) throw formats::FormatError("The ground has a layer in a mask that can't exist");
					channels[parse_index(id, "layerID")] = mask_index * 4 + channel;
					if (!ground.masks[mask_index]) ground.masks[mask_index] = load_texture(to_local_file(get_attribute(mask, "path")));
				}
			}
			ground.layers.push_back(*layers[0]);
			for (const auto& [layer, channel] : channels)
			{
				if (layer == 0 || layer >= layers.size() || !layers[layer] || !ground.masks[channel / 4]) continue;
				ground.layers.push_back(*layers[layer]);
				ground.layers.back().mask_channel = channel;
			}
			grounds.emplace(parse_index(patch, "index"), std::make_shared<const model::Ground>(std::move(ground)));
		}
	}

	void add_object(const formats::NifFile& scene, uint32_t index, const glm::mat4& parent, const std::string& asset, int depth)
	{
		if (depth > max_depth) throw formats::FormatError("The scene has a node within itself");
		if (const formats::NifNode* const node = scene.find<formats::NifNode>(index))
		{
			// the walls of rooms, which only tell the original what can't be seen
			constexpr std::string_view wall_ending = "_ndlwl";
			const std::string name = to_lower(node->name);
			if (node->is_hidden() || name.ends_with(wall_ending)) return;
			const glm::mat4 transform = parent * to_matrix(node->transform);
			if (node->kind == formats::NifNode::Kind::Lod) add_finest_level(scene, *node, name, transform, asset, depth);
			else
			{
				for (const uint32_t child : node->children) add_object(scene, child, transform, name.starts_with("asset_") ? name : asset, depth + 1);
			}
		}
		else if (scene.find<formats::NifMesh>(index))
		{
			model::Model model = model::build_model(scene, index, to_lower(directory) + "/staticmeshes.nif", textures);
			for (model::Mesh& mesh : model.meshes) mesh.material.is_water = to_lower(mesh.name).contains("waterplane");
			if (!model.meshes.empty()) level.placements.push_back({.model = add_model(std::move(model)), .transform = parent});
		}
	}

	// Only the coarsest level is in the scene. The others are nodes without contents, which are in files named after the number of the level.
	void add_finest_level(const formats::NifFile& scene, const formats::NifNode& node, const std::string& name, const glm::mat4& transform, const std::string& asset, int depth)
	{
		constexpr std::string_view patch_start = "terrain_patch_";
		const bool is_ground = name.starts_with(patch_start);
		std::string level_directory;
		if (is_ground) level_directory = std::format("{}/meshes/terrain/{}", to_lower(directory), name);
		else if (const auto found = assets.find({asset, name}); found != assets.end()) level_directory = found->second;
		for (std::size_t i = node.children.size(); i-- > 1 && !level_directory.empty();)
		{
			const formats::NifNode* const place = scene.find<formats::NifNode>(node.children[i]);
			const std::string file = std::format("{}/{}.nif", level_directory, i);
			if (!place || !files.find(file)) continue;
			const std::optional<std::size_t> model = load_model(file);
			if (!model) continue;
			if (is_ground) set_ground(*model, std::string_view(name).substr(patch_start.size()));
			level.placements.push_back({.model = *model, .transform = transform * to_matrix(place->transform)});
			return;
		}
		if (node.children.empty()) return;
		const std::size_t first_model = level.models.size();
		add_object(scene, node.children[0], transform, asset, depth + 1);
		for (std::size_t i = first_model; is_ground && i < level.models.size(); i++) set_ground(i, std::string_view(name).substr(patch_start.size()));
	}

	void set_ground(std::size_t model, std::string_view patch)
	{
		uint32_t index = 0;
		const auto [end, error] = std::from_chars(patch.data(), patch.data() + patch.size(), index);
		const auto ground = error == std::errc() ? grounds.find(index) : grounds.end();
		if (ground == grounds.end())
		{
			level.problems.push_back(std::format("The part {} of the ground has no layers", patch));
			return;
		}
		for (model::Mesh& mesh : level.models[model].meshes) mesh.material.ground = ground->second;
	}

	void add_scenery()
	{
		const std::optional<formats::XmlDocument> prototype_document = read_xml(files, "rpgstats_sceneryprototypes.xml");
		const std::optional<formats::XmlDocument> document = read_xml(files, directory + "/scenery.xml");
		const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("CRpgStats_V2_SceneryManager") : std::nullopt;
		if (!prototype_document || !list) return;
		struct Prototype
		{
			std::string file;
			float max_distance = 0.0f;
		};
		std::unordered_map<std::string_view, Prototype> prototypes;
		for (const formats::XmlElement group : prototype_document->get_root().get_children())
		{
			for (const formats::XmlElement prototype : group.get_children())
			{
				const std::optional<std::string_view> name = prototype.find_attribute("UUID");
				const std::optional<std::string_view> file = prototype.find_attribute("NIFFile");
				if (!name || !file) continue;
				constexpr std::string_view source_directory = "assets/";
				std::string path = to_lower(*file);
				if (path.starts_with(source_directory)) path = "win32/scenery/" + path.substr(source_directory.size());
				prototypes.emplace(*name, Prototype{.file = path + ".item", .max_distance = parse_float(prototype.find_attribute("CullDistance").value_or("0"))});
			}
		}
		for (const formats::XmlElement scenery : list->get_children())
		{
			const auto prototype = prototypes.find(get_attribute(scenery, "PrototypeUUID"));
			const std::optional<formats::XmlElement> rotation = scenery.find_child("NiMatrix3");
			const std::optional<formats::XmlElement> place = scenery.find_child("NiPoint3");
			if (prototype == prototypes.end() || !rotation || !place)
			{
				level.problems.push_back(std::format("The scenery {} has no prototype or place", scenery.find_attribute("UUID").value_or("without a name")));
				continue;
			}
			const std::optional<std::size_t> model = load_model(prototype->second.file);
			if (!model) continue;
			glm::mat4 transform(read_rotation(*rotation) * parse_float(get_attribute(scenery, "Scale")));
			transform[3] = glm::vec4(read_vector(*place), 1.0f);
			Placement placement{.model = *model, .transform = transform};
			// its own distance counts more; 0 is none
			const float own_distance = parse_float(scenery.find_attribute("CullingDistance").value_or("0"));
			const float distance = own_distance > 0.0f ? own_distance : prototype->second.max_distance;
			if (distance > 0.0f) placement.max_distance = distance;
			level.placements.push_back(placement);
		}
	}
};
} // namespace

std::vector<std::string> find_levels(const formats::GameFiles& files)
{
	constexpr std::string_view ending = "/staticmeshes.nif";
	std::set<std::string> levels;
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		if (to_lower(entry.name).ends_with(ending)) levels.insert(entry.name.substr(0, entry.name.size() - ending.size()));
	}
	return {levels.begin(), levels.end()};
}

Level load_level(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, std::string_view directory, model::TextureCache& textures)
{
	return Loader(files, catalog, directory, textures).load();
}

glm::vec3 read_vector(const formats::XmlElement& element)
{
	return {parse_float(get_attribute(element, "x")), parse_float(get_attribute(element, "y")), parse_float(get_attribute(element, "z"))};
}

glm::mat3 read_rotation(const formats::XmlElement& element)
{
	std::vector<glm::vec3> rows;
	for (const formats::XmlElement row : element.get_children()) rows.push_back(read_vector(row));
	if (rows.size() != 3) throw formats::FormatError("A rotation doesn't have three rows");
	return glm::transpose(glm::mat3(rows[2], rows[1], rows[0]));
}
} // namespace world
