#include "render/model_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <optional>

#include "profile/profile.hpp"
#include "render/blending.hpp"
#include "render/frustum.hpp"

namespace render
{
namespace
{
constexpr vk::BufferUsageFlags shader_buffer_usage = vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress;
constexpr vk::ShaderStageFlags push_constant_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;

// All of these are laid out like in model_common.slang.

struct GpuSkinning
{
	std::array<uint16_t, model::weights_per_vertex> bones;
	std::array<uint16_t, model::weights_per_vertex> weights;
};
static_assert(sizeof(GpuSkinning) == 16);

using GpuTransform = std::array<glm::vec4, 3>;

struct GpuMaterial
{
	vkte::ImageHandle color;
	vkte::ImageHandle normal;
	vkte::ImageHandle specular;
	vkte::ImageHandle glow;
	vkte::ImageHandle shade;
	vkte::ImageHandle detail;
	glm::vec3 specular_color;
	float glossiness;
	glm::vec3 emission;
	float opacity;
	float alpha_threshold;
	uint32_t has_soft_normals;
	// 1: shade, 2: detail
	uint32_t second_coordinates;
	uint32_t is_additive;
};
static_assert(sizeof(vkte::ImageHandle) == 8);
static_assert(sizeof(GpuMaterial) == 96);

struct GpuGroundLayer
{
	vkte::ImageHandle color;
	vkte::ImageHandle normal;
	float tiling;
	uint32_t mask_channel;
};

struct GpuGround
{
	std::array<vkte::ImageHandle, 2> masks;
	vkte::ImageHandle normal;
	uint32_t layer_count;
	std::array<GpuGroundLayer, model::max_ground_layers> layers;
};
static_assert(sizeof(GpuGround) == 28 + 24 * model::max_ground_layers);

// laid out like in scene_common.slang
struct GpuScene
{
	glm::mat4 view_projection;
	glm::vec3 camera_position;
	glm::vec3 sun_direction;
	glm::vec3 sun_color;
	glm::vec3 sky_light;
	glm::vec3 ground_light;
	glm::vec3 horizon_color;
	glm::vec3 zenith_color;
	float fog_density;
	float seconds;
	vkte::ImageHandle sky;
	float sky_rotation;
	vkte::BufferHandle lamps;
	vkte::BufferHandle lamp_tiles;
	glm::vec2 tile_scale;
	vkte::ImageHandle behind;
	vkte::ImageHandle depth;
	vkte::ImageHandle occlusion;
	glm::vec2 depth_terms;
	glm::vec2 pixel_size;
	float shadow_distance;
	vkte::ImageHandle shadows;
	std::array<glm::vec3, 3> shadow_axes;
	// for each cascade
	glm::vec4 cascade_scales;
	std::array<glm::vec4, 2> cascade_starts;
	glm::vec4 cascade_depth_scales;
	glm::vec4 cascade_depth_starts;
	glm::vec4 cascade_texel_sizes;
	glm::vec4 cascade_biases;
	glm::vec4 cascade_ends;
};
static_assert(sizeof(GpuScene) == 408);
static_assert(cascade_count == 4);
static_assert(sizeof(Lamp) == 32);
// There is a bit for each in a tile of the screen.
constexpr std::size_t max_lamps = 32;
// like in scene_common.slang
constexpr std::size_t lamp_columns = 32;
constexpr std::size_t lamp_rows = 18;

struct PushConstants
{
	vkte::BufferHandle scene;
	vkte::BufferHandle vertices;
	vkte::BufferHandle skinning;
	vkte::BufferHandle instances;
	vkte::BufferHandle bones;
	vkte::BufferHandle materials;
	uint32_t material;
	uint32_t cascade;
	vkte::BufferHandle material_states;
};
static_assert(sizeof(vkte::BufferHandle) == 8);
static_assert(sizeof(PushConstants) == 64);

GpuTransform to_gpu(const glm::mat4& matrix)
{
	const glm::mat4 rows = glm::transpose(matrix);
	return {rows[0], rows[1], rows[2]};
}

// what a node in the world, and everything below it, has to be multiplied with so that it faces the camera without leaning over
glm::mat4 turn_to_camera(const glm::mat4& node, glm::vec3 camera_position)
{
	const glm::vec3 position(node[3]);
	const glm::vec2 way(camera_position - position);
	const float distance = glm::length(way);
	const float scale = glm::length(glm::vec3(node[0]));
	if (distance < 0.0001f || scale <= 0.0f) return glm::mat4(1.0f);
	const glm::vec3 up(0.0f, 0.0f, 1.0f);
	const glm::vec3 front(way / distance, 0.0f);
	const glm::mat4 turned(glm::vec4(glm::cross(up, front) * scale, 0.0f), glm::vec4(up * scale, 0.0f), glm::vec4(front * scale, 0.0f), glm::vec4(position, 1.0f));
	return turned * glm::inverse(node);
}

// Which lamps shine into which tile of the screen, row by row from above. The sides of a tile are planes through the camera.
std::vector<uint32_t> find_lamp_tiles(std::span<const Lamp> lamps, const glm::mat4& view_projection)
{
	const glm::mat4 rows = glm::transpose(view_projection);
	// for each lamp the first tile and the one after the last one in a direction
	const auto find_range = [&](const Lamp& lamp, const glm::vec4& axis, std::size_t count)
	{
		// how far it is to the right of a border
		const auto get_distance = [&](std::size_t border)
		{
			const glm::vec4 plane = axis - rows[3] * (2.0f * float(border) / float(count) - 1.0f);
			return glm::dot(plane, glm::vec4(lamp.position, 1.0f)) / glm::length(glm::vec3(plane));
		};
		std::size_t first = 0;
		std::size_t end = count;
		while (first < count && get_distance(first + 1) > lamp.outer_radius) first++;
		while (end > first && get_distance(end - 1) < -lamp.outer_radius) end--;
		return std::pair(first, end);
	};
	std::vector<uint32_t> tiles(lamp_columns * lamp_rows, 0);
	for (std::size_t i = 0; i < lamps.size(); i++)
	{
		const auto [left, right] = find_range(lamps[i], rows[0], lamp_columns);
		// the second axis points up
		const auto [top, bottom] = find_range(lamps[i], -rows[1], lamp_rows);
		for (std::size_t y = top; y < bottom; y++)
		{
			for (std::size_t x = left; x < right; x++) tiles[y * lamp_columns + x] |= uint32_t(1) << i;
		}
	}
	return tiles;
}

void bind_depth_pipeline(vkte::Engine& engine, vk::CommandBuffer cb, vkte::PipelineHandle pipeline, bool has_fragment_shader)
{
	engine.bind(cb, pipeline);
	// the one of the last pipeline would stay
	if (!has_fragment_shader) cb.bindShadersEXT(vk::ShaderStageFlagBits::eFragment, vk::ShaderEXT());
}

template<class T>
vkte::BufferHandle add_buffer(vkte::MemoryManager& memory_manager, Uploads& uploads, const std::string& name, const std::vector<T>& data, vk::BufferUsageFlags usage)
{
	const std::span<const std::byte> bytes = std::as_bytes(std::span(data));
	vkte::Buffer::Settings settings;
	settings.byte_size = bytes.size();
	settings.element_count = data.size();
	settings.usage_flags = usage;
	settings.queues = QueueFamilyFlags::Graphics;
	const vkte::BufferHandle buffer = memory_manager.add_bindless_buffer(name, settings);
	uploads.add(buffer, {bytes.begin(), bytes.end()});
	return buffer;
}
} // namespace

void ModelRenderer::declare_resources(vkte::ResourceDeclarations& declarations, vkte::MemoryManager&, const vkte::FrameSettings& frame_settings)
{
	using BlendMode = vkte::Pipeline::BlendMode;
	vkte::Pipeline::GraphicsSettings settings;
	settings.color_formats = {scene_format};
	settings.depth_format = scene_depth_format;
	settings.rasterization_samples = frame_settings.samples;
	settings.pcrs.emplace_back(push_constant_stages, 0, uint32_t(sizeof(PushConstants)));
	// in the order of Pass
	constexpr std::array<std::pair<const char*, BlendMode>, pass_count> passes{{{"ground.frag.slang", BlendMode::None}, {"model.frag.slang", BlendMode::None}, {"water.frag.slang", BlendMode::None}, {"model.frag.slang", BlendMode::AlphaBlend}, {"model.frag.slang", BlendMode::Additive}, {"force_field.frag.slang", BlendMode::Additive}, {"filter.frag.slang", BlendMode::Additive}}};
	for (std::size_t i = 0; i < pass_count; i++)
	{
		settings.shaders.clear();
		settings.shaders.emplace_back("model.vert.slang", vk::ShaderStageFlagBits::eVertex);
		settings.shaders.emplace_back(passes[i].first, vk::ShaderStageFlagBits::eFragment);
		settings.blend_mode = passes[i].second;
		pipelines[i] = declarations.add_pipeline(settings);
	}
	// what has no holes doesn't need a second shader
	settings.blend_mode = BlendMode::None;
	settings.color_formats.clear();
	for (const bool has_holes : {false, true})
	{
		for (const bool is_shadow : {false, true})
		{
			settings.depth_format = is_shadow ? shadow_format : scene_depth_format;
			settings.rasterization_samples = is_shadow ? vk::SampleCountFlagBits::e1 : frame_settings.samples;
			settings.shaders.clear();
			settings.shaders.emplace_back(is_shadow ? "model_shadow.vert.slang" : "model.vert.slang", vk::ShaderStageFlagBits::eVertex);
			if (has_holes) settings.shaders.emplace_back("model_shadow.frag.slang", vk::ShaderStageFlagBits::eFragment);
			(is_shadow ? shadow_pipelines : depth_pipelines)[has_holes ? 1 : 0] = declarations.add_pipeline(settings);
		}
	}
}

void ModelRenderer::set_sky(vkte::Engine& engine, Uploads& uploads, const std::optional<model::Texture>& texture)
{
	sky = find_texture(engine, uploads, texture, ColorSpace::Srgb);
}

void ModelRenderer::destruct(vkte::MemoryManager& memory_manager)
{
	clear_models(memory_manager);
	for (const Frame& frame : frames)
	{
		for (const FrameBuffer* const buffer : {&frame.scene, &frame.lamps, &frame.lamp_tiles, &frame.instances, &frame.bones, &frame.materials})
		{
			if (buffer->handle.valid()) memory_manager.destroy(buffer->handle);
		}
	}
}

vkte::ImageHandle ModelRenderer::find_texture(vkte::Engine& engine, Uploads& uploads, const std::optional<model::Texture>& texture, ColorSpace color_space)
{
	if (!texture) return {};
	// how it is repeated is a part of the image as well
	const std::string key = texture->name + (texture->repeats_u ? "" : "|u") + (texture->repeats_v ? "" : "|v");
	const auto [found, is_new] = textures.try_emplace({key, color_space});
	if (is_new) found->second = add_texture(engine, uploads, texture->name, *texture, color_space);
	return found->second;
}

uint32_t ModelRenderer::add_material(vkte::Engine& engine, Uploads& uploads, const model::Material& material)
{
	const GpuMaterial gpu_material{
		.color = find_texture(engine, uploads, material.color, ColorSpace::Srgb),
		.normal = find_texture(engine, uploads, material.normal, ColorSpace::Linear),
		.specular = find_texture(engine, uploads, material.specular, ColorSpace::Srgb),
		.glow = find_texture(engine, uploads, material.glow, ColorSpace::Srgb),
		.shade = find_texture(engine, uploads, material.shade, ColorSpace::Srgb),
		.detail = find_texture(engine, uploads, material.detail, ColorSpace::Srgb),
		// see water.frag.slang
		.specular_color = material.foam ? glm::vec3(std::max(*material.foam, 0.01f), 0.0f, 0.0f) : material.is_water ? glm::vec3(0.0f) : material.specular_color,
		.glossiness = material.glossiness,
		.emission = material.foam ? material.water_color : material.emission,
		.opacity = material.opacity,
		.alpha_threshold = material.alpha_threshold,
		.has_soft_normals = material.has_soft_normals ? 1u : 0u,
		.second_coordinates = (material.has_second_shade ? 1u : 0u) | (material.has_second_detail ? 2u : 0u),
		.is_additive = material.blend == model::Material::Blend::Additive ? 1u : 0u
	};
	const std::span<const std::byte> bytes = std::as_bytes(std::span(&gpu_material, 1));
	materials.data.insert(materials.data.end(), bytes.begin(), bytes.end());
	materials.has_changed = true;
	return materials.count++;
}

uint32_t ModelRenderer::add_ground(vkte::Engine& engine, Uploads& uploads, const model::Ground& ground)
{
	const auto [found, is_new] = ground_indices.try_emplace(&ground, grounds.count);
	if (!is_new) return found->second;
	GpuGround gpu_ground{.masks = {}, .normal = find_texture(engine, uploads, ground.normal, ColorSpace::Linear), .layer_count = uint32_t(std::min(ground.layers.size(), model::max_ground_layers)), .layers = {}};
	for (std::size_t i = 0; i < ground.masks.size(); i++) gpu_ground.masks[i] = find_texture(engine, uploads, ground.masks[i], ColorSpace::Linear);
	for (std::size_t i = 0; i < gpu_ground.layer_count; i++)
	{
		const model::Ground::Layer& layer = ground.layers[i];
		gpu_ground.layers[i] = {.color = find_texture(engine, uploads, layer.color, ColorSpace::Srgb), .normal = find_texture(engine, uploads, layer.normal, ColorSpace::Linear), .tiling = layer.tiling, .mask_channel = layer.mask_channel.value_or(0)};
	}
	const std::span<const std::byte> bytes = std::as_bytes(std::span(&gpu_ground, 1));
	grounds.data.insert(grounds.data.end(), bytes.begin(), bytes.end());
	grounds.has_changed = true;
	return grounds.count++;
}

uint32_t ModelRenderer::add_model(vkte::Engine& engine, Uploads& uploads, const model::Model& source, std::vector<MeshData> prepared)
{
	vkte::MemoryManager& memory_manager = engine.get_memory_manager();
	Model model;
	for (const model::Mesh& source_mesh : source.meshes)
	{
		Mesh mesh;
		MeshData& data = prepared.at(model.meshes.size());
		mesh.center = data.center;
		mesh.radius = data.radius;
		mesh.levels = std::move(data.levels);
		mesh.vertices = add_buffer(memory_manager, uploads, "model vertices", data.vertices, shader_buffer_usage);
		mesh.indices = add_buffer(memory_manager, uploads, "model indices", data.indices, vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress);
		if (!source_mesh.skinning.empty())
		{
			std::vector<GpuSkinning> skinning;
			skinning.reserve(source_mesh.skinning.size());
			for (const model::Skinning& vertex : source_mesh.skinning)
			{
				GpuSkinning& gpu_vertex = skinning.emplace_back(GpuSkinning{.bones = vertex.bones, .weights = {}});
				for (std::size_t i = 0; i < model::weights_per_vertex; i++) gpu_vertex.weights[i] = uint16_t(std::lround(vertex.weights[i] * 65535.0f));
			}
			mesh.skinning = add_buffer(memory_manager, uploads, "model skinning", skinning, shader_buffer_usage);
		}
		mesh.node = source_mesh.node;
		mesh.bones = source_mesh.bones;
		for (std::optional<uint32_t> node = source_mesh.node; node && source_mesh.bones.empty(); node = source.nodes[*node].parent)
		{
			if (source.nodes[*node].is_billboard) mesh.billboard = node;
		}
		const model::Material& material = source_mesh.material;
		mesh.material = material.ground ? add_ground(engine, uploads, *material.ground) : add_material(engine, uploads, material);
		if (material.ground) mesh.pass = Pass::Ground;
		else if (material.is_water || material.foam) mesh.pass = Pass::Water;
		else if (material.is_force_field) mesh.pass = Pass::ForceField;
		else if (material.blend == model::Material::Blend::Alpha) mesh.pass = Pass::Alpha;
		else if (material.blend == model::Material::Blend::Additive) mesh.pass = Pass::Additive;
		else if (material.blend == model::Material::Blend::Filter) mesh.pass = Pass::Filter;
		mesh.is_two_sided = material.is_two_sided;
		mesh.writes_depth = material.writes_depth;
		mesh.has_holes = !material.ground && material.alpha_threshold > 0.0f && material.color;
		model.meshes.push_back(std::move(mesh));
	}
	models.push_back(std::move(model));
	return uint32_t(models.size() - 1);
}

void ModelRenderer::clear_models(vkte::MemoryManager& memory_manager)
{
	for (const Model& model : models)
	{
		for (const Mesh& mesh : model.meshes)
		{
			for (const vkte::BufferHandle& buffer : {mesh.vertices, mesh.skinning, mesh.indices})
			{
				if (buffer.valid()) memory_manager.destroy(buffer);
			}
		}
	}
	for (const auto& [key, texture] : textures) memory_manager.destroy(texture);
	for (Table* const table : {&materials, &grounds})
	{
		if (table->buffer.valid()) memory_manager.destroy(table->buffer);
		*table = {};
	}
	ground_indices.clear();
	models.clear();
	textures.clear();
	sky = {};
	draws.clear();
	for (std::size_t i = 0; i < cascade_count; i++)
	{
		still_draws[i].clear();
		moving_draws[i].clear();
	}
}

void ModelRenderer::reserve(vkte::MemoryManager& memory_manager, FrameBuffer& buffer, const std::string& name, std::span<const std::byte> data) const
{
	buffer.data.assign(data.begin(), data.end());
	if (data.size() > buffer.byte_capacity)
	{
		if (buffer.handle.valid()) memory_manager.destroy(buffer.handle);
		buffer.byte_capacity = std::max(data.size(), buffer.byte_capacity * 2);
		vkte::Buffer::Settings settings;
		settings.byte_size = buffer.byte_capacity;
		settings.usage_flags = shader_buffer_usage;
		settings.location = vkte::MemoryLocation::HostVisible;
		settings.queues = QueueFamilyFlags::Graphics;
		buffer.handle = memory_manager.add_bindless_buffer(name, settings);
	}
}

void ModelRenderer::write_frame_data(vkte::Engine& engine)
{
	Frame& frame = frames[engine.get_current_frame()];
	for (FrameBuffer* const buffer : {&frame.scene, &frame.lamps, &frame.lamp_tiles, &frame.instances, &frame.bones, &frame.materials})
	{
		if (!buffer->data.empty()) engine.get_memory_manager().get_buffer(buffer->handle).update_data_bytes(buffer->data.data(), buffer->data.size());
	}
}

std::vector<ModelRenderer::Draw> ModelRenderer::collect_draws(Collection& collection, glm::vec3 camera_position, const Frustum& frustum, const Detail& detail, Selection selection, const std::function<void(glm::vec3 center, float radius)>& found_sphere) const
{
	const bool only_solid = selection != Selection::All;
	std::vector<Draw> collected;
	std::vector<std::pair<uint32_t, GpuInstance>> found;
	const float min_radius = detail.min_size;
	for (std::size_t i = 0; i < models.size(); i++)
	{
		if (collection.instances_by_model[i].empty()) continue;
		for (const Mesh& mesh : models[i].meshes)
		{
			if (only_solid && mesh.pass != Pass::Solid && mesh.pass != Pass::Ground) continue;
			found.clear();
			for (const ModelInstance* const instance : collection.instances_by_model[i])
			{
				if (only_solid && (!instance->casts_shadow || instance->is_still != (selection == Selection::Still))) continue;
				// bones already lead from the mesh into the model
				glm::mat4 transform = mesh.bones.empty() ? instance->transform * instance->nodes[mesh.node] : instance->transform;
				if (mesh.billboard) transform = turn_to_camera(instance->transform * instance->nodes[*mesh.billboard], camera_position) * transform;
				const float scale = std::max({glm::length(glm::vec3(transform[0])), glm::length(glm::vec3(transform[1])), glm::length(glm::vec3(transform[2]))});
				float radius = mesh.radius * scale;
				glm::vec3 center(transform * glm::vec4(mesh.center, 1.0f));
				if (!mesh.bones.empty())
				{
					// where it is depends on its pose, and there is some flesh around the bones
					glm::vec3 low(std::numeric_limits<float>::max());
					glm::vec3 high(std::numeric_limits<float>::lowest());
					for (const model::Bone& bone : mesh.bones)
					{
						const glm::vec3 place(transform * instance->nodes[bone.node][3]);
						low = glm::min(low, place);
						high = glm::max(high, place);
					}
					center = (low + high) * 0.5f;
					// the mesh may have another unit than the model
					const model::Bone& bone = mesh.bones.front();
					const float bone_scale = glm::length(glm::vec3((instance->nodes[bone.node] * bone.from_mesh)[0]));
					radius = glm::distance(low, high) * 0.5f + radius * bone_scale * 0.6f;
				}
				// such as the clouds that wander around a whole city
				constexpr float max_moving_radius = 150.0f;
				if (radius < min_radius || !frustum.touches_sphere(center, radius) || (selection == Selection::Moving && radius > max_moving_radius)) continue;
				if (found_sphere) found_sphere(center, radius);
				// the coarsest one that nobody can tell from the finest one
				const float max_error = detail.min_size > 0.0f ? detail.max_error : detail.max_error * std::max(glm::distance(center, camera_position) - radius, 0.0f);
				uint32_t level = 0;
				while (level + 1 < mesh.levels.size() && mesh.levels[level + 1].error * scale <= max_error) level++;
				uint32_t material_state = 0;
				if (const std::size_t number = std::size_t(&mesh - models[i].meshes.data()); number < instance->materials.size())
				{
					const model::MaterialState& state = instance->materials[number];
					GpuMaterialState& gpu_state = collection.materials.emplace_back(GpuMaterialState{.emission = state.emission, .opacity = state.opacity, .pictures = {}});
					for (std::size_t j = 0; j < state.pictures.size(); j++)
					{
						gpu_state.pictures[j * 2] = state.pictures[j].u;
						gpu_state.pictures[j * 2 + 1] = state.pictures[j].v;
					}
					material_state = uint32_t(collection.materials.size());
				}
				found.emplace_back(level, GpuInstance{.transform = to_gpu(transform), .first_bone = uint32_t(collection.bones.size()), .highlight = instance->highlight, .material_state = material_state});
				for (const model::Bone& bone : mesh.bones) collection.bones.push_back(to_gpu(instance->nodes[bone.node] * bone.from_mesh));
			}
			for (uint32_t level = 0; level < mesh.levels.size() && !found.empty(); level++)
			{
				const uint32_t first_instance = uint32_t(collection.instances.size());
				for (const auto& [wanted, instance] : found)
				{
					if (wanted == level) collection.instances.push_back(instance);
				}
				const uint32_t instance_count = uint32_t(collection.instances.size()) - first_instance;
				if (instance_count > 0) collected.push_back({.mesh = &mesh, .level = &mesh.levels[level], .first_instance = first_instance, .instance_count = instance_count});
			}
		}
	}
	std::ranges::stable_sort(collected, {}, [](const Draw& draw) { return draw.mesh->pass; });
	return collected;
}

void ModelRenderer::prepare(vkte::Engine& engine, Uploads& uploads, const View& view, const std::array<ShadowMap::Cascade, cascade_count>& cascades, const SceneImages& images)
{
	static_assert(sizeof(GpuInstance) == 60);
	static_assert(sizeof(GpuMaterialState) == 88);
	vkte::MemoryManager& memory_manager = engine.get_memory_manager();
	for (Table* const table : {&materials, &grounds})
	{
		if (!table->has_changed) continue;
		if (table->buffer.valid()) memory_manager.destroy(table->buffer);
		table->buffer = add_buffer(memory_manager, uploads, "materials", table->data, shader_buffer_usage);
		table->has_changed = false;
	}

	Collection collection;
	collection.instances_by_model.resize(models.size());
	for (const ModelInstance& instance : view.instances)
	{
		if (glm::distance(glm::vec3(instance.transform[3]), view.camera.position) <= instance.max_distance) collection.instances_by_model.at(instance.model).push_back(&instance);
	}
	// how large a pixel is at a distance of 1: the second row of the matrix scales what is above the middle
	constexpr float max_error_in_pixels = 0.7f;
	const vk::Extent2D resolution = engine.get_swapchain().get_extent();
	const glm::mat4 rows = glm::transpose(view.camera.view_projection);
	const float pixel_size = 2.0f / (float(resolution.height) * std::max(glm::length(glm::vec3(rows[1])), 0.01f));
	draws = collect_draws(collection, view.camera.position, Frustum(view.camera.view_projection), {.max_error = max_error_in_pixels * pixel_size}, Selection::All);
	const bool has_shadows = view.environment.shadow_distance > 0.0f && view.environment.sun_color != glm::vec3(0.0f);
	for (std::size_t i = 0; i < cascade_count; i++)
	{
		// what is smaller than a texel or two would only cost time
		constexpr float min_radius_in_texels = 1.5f;
		still_draws[i].clear();
		moving_draws[i].clear();
		const Detail detail{.max_error = cascades[i].texel_size, .min_size = cascades[i].texel_size * min_radius_in_texels};
		if (has_shadows && cascades[i].is_due) still_draws[i] = collect_draws(collection, view.camera.position, Frustum(cascades[i].view_projection), detail, Selection::Still);
		moving_areas[i] = {};
		if (!has_shadows || !cascades[i].has_moving) continue;
		const glm::mat4 to_image = glm::transpose(cascades[i].view_projection);
		moving_draws[i] = collect_draws(collection, view.camera.position, Frustum(cascades[i].view_projection), detail, Selection::Moving, [&](glm::vec3 center, float radius)
		{
			const glm::vec2 place(cascades[i].view_projection * glm::vec4(center, 1.0f));
			const float size = radius * glm::length(glm::vec3(to_image[0]));
			moving_areas[i].add({.start = glm::max(place - size, glm::vec2(-1.0f)), .end = glm::min(place + size, glm::vec2(1.0f))});
		});
	}

	if (profile::is_enabled())
	{
		const auto count = [](const std::vector<Draw>& drawn, bool has_holes, auto pass)
		{
			std::size_t triangles = 0;
			for (const Draw& draw : drawn) triangles += pass(draw.mesh->pass) && draw.mesh->has_holes == has_holes ? std::size_t(draw.level->index_count) / 3 * draw.instance_count : 0;
			return float(triangles) / 1000.0f;
		};
		profile::add("thousand triangles: ground", count(draws, false, [](Pass pass) { return pass == Pass::Ground; }));
		profile::add("thousand triangles: solid", count(draws, false, [](Pass pass) { return pass == Pass::Solid; }));
		profile::add("thousand triangles: holes", count(draws, true, [](Pass pass) { return pass == Pass::Solid; }));
		constexpr std::array<const char*, cascade_count> names{"thousand triangles: shadows 1", "thousand triangles: shadows 2", "thousand triangles: shadows 3", "thousand triangles: shadows 4"};
		constexpr std::array<const char*, cascade_count> hole_names{"thousand triangles: shadows 1 holes", "thousand triangles: shadows 2 holes", "thousand triangles: shadows 3 holes", "thousand triangles: shadows 4 holes"};
		for (std::size_t i = 0; i < cascade_count; i++)
		{
			const auto add = [&](const char* name, bool has_holes) { profile::add(name, count(still_draws[i], has_holes, [](Pass) { return true; }) + count(moving_draws[i], has_holes, [](Pass) { return true; })); };
			add(names[i], false);
			add(hole_names[i], true);
		}
	}

	// those that are closest, of those that can be seen
	std::vector<Lamp> lamps;
	const Frustum frustum(view.camera.view_projection);
	std::ranges::copy_if(view.environment.lamps, std::back_inserter(lamps), [&](const Lamp& lamp) { return frustum.touches_sphere(lamp.position, lamp.outer_radius); });
	std::ranges::sort(lamps, {}, [&](const Lamp& lamp) { return glm::distance(lamp.position, view.camera.position) - lamp.outer_radius; });
	lamps.resize(std::min(lamps.size(), max_lamps));

	// the third row of the matrix is this times the fourth one, but for its last number
	const float depth_scale = glm::dot(glm::vec3(rows[2]), glm::vec3(rows[3])) / glm::dot(glm::vec3(rows[3]), glm::vec3(rows[3]));
	const Environment& environment = view.environment;
	Frame& frame = frames[engine.get_current_frame()];
	reserve(memory_manager, frame.lamps, "lamps", std::as_bytes(std::span(lamps)));
	const std::vector<uint32_t> lamp_tiles = lamps.empty() ? std::vector<uint32_t>() : find_lamp_tiles(lamps, view.camera.view_projection);
	reserve(memory_manager, frame.lamp_tiles, "lamp tiles", std::as_bytes(std::span(lamp_tiles)));
	GpuScene scene{
		.view_projection = view.camera.view_projection,
		.camera_position = view.camera.position,
		.sun_direction = environment.sun_direction,
		.sun_color = environment.sun_color,
		.sky_light = environment.sky_light,
		.ground_light = environment.ground_light,
		.horizon_color = environment.horizon_color,
		.zenith_color = environment.zenith_color,
		.fog_density = environment.fog_density,
		.seconds = environment.seconds,
		.sky = sky,
		.sky_rotation = environment.sky_rotation,
		.lamps = frame.lamps.handle,
		.lamp_tiles = lamps.empty() ? vkte::BufferHandle() : frame.lamp_tiles.handle,
		.tile_scale = glm::vec2(lamp_columns, lamp_rows) / glm::vec2(resolution.width, resolution.height),
		.behind = images.behind,
		.depth = images.depth,
		.occlusion = images.occlusion,
		.depth_terms = {depth_scale, rows[2].w - depth_scale * rows[3].w},
		.pixel_size = 1.0f / glm::vec2(resolution.width, resolution.height),
		.shadow_distance = has_shadows ? environment.shadow_distance : 0.0f,
		.shadows = images.shadows,
		.shadow_axes = {}
	};
	for (std::size_t i = 0; i < cascade_count && has_shadows; i++)
	{
		const glm::mat4 cascade = glm::transpose(cascades[i].view_projection);
		const int number = int(i);
		scene.cascade_scales[number] = glm::length(glm::vec3(cascade[0]));
		scene.cascade_depth_scales[number] = glm::length(glm::vec3(cascade[2]));
		// the same for all of them
		scene.shadow_axes = {glm::vec3(cascade[0]) / scene.cascade_scales[number], glm::vec3(cascade[1]) / scene.cascade_scales[number], glm::vec3(cascade[2]) / scene.cascade_depth_scales[number]};
		scene.cascade_starts[0][number] = cascade[0].w;
		scene.cascade_starts[1][number] = cascade[1].w;
		scene.cascade_depth_starts[number] = cascade[2].w;
		scene.cascade_texel_sizes[number] = cascades[i].texel_size;
		scene.cascade_biases[number] = cascades[i].bias;
		scene.cascade_ends[number] = cascades[i].end;
	}
	reserve(memory_manager, frame.scene, "scene", std::as_bytes(std::span(&scene, 1)));
	reserve(memory_manager, frame.instances, "model instances", std::as_bytes(std::span(collection.instances)));
	reserve(memory_manager, frame.bones, "model bones", std::as_bytes(std::span(collection.bones)));
	reserve(memory_manager, frame.materials, "material states", std::as_bytes(std::span(collection.materials)));
}

void ModelRenderer::draw(vkte::Engine& engine, vk::CommandBuffer cb, Pass first, Pass last) const
{
	std::optional<Pass> bound;
	for (const Draw& draw : draws)
	{
		const Mesh& mesh = *draw.mesh;
		if (mesh.pass < first || mesh.pass > last) continue;
		const vkte::PipelineHandle pipeline = pipelines[std::size_t(mesh.pass)];
		if (bound != mesh.pass)
		{
			engine.bind(cb, pipeline);
			if (mesh.pass == Pass::Filter) cb.setColorBlendEquationEXT(0, filter_equation);
			// the first side of the game's triangles has its corners counterclockwise
			cb.setFrontFace(vk::FrontFace::eCounterClockwise);
			bound = mesh.pass;
		}
		// only what is in front is left of what draw_depth() has drawn
		const bool is_drawn = has_early_depth(mesh);
		cb.setDepthWriteEnable(mesh.pass <= Pass::Water && mesh.writes_depth && !is_drawn);
		cb.setDepthCompareOp(is_drawn ? vk::CompareOp::eLessOrEqual : vk::CompareOp::eLess);
		draw_mesh(engine, cb, draw, pipeline, std::nullopt);
	}
}

void ModelRenderer::draw_depth(vkte::Engine& engine, vk::CommandBuffer cb) const
{
	for (const bool has_holes : {false, true})
	{
		const vkte::PipelineHandle pipeline = depth_pipelines[has_holes ? 1 : 0];
		bind_depth_pipeline(engine, cb, pipeline, has_holes);
		cb.setFrontFace(vk::FrontFace::eCounterClockwise);
		for (const Draw& draw : draws)
		{
			if (has_early_depth(*draw.mesh) && draw.mesh->has_holes == has_holes) draw_mesh(engine, cb, draw, pipeline, std::nullopt);
		}
	}
}

void ModelRenderer::draw_shadows(vkte::Engine& engine, vk::CommandBuffer cb, std::size_t cascade, std::span<const Draw> shadow_draws) const
{
	if (shadow_draws.empty()) return;
	for (const bool has_holes : {false, true})
	{
		const vkte::PipelineHandle pipeline = shadow_pipelines[has_holes ? 1 : 0];
		bind_depth_pipeline(engine, cb, pipeline, has_holes);
		for (const Draw& draw : shadow_draws)
		{
			if (draw.mesh->has_holes == has_holes) draw_mesh(engine, cb, draw, pipeline, cascade);
		}
	}
}

void ModelRenderer::draw_mesh(vkte::Engine& engine, vk::CommandBuffer cb, const Draw& draw, vkte::PipelineHandle pipeline, std::optional<std::size_t> cascade) const
{
	const Frame& frame = frames[engine.get_current_frame()];
	const Mesh& mesh = *draw.mesh;
	cb.setCullMode(mesh.is_two_sided || cascade ? vk::CullModeFlagBits::eNone : vk::CullModeFlagBits::eBack);
	const PushConstants push_constants{
		.scene = frame.scene.handle,
		.vertices = mesh.vertices,
		.skinning = mesh.skinning,
		.instances = frame.instances.handle,
		.bones = frame.bones.handle,
		.materials = mesh.pass == Pass::Ground ? grounds.buffer : materials.buffer,
		.material = mesh.material,
		.cascade = uint32_t(cascade.value_or(0)),
		.material_states = frame.materials.handle
	};
	cb.pushConstants(engine.get_pipeline_layout(pipeline), push_constant_stages, 0, sizeof(PushConstants), &push_constants);
	cb.bindIndexBuffer(engine.get_memory_manager().get_buffer(mesh.indices).get(), 0, vk::IndexType::eUint32);
	cb.drawIndexed(draw.level->index_count, draw.instance_count, draw.level->first_index, 0, draw.first_instance);
}
} // namespace render
