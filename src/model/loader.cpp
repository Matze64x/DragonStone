#include "model/loader.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include <glm/gtc/type_ptr.hpp>

#include "formats/error.hpp"
#include "formats/kfm.hpp"
#include "formats/text.hpp"

namespace model
{
namespace
{
constexpr std::string_view character_directory = "Win32/Characters/";
constexpr std::string_view catalog_file = "Win32/Characters/MdlManBinary.nif";
// deeper than any of the game's files; a node that contains itself would go on forever
constexpr int max_depth = 200;

Pose to_pose(const formats::NifTransform& transform)
{
	// glm has the columns of a matrix one after another
	const glm::mat3 rotation = glm::transpose(glm::make_mat3(transform.rotation.data()));
	return {.translation = glm::make_vec3(transform.translation.data()), .rotation = glm::normalize(glm::quat_cast(rotation)), .scale = transform.scale};
}

// Which level of detail a part of a character belongs to, 0 is the finest. The artists' tool has left it in a text: "NiBoneLOD#Skin#1#1#" is for
// the levels 1 to 1.
int find_detail_level(const formats::NifFile& file, const formats::NifMesh& mesh)
{
	constexpr std::string_view mark = "NiBoneLOD#Skin#";
	for (const uint32_t index : mesh.extra_data)
	{
		const formats::NifExtraData* const data = file.find<formats::NifExtraData>(index);
		const std::string* const text = data ? std::get_if<std::string>(&data->value) : nullptr;
		if (!text) continue;
		const std::size_t start = text->find(mark);
		if (start == std::string::npos) continue;
		int level = 0;
		std::from_chars(text->data() + start + mark.size(), text->data() + text->size(), level);
		return level;
	}
	return 0;
}

// Adds what is in files to a model, one file after another. Nodes with the name of one that is there already are the same one, unless what is
// added is carried by a node.
class Builder
{
public:
	Builder(Model& model, TextureCache& textures) : model(model), textures(textures) {}

	void add(const formats::NifFile& new_file, std::string_view new_file_name, uint32_t root, std::optional<uint32_t> new_carrier = std::nullopt)
	{
		carrier = new_carrier;
		file = &new_file;
		file_name = new_file_name;
		nodes.clear();
		pending_skins.clear();
		pending_particles.clear();
		owners.clear();
		add_object(root, carrier, {}, 0);
		// bones may come after the mesh
		for (const auto& [mesh, skin] : pending_skins) connect(model.meshes[mesh], *skin);
		// and so may the nodes that pull at particles
		for (const PendingParticles& particles : pending_particles) add_particles(particles);
	}

private:
	// the properties that count for an object: its own, then those of what it is in
	using Properties = std::vector<uint32_t>;

	Model& model;
	TextureCache& textures;
	const formats::NifFile* file = nullptr;
	std::string_view file_name;
	std::optional<uint32_t> carrier;
	// from the file's blocks to the model's nodes
	std::unordered_map<uint32_t, uint32_t> nodes;
	std::vector<std::pair<std::size_t, const formats::NifSkin*>> pending_skins;
	struct PendingParticles
	{
		const formats::NifParticles* source = nullptr;
		uint32_t node = 0;
		Properties properties;
	};
	std::vector<PendingParticles> pending_particles;
	// The names of what has a property. Sequences know the property only by these.
	std::unordered_map<uint32_t, std::vector<std::string>> owners;

	void add_object(uint32_t index, std::optional<uint32_t> parent, const Properties& inherited, int depth)
	{
		if (depth > max_depth) throw formats::FormatError("The model has a node within itself");
		const auto collect_properties = [&](const formats::NifPlaced& object) -> Properties
		{
			Properties properties = object.properties;
			properties.insert(properties.end(), inherited.begin(), inherited.end());
			for (const uint32_t property : object.properties) owners[property].push_back(object.name);
			return properties;
		};
		if (const formats::NifNode* const node = file->find<formats::NifNode>(index))
		{
			if (node->is_hidden() || nodes.contains(index)) return;
			const uint32_t added = add_node(*node, parent);
			nodes.emplace(index, added);
			if (node->kind == formats::NifNode::Kind::Billboard) model.nodes[added].is_billboard = true;
			const Properties properties = collect_properties(*node);
			if (node->kind == formats::NifNode::Kind::Lod)
			{
				if (const std::optional<uint32_t> child = find_finest_child(*node)) add_object(*child, added, properties, depth + 1);
				return;
			}
			for (const uint32_t child : node->children)
			{
				if (child != formats::no_block) add_object(child, added, properties, depth + 1);
			}
		}
		else if (const formats::NifMesh* const mesh = file->find<formats::NifMesh>(index))
		{
			if (!mesh->is_hidden() && find_detail_level(*file, *mesh) == 0) add_mesh(*mesh, parent, collect_properties(*mesh));
		}
		else if (const formats::NifParticles* const particles = file->find<formats::NifParticles>(index))
		{
			if (!particles->is_hidden()) pending_particles.push_back({.source = particles, .node = add_node(*particles, parent), .properties = collect_properties(*particles)});
		}
	}

	bool has_mesh(uint32_t index, int depth) const
	{
		if (depth > max_depth) return false;
		if (file->find<formats::NifMesh>(index)) return true;
		const formats::NifNode* const node = file->find<formats::NifNode>(index);
		return node && std::ranges::any_of(node->children, [&](uint32_t child) { return has_mesh(child, depth + 1); });
	}

	// The one that is shown from the closest distance. Levels are empty if they are in files of their own.
	std::optional<uint32_t> find_finest_child(const formats::NifNode& node) const
	{
		const formats::NifLodRanges* const lod = file->find<formats::NifLodRanges>(node.lod_ranges);
		std::optional<uint32_t> finest;
		float finest_distance = std::numeric_limits<float>::max();
		for (std::size_t i = 0; i < node.children.size(); i++)
		{
			const float distance = lod && i < lod->ranges.size() ? lod->ranges[i].near_distance : float(i);
			if (distance >= finest_distance || !has_mesh(node.children[i], 0)) continue;
			finest = node.children[i];
			finest_distance = distance;
		}
		return finest;
	}

	uint32_t add_node(const formats::NifPlaced& object, std::optional<uint32_t> parent)
	{
		if (!object.name.empty() && !carrier)
		{
			// only what earlier files have added
			const std::optional<uint32_t> existing = model.find_node(object.name);
			const bool is_from_this_file = existing && std::ranges::any_of(nodes, [&](const auto& node) { return node.second == *existing; });
			if (existing && !is_from_this_file) return *existing;
		}
		model.nodes.push_back({.name = object.name, .parent = parent, .pose = to_pose(object.transform)});
		return uint32_t(model.nodes.size() - 1);
	}

	// Many meshes have colors, some of them black, that the original doesn't use.
	bool uses_colors(const formats::NifMesh& mesh, const Properties& properties) const
	{
		for (const uint32_t index : mesh.extra_data)
		{
			const formats::NifExtraData* const data = file->find<formats::NifExtraData>(index);
			if (!data || data->name != "UseColoring") continue;
			if (const bool* const is_used = std::get_if<bool>(&data->value); is_used && *is_used) return true;
		}
		for (const uint32_t index : properties)
		{
			if (const formats::NifVertexColors* const colors = file->find<formats::NifVertexColors>(index)) return colors->are_used();
		}
		return false;
	}

	void add_mesh(const formats::NifMesh& source, std::optional<uint32_t> parent, const Properties& properties)
	{
		const formats::NifMeshData* const data = file->find<formats::NifMeshData>(source.data);
		if (!data || data->positions.empty() || data->triangles.empty()) return;
		Mesh mesh{.name = source.name, .material_name = source.material_name, .node = 0, .vertices = std::vector<Vertex>(data->positions.size()), .skinning = {}, .bones = {}, .indices = {}, .material = read_material(properties)};
		const bool has_colors = !data->colors.empty() && uses_colors(source, properties);
		for (std::size_t i = 0; i < mesh.vertices.size(); i++)
		{
			Vertex& vertex = mesh.vertices[i];
			vertex.position = glm::make_vec3(data->positions[i].data());
			vertex.normal = data->normals.empty() ? glm::vec3(0.0f) : glm::make_vec3(data->normals[i].data());
			vertex.uv = data->uv_sets.empty() ? glm::vec2(0.0f) : glm::make_vec2(data->uv_sets[0][i].data());
			vertex.second_uv = data->uv_sets.size() < 2 ? vertex.uv : glm::make_vec2(data->uv_sets[1][i].data());
			vertex.color = has_colors ? glm::make_vec4(data->colors[i].data()) : glm::vec4(1.0f);
			vertex.tangent = glm::vec4(0.0f);
			if (!data->tangents.empty())
			{
				const glm::vec3 tangent = glm::make_vec3(data->tangents[i].data());
				const glm::vec3 bitangent = glm::make_vec3(data->bitangents[i].data());
				vertex.tangent = glm::vec4(tangent, glm::dot(glm::cross(vertex.normal, tangent), bitangent) < 0.0f ? -1.0f : 1.0f);
			}
		}
		mesh.indices.reserve(data->triangles.size() * 3);
		for (const std::array<uint16_t, 3>& triangle : data->triangles) mesh.indices.insert(mesh.indices.end(), triangle.begin(), triangle.end());
		const formats::NifSkin* const skin = file->find<formats::NifSkin>(source.skin);
		if (skin) pending_skins.emplace_back(model.meshes.size(), skin);
		// its own place is like that of a node
		else mesh.node = add_node(source, parent);
		model.meshes.push_back(std::move(mesh));
	}

	// what tells how a value changes
	struct ValueSource
	{
		uint32_t interpolator = formats::no_block;
		// that it belongs to; may be null
		const formats::NifSequence* sequence = nullptr;
	};

	// If the file is an animated effect, the controller only has a placeholder, and the sequence has the real interpolator.
	ValueSource find_source(uint32_t usual, std::span<const std::string> names, std::string_view controller, std::string_view controller_id, std::string_view interpolator_id) const
	{
		if (usual != formats::no_block && !std::holds_alternative<std::monostate>(file->blocks[usual])) return {.interpolator = usual};
		ValueSource first;
		for (const formats::NifBlock& block : file->blocks)
		{
			const formats::NifSequence* const sequence = std::get_if<formats::NifSequence>(&block);
			if (!sequence) continue;
			const auto track = std::ranges::find_if(sequence->tracks, [&](const formats::NifSequence::Track& candidate) { return std::ranges::contains(names, candidate.node) && candidate.controller_type == controller && (controller_id.empty() || candidate.controller_id == controller_id) && (interpolator_id.empty() || candidate.interpolator_id == interpolator_id); });
			if (track == sequence->tracks.end()) continue;
			// models for what is destroyed also have a sequence for the time before
			const bool is_destruction = formats::to_lower(sequence->name) == "destruct";
			if (first.interpolator == formats::no_block || is_destruction) first = {.interpolator = track->interpolator, .sequence = sequence};
			if (is_destruction) break;
		}
		return first;
	}

	// a curve without keys that has the times
	static Curve make_curve(const ValueSource& source, const formats::NifController& controller)
	{
		// Whoever shows a sequence that isn't repeated stops at its end.
		if (source.sequence) return {.keys = {}, .repeats = true, .start_time = source.sequence->start_time, .stop_time = source.sequence->stop_time};
		return {.keys = {}, .repeats = controller.get_cycle() != formats::NifCycle::Clamp, .start_time = controller.start_time, .stop_time = controller.stop_time};
	}

	// the points of a spline, a few of which are enough; there may be several values one after the other
	std::vector<float> read_points(const formats::NifNumberSpline& spline) const
	{
		const auto* const points = file->find<formats::NifSplinePoints>(spline.points);
		const auto* const basis = file->find<formats::NifSplineBasis>(spline.basis);
		std::vector<float> values;
		if (!spline.curve || !points || !basis) return values;
		const std::size_t count = std::size_t(basis->point_count) * spline.value.size();
		if (points->points.size() < spline.curve->first_point + count) return values;
		values.reserve(count);
		for (std::size_t i = 0; i < count; i++) values.push_back(spline.curve->offset + float(points->points[spline.curve->first_point + i]) / 32767.0f * spline.curve->half_range);
		return values;
	}

	static void add_points(Curve& curve, const formats::NifNumberSpline& spline, std::span<const float> values, std::size_t first, std::size_t step)
	{
		const std::size_t count = values.size() / step;
		for (std::size_t i = 0; i < count; i++)
		{
			const float part = count > 1 ? float(i) / float(count - 1) : 0.0f;
			curve.keys.push_back({.time = spline.start_time + (spline.stop_time - spline.start_time) * part, .value = values[i * step + first]});
		}
	}

	std::optional<std::array<Curve, 3>> read_color_curves(const ValueSource& source, const formats::NifController& controller) const
	{
		const Curve empty = make_curve(source, controller);
		std::array<Curve, 3> curves{empty, empty, empty};
		if (const auto* const color = file->find<formats::NifPointInterpolator>(source.interpolator))
		{
			const auto* const keys = file->find<formats::NifPointKeys>(color->keys);
			for (std::size_t i = 0; i < curves.size(); i++)
			{
				curves[i].value = color->value[i];
				if (!keys) continue;
				curves[i].has_steps = keys->keys.kind == formats::NifTransformKeys::Kind::Constant;
				for (const auto& key : keys->keys.keys) curves[i].keys.push_back({.time = key.time, .value = key.value[i]});
			}
			return curves;
		}
		if (const auto* const spline = file->find<formats::NifNumberSpline>(source.interpolator); spline && spline->value.size() == curves.size())
		{
			const std::vector<float> values = read_points(*spline);
			for (std::size_t i = 0; i < curves.size(); i++)
			{
				curves[i].value = spline->value[i];
				add_points(curves[i], *spline, values, i, curves.size());
			}
			return curves;
		}
		return std::nullopt;
	}

	std::optional<Curve> read_curve(const ValueSource& source, const formats::NifController& controller) const
	{
		Curve curve = make_curve(source, controller);
		const uint32_t interpolator = source.interpolator;
		if (const auto* const number = file->find<formats::NifNumberInterpolator>(interpolator))
		{
			curve.value = number->value;
			if (const auto* const keys = file->find<formats::NifNumberKeys>(number->keys))
			{
				curve.has_steps = keys->keys.kind == formats::NifTransformKeys::Kind::Constant;
				for (const auto& key : keys->keys.keys) curve.keys.push_back({.time = key.time, .value = key.value});
			}
			return curve;
		}
		if (const auto* const activity = file->find<formats::NifSwitchInterpolator>(interpolator))
		{
			curve.value = activity->value ? 1.0f : 0.0f;
			curve.has_steps = true;
			if (const auto* const keys = file->find<formats::NifSwitchKeys>(activity->keys))
			{
				for (const formats::NifSwitchKeys::Key& key : keys->keys) curve.keys.push_back({.time = key.time, .value = key.value ? 1.0f : 0.0f});
			}
			return curve;
		}
		if (const auto* const spline = file->find<formats::NifNumberSpline>(interpolator); spline && spline->value.size() == 1)
		{
			curve.value = spline->value[0];
			add_points(curve, *spline, read_points(*spline), 0, 1);
			return curve;
		}
		return std::nullopt;
	}

	void add_particles(const PendingParticles& particles)
	{
		using Modifier = formats::NifParticleModifier;
		ParticleSystem system{.source = {.name = particles.source->name, .node = particles.node, .emitter_node = particles.node, .points = {}, .is_in_world = particles.source->is_in_world}, .material = read_material(particles.properties)};
		ParticleSource& source = system.source;
		const auto find_node = [&](uint32_t block)
		{
			const auto node = nodes.find(block);
			return node == nodes.end() ? particles.node : node->second;
		};
		bool has_emitter = false;
		for (const uint32_t index : particles.source->modifiers)
		{
			const Modifier* const modifier = file->find<Modifier>(index);
			if (!modifier) continue;
			if (const auto* const emitter = std::get_if<Modifier::Emitter>(&modifier->what))
			{
				// those with several are rare, and the first one tells what they look like
				if (std::exchange(has_emitter, true)) continue;
				source.emitter_node = find_node(emitter->object);
				source.shape = ParticleSource::Shape(emitter->shape);
				source.size = glm::make_vec3(emitter->size.data());
				source.speed = glm::make_vec2(emitter->speed.data());
				source.declination = glm::make_vec2(emitter->declination.data());
				source.planar_angle = glm::make_vec2(emitter->planar_angle.data());
				source.radius = glm::make_vec2(emitter->radius.data());
				source.seconds = glm::make_vec2(emitter->seconds.data());
				source.color = glm::make_vec4(emitter->color.data());
				for (const uint32_t mesh_index : emitter->meshes)
				{
					const formats::NifMesh* const mesh = file->find<formats::NifMesh>(mesh_index);
					const formats::NifMeshData* const mesh_data = mesh ? file->find<formats::NifMeshData>(mesh->data) : nullptr;
					if (!mesh_data) continue;
					const glm::mat4 place = to_matrix(to_pose(mesh->transform));
					for (const formats::Float3& point : mesh_data->positions) source.points.push_back(glm::vec3(place * glm::vec4(glm::make_vec3(point.data()), 1.0f)));
				}
			}
			else if (!modifier->is_active) continue;
			else if (const auto* const color = std::get_if<Modifier::Color>(&modifier->what))
			{
				const auto* const keys = file->find<formats::NifColorKeys>(color->keys);
				if (!keys) continue;
				for (const auto& key : keys->keys.keys) source.color_keys.push_back({.time = key.time, .color = glm::make_vec4(key.value.data())});
			}
			else if (const auto* const change = std::get_if<Modifier::GrowFade>(&modifier->what))
			{
				source.grow_seconds = change->grow;
				source.fade_seconds = change->fade;
			}
			else if (const auto* const rotation = std::get_if<Modifier::Rotation>(&modifier->what))
			{
				source.angle = glm::make_vec2(rotation->angle.data());
				source.spin = glm::make_vec2(rotation->speed.data());
				source.has_random_spin = rotation->has_random_sign;
			}
			else if (const auto* const gravity = std::get_if<Modifier::Gravity>(&modifier->what)) source.gravities.push_back({.node = find_node(gravity->object), .axis = glm::make_vec3(gravity->axis.data()), .strength = gravity->strength, .decay = gravity->decay, .is_spherical = gravity->is_spherical, .turbulence = gravity->turbulence});
			else if (const auto* const drag = std::get_if<Modifier::Drag>(&modifier->what)) source.drags.push_back({.node = find_node(drag->object), .axis = glm::make_vec3(drag->axis.data()), .part = drag->part});
		}
		if (!has_emitter) return;
		// a file could have a circle of them
		uint32_t index = particles.source->controller;
		for (int i = 0; i < max_depth && index != formats::no_block; i++)
		{
			const formats::NifController* const controller = file->find<formats::NifController>(index);
			if (!controller) break;
			index = controller->next;
			if (controller->kind != formats::NifController::Kind::Emitter) continue;
			constexpr std::string_view type = "NiPSysEmitterCtlr";
			const std::span<const std::string> name(&source.name, 1);
			if (std::optional<Curve> rate = read_curve(find_source(controller->interpolator, name, type, {}, "BirthRate"), *controller)) source.rate = std::move(*rate);
			if (std::optional<Curve> activity = read_curve(find_source(controller->visibility, name, type, {}, "EmitterActive"), *controller)) source.activity = std::move(*activity);
			break;
		}
		std::ranges::stable_sort(source.color_keys, {}, &ParticleSource::ColorKey::time);
		for (Curve* const curve : {&source.rate, &source.activity}) std::ranges::stable_sort(curve->keys, {}, &Curve::Key::time);
		model.particles.push_back(std::move(system));
	}

	void connect(Mesh& mesh, const formats::NifSkin& skin) const
	{
		const formats::NifSkinData* const data = file->find<formats::NifSkinData>(skin.data);
		if (!data || data->bones.size() != skin.bones.size() || data->bones.empty()) throw formats::FormatError(std::format("The mesh \"{}\" has no valid bones", mesh.name));
		std::vector<std::vector<std::pair<float, uint16_t>>> influences(mesh.vertices.size());
		for (std::size_t i = 0; i < data->bones.size(); i++)
		{
			const auto node = nodes.find(skin.bones[i]);
			if (node == nodes.end()) throw formats::FormatError(std::format("A bone of the mesh \"{}\" isn't a part of the model", mesh.name));
			mesh.bones.push_back({.node = node->second, .from_mesh = to_matrix(to_pose(data->bones[i].transform))});
			for (const formats::NifSkinData::Weight& weight : data->bones[i].weights)
			{
				if (weight.vertex >= influences.size()) throw formats::FormatError(std::format("A bone of the mesh \"{}\" moves a vertex that doesn't exist", mesh.name));
				if (weight.weight > 0.0f) influences[weight.vertex].emplace_back(weight.weight, uint16_t(i));
			}
		}
		mesh.skinning.resize(mesh.vertices.size());
		for (std::size_t i = 0; i < influences.size(); i++)
		{
			// the strongest ones
			std::vector<std::pair<float, uint16_t>>& vertex = influences[i];
			std::ranges::sort(vertex, std::greater());
			vertex.resize(std::min(vertex.size(), weights_per_vertex));
			float sum = 0.0f;
			for (const auto& [weight, bone] : vertex) sum += weight;
			Skinning& skinning = mesh.skinning[i];
			if (sum <= 0.0f || !std::isfinite(sum)) skinning.weights[0] = 1.0f;
			else
			{
				for (std::size_t j = 0; j < vertex.size(); j++)
				{
					skinning.weights[j] = vertex[j].first / sum;
					skinning.bones[j] = vertex[j].second;
				}
			}
		}
	}

	std::optional<Texture> load_texture(const std::optional<formats::NifTexturing::Map>& map)
	{
		if (!map) return std::nullopt;
		const formats::NifTexture* const source = file->find<formats::NifTexture>(map->texture);
		if (!source) return std::nullopt;
		Texture texture{.name = {}, .pixels = nullptr, .repeats_u = !map->clamps_u(), .repeats_v = !map->clamps_v()};
		if (source->file_name.empty())
		{
			const formats::NifPixels* const pixels = file->find<formats::NifPixels>(source->pixels);
			if (!pixels) return std::nullopt;
			texture.name = std::format("{}#{}", file_name, source->pixels);
			texture.pixels = std::make_shared<const formats::NifPixels>(*pixels);
			return texture;
		}
		texture.name = TextureCache::to_file_name(source->file_name);
		texture.pixels = textures.load(texture.name);
		return texture.pixels ? std::optional(std::move(texture)) : std::nullopt;
	}

	// The files of characters only have the name of the color texture (..._DM). The others are named alike.
	std::optional<Texture> load_related_texture(const std::optional<Texture>& color, std::string_view ending)
	{
		constexpr std::string_view color_ending = "_dm.nif";
		if (!color || !color->name.ends_with(color_ending)) return std::nullopt;
		Texture texture = *color;
		texture.name.replace(texture.name.size() - color_ending.size(), color_ending.size(), std::format("_{}.nif", ending));
		texture.pixels = textures.load(texture.name);
		return texture.pixels ? std::optional(std::move(texture)) : std::nullopt;
	}

	void read_changes(MaterialChanges& changes, uint32_t property) const
	{
		using Kind = formats::NifController::Kind;
		const formats::NifObject* object = file->find<formats::NifMaterial>(property);
		if (!object) object = file->find<formats::NifTexturing>(property);
		const auto names = owners.find(property);
		if (!object || names == owners.end()) return;
		uint32_t index = object->controller;
		for (int i = 0; i < max_depth && index != formats::no_block; i++)
		{
			const formats::NifController* const controller = file->find<formats::NifController>(index);
			if (!controller) break;
			index = controller->next;
			constexpr uint32_t emissive = 3;
			if (controller->kind == Kind::Alpha) changes.opacity = read_curve(find_source(controller->interpolator, names->second, "NiAlphaController", {}, {}), *controller);
			else if (controller->kind == Kind::MaterialColor && controller->target == emissive) changes.emission = read_color_curves(find_source(controller->interpolator, names->second, "NiMaterialColorController", "SELF_ILLUM", {}), *controller);
			else if (controller->kind == Kind::TextureTransform && controller->texture_slot < changes.pictures.size())
			{
				constexpr std::array<std::string_view, 5> steps{"TT_TRANSLATE_U", "TT_TRANSLATE_V", "TT_ROTATE", "TT_SCALE_U", "TT_SCALE_V"};
				MaterialChanges::Picture& picture = changes.pictures[controller->texture_slot];
				const std::array<std::optional<Curve>*, steps.size()> targets{&picture.offset_u, &picture.offset_v, &picture.angle, &picture.scale_u, &picture.scale_v};
				if (controller->target >= steps.size()) continue;
				*targets[controller->target] = read_curve(find_source(controller->interpolator, names->second, "NiTextureTransformController", std::format("0-{}-{}", controller->texture_slot, steps[controller->target]), {}), *controller);
			}
		}
	}

	Material read_material(const Properties& properties)
	{
		Material material;
		const auto find_property = [&]<class T>() -> const T*
		{
			for (const uint32_t index : properties)
			{
				if (const T* const property = file->find<T>(index)) return property;
			}
			return nullptr;
		};
		if (const auto* const texturing = find_property.template operator()<formats::NifTexturing>())
		{
			material.color = load_texture(texturing->base);
			material.normal = load_texture(texturing->normal);
			material.specular = load_texture(texturing->gloss);
			material.glow = load_texture(texturing->glow);
			material.shade = load_texture(texturing->dark);
			material.detail = load_texture(texturing->detail);
			material.has_second_shade = texturing->dark && texturing->dark->get_uv_set() == 1;
			material.has_second_detail = texturing->detail && texturing->detail->get_uv_set() == 1;
			const std::array maps{&texturing->base, &texturing->dark, &texturing->detail};
			for (std::size_t i = 0; i < maps.size(); i++)
			{
				if (const std::optional<formats::NifTexturing::Map>& map = *maps[i]) material.places[i] = {.offset = glm::make_vec2(map->offset.data()), .scale = glm::make_vec2(map->scale.data()), .angle = map->angle, .center = glm::make_vec2(map->center.data())};
			}
			if (texturing->normal && !material.normal) material.normal = load_related_texture(material.color, "nm");
			if (texturing->gloss && !material.specular) material.specular = load_related_texture(material.color, "sm");
		}
		if (const auto* const colors = find_property.template operator()<formats::NifMaterial>())
		{
			material.specular_color = glm::make_vec3(colors->specular.data());
			material.emission = glm::make_vec3(colors->emissive.data());
			material.glossiness = colors->glossiness;
			material.opacity = colors->alpha;
		}
		const auto* const specular = find_property.template operator()<formats::NifSpecular>();
		if (!specular || !specular->is_enabled) material.specular_color = glm::vec3(0.0f);
		if (const auto* const alpha = find_property.template operator()<formats::NifAlpha>())
		{
			if (alpha->is_blended()) material.blend = alpha->is_additive() ? Material::Blend::Additive : alpha->is_filter() ? Material::Blend::Filter : Material::Blend::Alpha;
			material.ignores_alpha = !alpha->uses_alpha();
			if (alpha->is_tested()) material.alpha_threshold = float(alpha->threshold) / 255.0f;
		}
		if (const auto* const stencil = find_property.template operator()<formats::NifStencil>()) material.is_two_sided = stencil->is_two_sided();
		if (const auto* const depth = find_property.template operator()<formats::NifDepth>()) material.writes_depth = depth->is_written();
		// only the ones that count
		const auto read_first = [&]<class T>()
		{
			const auto property = std::ranges::find_if(properties, [&](uint32_t index) { return file->find<T>(index) != nullptr; });
			if (property != properties.end()) read_changes(material.changes, *property);
		};
		read_first.template operator()<formats::NifMaterial>();
		read_first.template operator()<formats::NifTexturing>();
		return material;
	}
};

void add_roots(Builder& builder, const formats::NifFile& file, std::string_view name)
{
	for (const uint32_t root : file.roots)
	{
		const formats::NifAsset* const asset = file.find<formats::NifAsset>(root);
		builder.add(file, name, asset ? asset->root : root);
	}
}

// a path relative to another file, like those in KFM files
std::string resolve_path(std::string_view file_name, std::string_view relative)
{
	std::string path(file_name.substr(0, file_name.find_last_of("/\\") + 1));
	while (relative.starts_with(".\\") || relative.starts_with("./")) relative.remove_prefix(2);
	return path + std::string(relative);
}

formats::NifFile read_file(const formats::GameFiles& files, std::string_view name)
{
	const formats::GameFiles::Entry* const entry = files.find(name);
	if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", name));
	return formats::read_nif(files.read(*entry));
}

void append_animations(std::vector<Animation>& animations, std::vector<Animation> more)
{
	animations.insert(animations.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
}

// the name of a file without directories and ending
std::string_view get_stem(std::string_view name)
{
	name.remove_prefix(name.find_last_of("/\\") + 1);
	return name.substr(0, name.rfind('.'));
}

// the nodes that carry a part of a character; none if it moves with its own bones
std::vector<uint32_t> find_carriers(const Model& model, const formats::CharacterCatalog& catalog, std::string_view character_name, std::string_view mesh_name)
{
	std::vector<uint32_t> carriers;
	const formats::CharacterCatalog::Template* const character = catalog.find_template(get_stem(character_name));
	if (!character) return carriers;
	for (const formats::CharacterCatalog::Template::Part& part : character->parts)
	{
		if (formats::to_lower(part.mesh) != formats::to_lower(get_stem(mesh_name))) continue;
		for (const formats::CharacterCatalog::Slot& slot : catalog.prototypes[character->prototype].slots)
		{
			if (slot.name != part.slot || slot.bone.empty()) continue;
			if (const std::optional<uint32_t> bone = model.find_node(slot.bone)) carriers.push_back(*bone);
		}
	}
	return carriers;
}

// The skeleton for a file with a part of a character, which only has the names of its bones. Such files are in the directory "Meshes" next to it.
std::optional<std::string> find_skeleton(const formats::GameFiles& files, const formats::NifFile& file, std::string_view lower_name)
{
	constexpr std::string_view mesh_directory = "/meshes/";
	const std::size_t directory = lower_name.rfind(mesh_directory);
	const bool has_skin = std::ranges::any_of(file.blocks, [](const formats::NifBlock& block) { return std::holds_alternative<formats::NifSkin>(block); });
	if (directory == std::string_view::npos || !has_skin) return std::nullopt;
	std::string skeleton = std::string(lower_name.substr(0, directory)) + "/skeleton.nif";
	return files.find(skeleton) ? std::optional(std::move(skeleton)) : std::nullopt;
}

// what a character wears instead of its usual parts
class Clothes
{
public:
	Clothes(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, std::string_view character_name, const Outfit& outfit)
	{
		const formats::CharacterCatalog::Template* const character = catalog.find_template(get_stem(character_name));
		if (!character) return;
		const formats::CharacterCatalog::Prototype& prototype = catalog.prototypes[character->prototype];
		for (const auto& [slot_name, mesh] : outfit)
		{
			const auto slot = std::ranges::find(prototype.slots, slot_name, &formats::CharacterCatalog::Slot::name);
			Piece piece = find_piece(files, catalog, prototype.name, mesh);
			if (slot == prototype.slots.end() || piece.file.empty()) continue;
			piece.bone = slot->bone;
			pieces.push_back(std::move(piece));
			for (const formats::CharacterCatalog::Template::Part& part : character->parts)
			{
				if (part.slot == slot_name && !part.mesh.empty()) replaced.push_back(formats::to_lower(part.mesh));
			}
		}
	}

	bool replaces(std::string_view mesh) const { return std::ranges::contains(replaced, formats::to_lower(get_stem(mesh))); }

	void add_to(const formats::GameFiles& files, TextureCache& textures, Model& model, Builder& builder) const
	{
		for (const Piece& piece : pieces)
		{
			const std::optional<uint32_t> carrier = piece.bone.empty() ? std::nullopt : model.find_node(piece.bone);
			if (!piece.bone.empty() && !carrier) continue;
			const formats::NifFile file = read_file(files, piece.file);
			const std::size_t first = model.meshes.size();
			for (const uint32_t root : file.roots) builder.add(file, piece.file, root, carrier);
			for (std::size_t i = first; i < model.meshes.size() && !piece.texture.empty(); i++) change_textures(model.meshes[i].material, piece, textures);
		}
	}

private:
	struct Piece
	{
		std::string file;
		// that carries it; empty if it moves with its own bones
		std::string bone;
		// If it has other textures than its shape: what the names of the usual ones and of its own begin with. Empty otherwise.
		std::string shape;
		std::string texture;
	};

	std::vector<Piece> pieces;
	std::vector<std::string> replaced;

	static std::string find_file(const formats::GameFiles& files, const std::string& prototype, const std::string& mesh)
	{
		for (const std::string& path : {std::format("win32/characters/{}/meshes/{}.nif", prototype, mesh), std::format("win32/characters/attachables/{}.nif", mesh)})
		{
			if (!mesh.empty() && files.find(path)) return formats::to_lower(path);
		}
		return {};
	}

	static Piece find_piece(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, const std::string& prototype, const std::string& mesh)
	{
		const std::string_view prefix = prototype.ends_with("Female") ? "F_" : "M_";
		for (const std::string& name : {std::string(prefix) + mesh, mesh})
		{
			if (std::string file = find_file(files, prototype, name); !file.empty()) return {.file = std::move(file), .bone = {}, .shape = {}, .texture = {}};
			// some have the shape of another one
			const auto known = catalog.meshes.find(formats::to_lower(name));
			if (known == catalog.meshes.end()) continue;
			if (std::string file = find_file(files, prototype, known->second.shape); !file.empty()) return {.file = std::move(file), .bone = {}, .shape = known->second.shape, .texture = known->second.texture};
		}
		return {};
	}

	// gives a mesh with the textures of its shape its own ones
	static void change_textures(Material& material, const Piece& piece, TextureCache& textures)
	{
		const std::string usual = TextureCache::to_file_name(piece.shape + "_");
		const std::string start = usual.substr(0, usual.rfind('.'));
		for (std::optional<Texture>* const texture : {&material.color, &material.normal, &material.specular, &material.glow})
		{
			if (!*texture || !(*texture)->name.starts_with(start)) continue;
			Texture other = **texture;
			// the ending tells which one it is
			other.name = TextureCache::to_file_name(piece.texture + "_" + other.name.substr(start.size()));
			other.pixels = textures.load(other.name);
			if (other.pixels) *texture = std::move(other);
		}
	}

};

// Those that the catalog has for the weapon or profession of the character. Its own one comes first; it is empty if the animations are in the file of the character.
std::vector<std::string> find_animation_files(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, std::string_view name, const std::string& own_file)
{
	std::vector<std::string> animation_files;
	if (!own_file.empty()) animation_files.push_back(own_file);
	const std::string_view short_name = name.substr(name.find_last_of('/') + 1);
	const formats::CharacterCatalog::Template* const character = catalog.find_template(short_name.substr(0, short_name.find_last_of('.')));
	if (!character) return animation_files;
	const formats::CharacterCatalog::Prototype& prototype = catalog.prototypes[character->prototype];
	for (const formats::CharacterCatalog::AnimationFile& file : prototype.animation_files)
	{
		// the faces while they talk
		if (formats::to_lower(file.name).contains("lipsync")) continue;
		std::string path = std::format("{}{}/{}", character_directory, prototype.name, file.name);
		const bool fits = ((file.sub_classes & 1u) != 0 || (file.sub_classes & character->sub_classes) != 0);
		if (fits && files.find(path) && formats::normalize_path(path) != formats::normalize_path(own_file)) animation_files.push_back(std::move(path));
	}
	return animation_files;
}

AnimatedModel load_character(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, const formats::NifFile& file, const formats::NifTemplate& character, std::string_view name, TextureCache& textures, const Outfit& outfit)
{
	const Clothes clothes(files, catalog, name, outfit);
	AnimatedModel result;
	Builder builder(result.model, textures);
	bool has_skeleton = false;
	for (const uint32_t part : character.parts)
	{
		const formats::NifTemplateSkeleton* const skeleton = file.find<formats::NifTemplateSkeleton>(part);
		if (!skeleton) continue;
		builder.add(file, name, skeleton->root);
		has_skeleton = true;
	}
	std::string own_animation_file;
	// kinds of characters that many have in common keep their skeleton and animations in files of their own
	for (const uint32_t part : character.parts)
	{
		const formats::NifTemplateActor* const actor = file.find<formats::NifTemplateActor>(part);
		if (!actor || has_skeleton) continue;
		const std::string actor_name = std::string(character_directory) + actor->name;
		const formats::GameFiles::Entry* const entry = files.find(actor_name);
		if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", actor_name));
		const formats::KfmFile kfm = formats::read_kfm(files.read(*entry));
		const std::string skeleton_name = resolve_path(actor_name, kfm.skeleton_file);
		const formats::NifFile skeleton = read_file(files, skeleton_name);
		for (const uint32_t root : skeleton.roots) builder.add(skeleton, skeleton_name, root);
		own_animation_file = actor_name;
	}
	result.animation_files = find_animation_files(files, catalog, name, own_animation_file);
	for (const uint32_t part : character.parts)
	{
		const formats::NifTemplateMesh* const mesh = file.find<formats::NifTemplateMesh>(part);
		if (!mesh || clothes.replaces(mesh->name)) continue;
		const std::vector<uint32_t> carriers = find_carriers(result.model, catalog, name, mesh->name);
		if (carriers.empty()) builder.add(file, name, mesh->root);
		for (const uint32_t carrier : carriers) builder.add(file, name, mesh->root, carrier);
	}
	clothes.add_to(files, textures, result.model, builder);
	append_animations(result.animations, read_animations(file));
	return result;
}
} // namespace

std::vector<Animation> load_animations(const formats::GameFiles& files, std::string_view kfm_name)
{
	const formats::GameFiles::Entry* const entry = files.find(kfm_name);
	if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", kfm_name));
	std::vector<std::string> animation_files;
	for (const formats::KfmFile::Animation& animation : formats::read_kfm(files.read(*entry)).animations)
	{
		if (!std::ranges::contains(animation_files, formats::to_lower(animation.file))) animation_files.push_back(formats::to_lower(animation.file));
	}
	std::vector<Animation> animations;
	for (const std::string& animation_file : animation_files) append_animations(animations, read_animations(read_file(files, resolve_path(kfm_name, animation_file))));
	return animations;
}

std::map<std::string, std::vector<Animation>> load_dialog_animations(const formats::GameFiles& files, std::string_view name)
{
	const formats::NifFile file = read_file(files, name);
	std::map<std::string, std::vector<Animation>> animations;
	for (const uint32_t root : file.roots)
	{
		const formats::NifSequence* const sequence = file.find<formats::NifSequence>(root);
		// the file that it comes from is told right after it
		const formats::NifExtraData* const source = file.find<formats::NifExtraData>(root + 1);
		const std::string* const path = source ? std::get_if<std::string>(&source->value) : nullptr;
		if (!sequence || !path) continue;
		const std::string normal_path = formats::normalize_path(*path);
		animations[normal_path.substr(0, normal_path.find('/'))].emplace_back(file, *sequence);
	}
	return animations;
}

formats::CharacterCatalog load_character_catalog(const formats::GameFiles& files)
{
	const formats::GameFiles::Entry* const entry = files.find(catalog_file);
	if (!entry) throw std::runtime_error(std::format("The game has no file \"{}\"", catalog_file));
	return formats::read_character_catalog(files.read(*entry));
}

Model build_model(const formats::NifFile& file, std::string_view name, TextureCache& textures)
{
	Model model;
	Builder builder(model, textures);
	add_roots(builder, file, name);
	return model;
}

Model build_model(const formats::NifFile& file, uint32_t root, std::string_view name, TextureCache& textures)
{
	Model model;
	Builder(model, textures).add(file, name, root);
	return model;
}

AnimatedModel load_model_alone(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, std::string_view name, TextureCache& textures, const Outfit& outfit)
{
	const formats::NifFile file = read_file(files, name);
	std::string key = formats::to_lower(name);
	std::ranges::replace(key, '\\', '/');
	for (const uint32_t root : file.roots)
	{
		if (const formats::NifTemplate* const character = file.find<formats::NifTemplate>(root)) return load_character(files, catalog, file, *character, key, textures, outfit);
	}
	AnimatedModel result;
	Builder builder(result.model, textures);
	if (const std::optional<std::string> skeleton_name = find_skeleton(files, file, key))
	{
		const formats::NifFile skeleton = read_file(files, *skeleton_name);
		for (const uint32_t root : skeleton.roots) builder.add(skeleton, *skeleton_name, root);
	}
	add_roots(builder, file, key);
	result.animations = read_animations(file);
	result.movements = read_own_movements(file);
	return result;
}

AnimatedModel load_model(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, std::string_view name, TextureCache& textures)
{
	AnimatedModel result = load_model_alone(files, catalog, name, textures);
	for (const std::string& animation_file : result.animation_files) append_animations(result.animations, load_animations(files, animation_file));
	return result;
}
} // namespace model
