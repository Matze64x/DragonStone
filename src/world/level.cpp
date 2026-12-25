#include "world/level.hpp"

#include <iterator>
#include <cstdint>
#include <array>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <exception>
#include <expected>
#include <format>
#include <future>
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
#include "formats/physics_scene.hpp"
#include "formats/text.hpp"
#include "model/loader.hpp"
#include "parallel/for_each.hpp"
#include "profile/profile.hpp"
#include "world/vegetation.hpp"
#include "world/buildings.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
// the scene with the ground and the buildings is in centimeters
constexpr float meters_per_unit = 0.01f;
constexpr int max_depth = 200;
// what the names of the parts of the ground begin with
constexpr std::string_view patch_start = "terrain_patch_";

glm::mat4 to_matrix(const formats::NifTransform& transform)
{
	glm::mat4 matrix(glm::transpose(glm::make_mat3(transform.rotation.data())) * transform.scale);
	matrix[3] = glm::vec4(glm::make_vec3(transform.translation.data()), 1.0f);
	return matrix;
}

class Loader
{
public:
	Loader(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, Episode episode, std::string_view directory, model::TextureCache& textures) : files(files), catalog(catalog), episode(episode), directory(directory), textures(textures) {}

	Level load()
	{
		level.name = directory;
		const formats::GameFiles::Entry* const entry = files.find(directory + "/StaticMeshes.nif");
		if (!entry) throw std::runtime_error(std::format("The game has no level \"{}\"", directory));
		// what doesn't need the rest is done meanwhile
		std::future<Level> trees = make_part([this](Level& part) { add_trees(files, textures, part); });
		std::future<Level> grass = make_part([this](Level& part) { add_grass(files, textures, part); });
		std::future<Level> items = make_part([this](Level& part) { part.items = load_items(files, episode, directory, part.problems); });
		std::future<Level> characters = make_part([this](Level& part) { part.characters = load_characters(files, episode, directory, part.problems); });
		std::future<std::expected<formats::PhysicsScene, std::string>> barriers = std::async(std::launch::async, [this] { return read_barriers(); });
		measure("load: level/assets", [&] { read_assets(); });
		measure("load: level/grounds", [&] { read_grounds(); });
		const formats::NifFile scene = formats::read_nif(files.read(*entry));
		measure("load: level/read static meshes", [&]
		{
			std::vector<std::string> names;
			for (const uint32_t root : scene.roots) find_level_files(scene, root, {}, 0, names);
			prepare_models(std::move(names));
		});
		measure("load: level/static meshes", [&] { for (const uint32_t root : scene.roots) add_object(scene, root, glm::scale(glm::mat4(1.0f), glm::vec3(meters_per_unit)), {}, 0); });
		measure("load: level/scenery", [&] { add_scenery(); });
		measure("load: level/barriers", [&] { add_barriers(barriers.get()); });
		add_lakes();
		measure("load: level/items", [&] { add_items(items.get()); });
		measure("load: level/characters", [&] { add_part(characters.get()); });
		measure("load: level/buildings", [&] { add_buildings(); });
		measure("load: level/trees", [&] { add_part(trees.get()); });
		measure("load: level/grass", [&] { add_part(grass.get()); });
		return std::move(level);
	}

private:
	const formats::GameFiles& files;
	const formats::CharacterCatalog& catalog;
	Episode episode;
	std::string directory;
	model::TextureCache& textures;
	Level level;
	// of files that were loaded already, by name; none if that failed
	std::unordered_map<std::string, std::optional<std::size_t>> models;
	// that are loaded but not in the level yet; the text is what went wrong
	std::unordered_map<std::string, std::expected<model::AnimatedModel, std::string>> prepared_models;
	// the directories with the levels of detail: by the name of the asset in the scene and that of the node in it, in lower case
	std::map<std::pair<std::string, std::string>, std::string> assets;
	std::map<uint32_t, std::shared_ptr<const model::Ground>> grounds;

	// something of the level that is made on a thread of its own, as if it was all of it
	template<class Function>
	std::future<Level> make_part(const Function& function) const
	{
		return std::async(std::launch::async, [this, function]
		{
			Level part{.name = directory};
			function(part);
			return part;
		});
	}

	// everything but the items, whose models aren't loaded yet
	void add_part(Level part)
	{
		const std::size_t first_model = level.models.size();
		for (Placement& placement : part.placements) placement.model += first_model;
		for (GrassCell& cell : part.grass)
		{
			for (Placement& placement : cell.placements) placement.model += first_model;
		}
		std::ranges::move(part.models, std::back_inserter(level.models));
		std::ranges::move(part.placements, std::back_inserter(level.placements));
		std::ranges::move(part.grass, std::back_inserter(level.grass));
		std::ranges::move(part.characters, std::back_inserter(level.characters));
		std::ranges::move(part.problems, std::back_inserter(level.problems));
	}

	static void measure(const char* name, const auto& function)
	{
		const profile::Scope scope(name);
		function();
	}

	std::size_t add_model(model::Model model)
	{
		level.models.push_back(std::move(model));
		return level.models.size() - 1;
	}

	std::expected<model::AnimatedModel, std::string> load_alone(const std::string& name) const
	{
		try
		{
			return model::load_model(files, catalog, name, textures);
		}
		catch (const std::exception& e)
		{
			return std::unexpected(std::string(e.what()));
		}
	}

	// Loads all of them at once, which load_model() then finds.
	void prepare_models(std::vector<std::string> names)
	{
		std::ranges::sort(names);
		names.erase(std::ranges::unique(names).begin(), names.end());
		std::erase_if(names, [&](const std::string& name) { return name.empty() || models.contains(name); });
		std::vector<std::expected<model::AnimatedModel, std::string>> loaded(names.size());
		parallel::for_each(names.size(), [&](std::size_t i) { loaded[i] = load_alone(names[i]); });
		for (std::size_t i = 0; i < names.size(); i++) prepared_models.insert_or_assign(std::move(names[i]), std::move(loaded[i]));
	}

	// a problem with one file must not keep the rest of the level away
	std::optional<std::size_t> load_model(const std::string& name)
	{
		const auto [found, is_new] = models.try_emplace(name);
		if (!is_new) return found->second;
		if (!prepared_models.contains(name)) prepared_models.insert_or_assign(name, load_alone(name));
		std::expected<model::AnimatedModel, std::string> loaded = std::move(prepared_models.extract(name).mapped());
		if (loaded)
		{
			found->second = add_model(std::move(loaded->model));
			if (!loaded->movements.empty()) level.movements.emplace(*found->second, std::move(loaded->movements));
			if (!loaded->animations.empty()) level.model_animations.emplace(*found->second, std::move(loaded->animations));
		}
		else level.problems.push_back(std::format("{}: {}", name, loaded.error()));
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
			const std::string scene_name = formats::normalize_path(get_attribute(asset, "XRef"));
			for (const formats::XmlElement node : nodes->get_children())
			{
				const std::string node_name = formats::normalize_path(get_attribute(node, "name"));
				assets.emplace(std::pair(scene_name, node_name), std::format("win32/compiledassets/{}/{}", formats::normalize_path(get_attribute(asset, "filename")), node_name));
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
		return formats::normalize_path(directory) + "/" + formats::normalize_path(path.substr(0, path.rfind('.'))) + ".dds";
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
					const uint32_t mask_index = read_index(id, "AlphaMapIndex");
					const uint32_t channel = read_index(id, "MaskIndex");
					if (mask_index >= ground.masks.size() || channel >= 4) throw formats::FormatError("The ground has a layer in a mask that can't exist");
					channels[read_index(id, "layerID")] = mask_index * 4 + channel;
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
			grounds.emplace(read_index(patch, "index"), std::make_shared<const model::Ground>(std::move(ground)));
		}
	}

	// Only names tell what is water, sometimes those of the nodes above: "WaterPlane_Ocean", "ZBJ_Waterplane_02", "DZ_water_pond_A" and "Water".
	static bool is_water_name(std::string_view name)
	{
		return name.contains("waterplane") || name.starts_with("dz_water_") || name == "water";
	}

	// some have no such name, but look like nothing else
	static bool looks_like_water(const model::Material& material)
	{
		return material.color && material.normal && material.color->name.ends_with("/_gray.nif") && material.normal->name.contains("fx_puddle");
	}

	// rivers and waterfalls, but not the spray in front of them
	static bool is_flowing_water(const model::Material& material)
	{
		constexpr std::array<std::string_view, 3> endings{"/fx_waterfall_d.nif", "/fx_waterfall_e.nif", "/fx_waterfall_f.nif"};
		return material.color && material.normal && std::ranges::any_of(endings, [&](std::string_view ending) { return material.color->name.ends_with(ending); });
	}

	void add_object(const formats::NifFile& scene, uint32_t index, const glm::mat4& parent, const std::string& asset, int depth, bool is_water = false)
	{
		if (depth > max_depth) throw formats::FormatError("The scene has a node within itself");
		if (const formats::NifNode* const node = scene.find<formats::NifNode>(index))
		{
			// the walls of rooms, which only tell the original what can't be seen
			constexpr std::string_view wall_ending = "_ndlwl";
			const std::string name = formats::normalize_path(node->name);
			if (node->is_hidden() || name.ends_with(wall_ending)) return;
			const glm::mat4 transform = parent * to_matrix(node->transform);
			if (node->kind == formats::NifNode::Kind::Lod) add_finest_level(scene, *node, name, transform, asset, depth);
			else
			{
				for (const uint32_t child : node->children) add_object(scene, child, transform, name.starts_with("asset_") ? name : asset, depth + 1, is_water || is_water_name(name));
			}
		}
		else if (scene.find<formats::NifMesh>(index))
		{
			model::Model model = model::build_model(scene, index, formats::normalize_path(directory) + "/staticmeshes.nif", textures);
			for (model::Mesh& mesh : model.meshes) mesh.material.is_water = is_water || is_water_name(formats::normalize_path(mesh.name)) || looks_like_water(mesh.material);
			if (!model.meshes.empty()) level.placements.push_back({.model = add_model(std::move(model)), .transform = parent});
		}
	}

	// the files with the finest levels of everything in the scene
	void find_level_files(const formats::NifFile& scene, uint32_t index, const std::string& asset, int depth, std::vector<std::string>& found) const
	{
		const formats::NifNode* const node = depth > max_depth ? nullptr : scene.find<formats::NifNode>(index);
		if (!node || node->is_hidden()) return;
		const std::string name = formats::normalize_path(node->name);
		if (node->kind != formats::NifNode::Kind::Lod)
		{
			for (const uint32_t child : node->children) find_level_files(scene, child, name.starts_with("asset_") ? name : asset, depth + 1, found);
			return;
		}
		const std::string level_directory = find_level_directory(name, asset);
		for (std::size_t i = node->children.size(); i-- > 1 && !level_directory.empty();)
		{
			std::string file = std::format("{}/{}.nif", level_directory, i);
			if (!files.find(file)) continue;
			found.push_back(std::move(file));
			return;
		}
	}

	// where the levels of something in the scene are; empty if it has none
	std::string find_level_directory(const std::string& name, const std::string& asset) const
	{
		if (name.starts_with(patch_start)) return std::format("{}/meshes/terrain/{}", formats::normalize_path(directory), name);
		const auto found = assets.find({asset, name});
		return found == assets.end() ? std::string() : found->second;
	}

	// Only the coarsest level is in the scene. The others are nodes without contents, which are in files named after the number of the level.
	void add_finest_level(const formats::NifFile& scene, const formats::NifNode& node, const std::string& name, const glm::mat4& transform, const std::string& asset, int depth)
	{
		const bool is_ground = name.starts_with(patch_start);
		const std::string level_directory = find_level_directory(name, asset);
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

	// Whether scenery of this scale can be bumped into: there is a file for collisions for some scales, and the closest one counts. An empty one is for what can be walked through.
	static bool is_solid_at(const std::optional<formats::XmlElement>& collision_files, float scale)
	{
		if (!collision_files) return false;
		bool is_solid = false;
		float best_error = std::numeric_limits<float>::max();
		for (const formats::XmlElement file : collision_files->get_children())
		{
			const float error = std::abs(parse_float(file.find_attribute("NXBScale").value_or("100")) / 100.0f - scale);
			if (error >= best_error) continue;
			best_error = error;
			is_solid = !formats::to_lower(file.find_attribute("NXBFile").value_or("")).ends_with("p_fx_emptyness");
		}
		return is_solid;
	}

	void add_items(Level part)
	{
		level.items = std::move(part.items);
		std::ranges::move(part.problems, std::back_inserter(level.problems));
		std::vector<std::string> names;
		for (const Item& item : level.items) names.push_back(item.model_file);
		prepare_models(std::move(names));
		for (const Item& item : level.items) level.item_models.push_back(item.model_file.empty() ? std::nullopt : load_model(item.model_file));
	}

	static void find_muzzle(const model::Model& model, Building& building)
	{
		const std::vector<glm::mat4> places = model.place_nodes(model.get_poses());
		const std::optional<uint32_t> turning = model.find_node(turning_node);
		if (!turning) return;
		building.turret_height = places[*turning][3].z;
		std::vector<bool> turns(model.nodes.size());
		for (std::size_t i = 0; i < model.nodes.size(); i++) turns[i] = i == *turning || (model.nodes[i].parent && turns[*model.nodes[i].parent]);
		// the point furthest in front
		glm::vec3 muzzle(0.0f, 0.0f, building.turret_height);
		for (const model::Mesh& mesh : model.meshes)
		{
			for (std::size_t i = 0; i < mesh.skinning.size(); i++)
			{
				const model::Bone& bone = mesh.bones[mesh.skinning[i].bones[0]];
				if (!turns[bone.node]) continue;
				const glm::vec3 position(places[bone.node] * bone.from_mesh * glm::vec4(mesh.vertices[i].position, 1.0f));
				if (position.y > muzzle.y) muzzle = position;
			}
		}
		building.muzzle = glm::vec3(0.0f, muzzle.y, muzzle.z - building.turret_height);
	}

	void add_buildings()
	{
		Buildings buildings = load_buildings(files, episode, directory, level.problems);
		std::vector<std::string> names;
		for (const Item& item : buildings.items) names.push_back(item.model_file);
		prepare_models(std::move(names));
		for (std::size_t i = 0; i < buildings.items.size(); i++)
		{
			const Item& item = buildings.items[i];
			level.item_models.push_back(item.model_file.empty() ? std::nullopt : load_model(item.model_file));
			// what is hit is as large as what is seen; the ruins come second
			if (i % 2 == 0 && level.item_models.back())
			{
				const model::Model& model = level.models[*level.item_models.back()];
				const model::Bounds bounds = model::find_bounds(model, model.place_nodes(model.get_poses()));
				Character& character = buildings.characters[i / 2];
				character.radius = std::max((bounds.max.x - bounds.min.x + bounds.max.y - bounds.min.y) * 0.25f, 0.5f);
				character.height = std::max(bounds.max.z, 1.0f);
				find_muzzle(model, *character.building);
				// they measure from the weapon
				character.sight += character.height;
			}
			level.items.push_back(item);
		}
		std::ranges::move(buildings.characters, std::back_inserter(level.characters));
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
			std::optional<formats::XmlElement> collision_files;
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
				std::string path = formats::normalize_path(*file);
				if (path.starts_with(source_directory)) path = "win32/scenery/" + path.substr(source_directory.size());
				prototypes.emplace(*name, Prototype{.file = path + ".item", .max_distance = parse_float(prototype.find_attribute("CullDistance").value_or("0")), .collision_files = prototype.find_child("NXBFiles")});
			}
		}
		std::vector<std::string> names;
		for (const formats::XmlElement scenery : list->get_children())
		{
			if (const auto prototype = prototypes.find(get_attribute(scenery, "PrototypeUUID")); prototype != prototypes.end()) names.push_back(prototype->second.file);
		}
		prepare_models(std::move(names));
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
			const float scale = parse_float(get_attribute(scenery, "Scale"));
			glm::mat4 transform(read_rotation(*rotation) * scale);
			transform[3] = glm::vec4(read_vector(*place), 1.0f);
			Placement placement{.name = std::string(scenery.find_attribute("UUID").value_or("")), .model = *model, .transform = transform, .is_solid = is_solid_at(prototype->second.collision_files, scale)};
			// Their textures are only there for the level's makers. Those against dragons glow. The domes don't stop anybody else, but the walls do.
			const std::string& file = prototype->second.file;
			const bool is_against_dragons = file.contains("antidragondevice");
			const bool is_blocker = file.contains("blocker");
			if (file.contains("/p_gameplay_") && (is_against_dragons || is_blocker))
			{
				placement.is_visible = is_against_dragons;
				placement.is_solid = placement.is_solid && is_blocker;
				placement.stops_dragons = is_against_dragons;
				for (model::Mesh& mesh : level.models[*model].meshes)
				{
					mesh.material.is_force_field = is_against_dragons;
					if (is_against_dragons) mesh.material.emission = {1.0f, 0.09f, 0.04f};
					mesh.material.is_two_sided = true;
				}
			}
			// all of them are only used once
			const std::optional<formats::XmlElement> water = scenery.find_child("WaterFallTypeInfo");
			const std::optional<formats::XmlElement> water_color = water ? water->find_child("WaterColor") : std::nullopt;
			for (model::Mesh& mesh : level.models[*model].meshes)
			{
				if (!is_flowing_water(mesh.material)) continue;
				mesh.material.foam = water ? parse_float(get_attribute(*water, "FoamIntensity")) : 1.0f;
				if (water_color) mesh.material.water_color = {parse_float(get_attribute(*water_color, "r")), parse_float(get_attribute(*water_color, "g")), parse_float(get_attribute(*water_color, "b"))};
			}
			// its own distance counts more; 0 is none
			const float own_distance = parse_float(scenery.find_attribute("CullingDistance").value_or("0"));
			const float distance = own_distance > 0.0f ? own_distance : prototype->second.max_distance;
			if (distance > 0.0f) placement.max_distance = distance;
			level.placements.push_back(placement);
		}
	}

	// The original's own file for collisions has everything that is solid. What can be seen is solid anyway, and the rest are barriers.
	std::expected<formats::PhysicsScene, std::string> read_barriers() const
	{
		const formats::GameFiles::Entry* const entry = files.find(directory + "/Physics.nxb");
		if (!entry) return {};
		try
		{
			return formats::read_physics_scene(files.read(*entry));
		}
		catch (const formats::FormatError& e)
		{
			return std::unexpected(std::format("The barriers: {}", e.what()));
		}
	}

	// The original knows only of some rivers and lakes that one can swim in them. What is drawn of the others is good enough, as long as it is flat and no waterfall.
	void add_lakes()
	{
		constexpr float max_height = 2.0f;
		for (const Placement& placement : level.placements)
		{
			const model::Model& model = level.models[placement.model];
			if (std::ranges::none_of(model.meshes, [](const model::Mesh& mesh) { return mesh.material.foam.has_value(); })) continue;
			const std::vector<glm::mat4> node_places = model.place_nodes(model.get_poses());
			for (const model::Mesh& mesh : model.meshes)
			{
				if (!mesh.material.foam || mesh.indices.empty()) continue;
				Barrier water{.name = placement.name, .vertices = {}, .indices = mesh.indices};
				model::Bounds bounds;
				for (const model::Vertex& vertex : mesh.vertices)
				{
					water.vertices.emplace_back(placement.transform * node_places[mesh.node] * glm::vec4(vertex.position, 1.0f));
					bounds.add(water.vertices.back());
				}
				if (bounds.max.z - bounds.min.z <= max_height) level.waters.push_back(std::move(water));
			}
		}
	}

	void add_barriers(const std::expected<formats::PhysicsScene, std::string>& source)
	{
		if (!source) return level.problems.push_back(source.error());
		const formats::PhysicsScene& scene = *source;
		// the scenery, by rounded places
		constexpr float tolerance = 0.05f;
		std::unordered_multimap<int64_t, const Placement*> scenery;
		const auto get_cell = [](float x) { return int64_t(std::floor(x)); };
		for (const Placement& placement : level.placements)
		{
			if (!placement.name.empty()) scenery.emplace(get_cell(placement.transform[3].x), &placement);
		}
		const auto is_visible_scenery = [&](glm::vec3 position)
		{
			for (const int64_t cell : {get_cell(position.x - tolerance), get_cell(position.x + tolerance)})
			{
				const auto [first, last] = scenery.equal_range(cell);
				for (auto candidate = first; candidate != last; ++candidate)
				{
					if (glm::distance(glm::vec3(candidate->second->transform[3]), position) < tolerance && !level.models[candidate->second->model].meshes.empty()) return true;
				}
			}
			return false;
		};
		for (const formats::PhysicsScene::Body& body : scene.bodies)
		{
			const std::array<float, 12>& rows = body.transform;
			// some only tell the game that somebody is there
			const std::string name = formats::to_lower(body.name);
			const bool is_water = name.contains("trigger") && name.contains("water");
			if (!is_water && (name.contains("trigger") || is_visible_scenery({rows[3], rows[7], rows[11]}))) continue;
			Barrier barrier{.name = body.name, .vertices = {}, .indices = {}};
			for (const std::size_t number : body.meshes)
			{
				const formats::PhysicsScene::Mesh& mesh = scene.meshes[number];
				const uint32_t first = uint32_t(barrier.vertices.size());
				for (const std::array<float, 3>& vertex : mesh.vertices)
				{
					glm::vec3 place;
					for (int i = 0; i < 3; i++) place[i] = rows[std::size_t(i * 4)] * vertex[0] + rows[std::size_t(i * 4 + 1)] * vertex[1] + rows[std::size_t(i * 4 + 2)] * vertex[2] + rows[std::size_t(i * 4 + 3)];
					barrier.vertices.push_back(place);
				}
				for (const uint32_t index : mesh.indices) barrier.indices.push_back(first + index);
			}
			if (!barrier.indices.empty()) (is_water ? level.waters : level.barriers).push_back(std::move(barrier));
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
		if (formats::normalize_path(entry.name).ends_with(ending)) levels.insert(entry.name.substr(0, entry.name.size() - ending.size()));
	}
	return {levels.begin(), levels.end()};
}

const model::Animation* Level::find_animation(std::size_t item, std::string_view animation_name) const
{
	const auto animations = item < item_models.size() && item_models[item] ? model_animations.find(*item_models[item]) : model_animations.end();
	if (animations == model_animations.end()) return nullptr;
	const std::string wanted = formats::to_lower(animation_name);
	const auto found = std::ranges::find_if(animations->second, [&](const model::Animation& animation) { return formats::to_lower(animation.get_name()) == wanted; });
	return found == animations->second.end() ? nullptr : &*found;
}

Level load_level(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, Episode episode, std::string_view directory, model::TextureCache& textures)
{
	return Loader(files, catalog, episode, directory, textures).load();
}

} // namespace world
