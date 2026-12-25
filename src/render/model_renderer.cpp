#include "render/model_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>

#include "render/blending.hpp"
#include "render/frustum.hpp"
#include "render/screen_renderer.hpp"

namespace render
{
namespace
{
constexpr vk::BufferUsageFlags shader_buffer_usage = vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress;
constexpr vk::ShaderStageFlags push_constant_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;

// All of these are laid out like in model_common.slang.
struct GpuVertex
{
	glm::vec3 position;
	glm::vec3 normal;
	glm::vec4 tangent;
	glm::vec2 uv;
	glm::vec2 second_uv;
	uint32_t color;
};
static_assert(sizeof(GpuVertex) == 60);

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
	uint32_t lamp_count;
	float shadow_distance;
	struct Cascade
	{
		GpuTransform transform;
		vkte::ImageHandle image;
		float texel_size;
		float bias;
	};
	std::array<Cascade, cascade_count> cascades;
};
static_assert(sizeof(GpuScene) == 184 + 64 * cascade_count);
static_assert(sizeof(Lamp) == 32);
// of what has no holes for the shadows
constexpr uint32_t no_material = 0xffffffff;
// more than that would cost more than it is worth
constexpr std::size_t max_lamps = 24;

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

uint32_t pack_color(glm::vec4 color)
{
	const glm::uvec4 bytes(glm::round(glm::clamp(color, 0.0f, 1.0f) * 255.0f));
	return bytes.r | bytes.g << 8 | bytes.b << 16 | bytes.a << 24;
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
	settings.depth_format = frame_settings.depth_format;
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
	settings.shaders.clear();
	settings.shaders.emplace_back("model_shadow.vert.slang", vk::ShaderStageFlagBits::eVertex);
	settings.shaders.emplace_back("model_shadow.frag.slang", vk::ShaderStageFlagBits::eFragment);
	settings.blend_mode = BlendMode::None;
	settings.color_formats.clear();
	settings.depth_format = shadow_format;
	shadow_pipeline = declarations.add_pipeline(settings);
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
		for (const FrameBuffer* const buffer : {&frame.scene, &frame.lamps, &frame.instances, &frame.bones, &frame.materials})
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
		.specular_color = material.specular_color,
		.glossiness = material.glossiness,
		.emission = material.emission,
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

uint32_t ModelRenderer::add_model(vkte::Engine& engine, Uploads& uploads, const model::Model& source)
{
	vkte::MemoryManager& memory_manager = engine.get_memory_manager();
	Model model;
	for (const model::Mesh& source_mesh : source.meshes)
	{
		Mesh mesh;
		std::vector<GpuVertex> vertices;
		vertices.reserve(source_mesh.vertices.size());
		for (const model::Vertex& vertex : source_mesh.vertices) vertices.push_back({.position = vertex.position, .normal = vertex.normal, .tangent = vertex.tangent, .uv = vertex.uv, .second_uv = vertex.second_uv, .color = pack_color(vertex.color)});
		model::Bounds bounds;
		for (const model::Vertex& vertex : source_mesh.vertices) bounds.add(vertex.position);
		mesh.center = (bounds.min + bounds.max) / 2.0f;
		for (const model::Vertex& vertex : source_mesh.vertices) mesh.radius = std::max(mesh.radius, glm::distance(mesh.center, vertex.position));
		mesh.vertices = add_buffer(memory_manager, uploads, "model vertices", vertices, shader_buffer_usage);
		mesh.indices = add_buffer(memory_manager, uploads, "model indices", source_mesh.indices, vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress);
		mesh.index_count = uint32_t(source_mesh.indices.size());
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
		else if (material.is_water) mesh.pass = Pass::Water;
		else if (material.is_force_field) mesh.pass = Pass::ForceField;
		else if (material.blend == model::Material::Blend::Alpha) mesh.pass = Pass::Alpha;
		else if (material.blend == model::Material::Blend::Additive) mesh.pass = Pass::Additive;
		else if (material.blend == model::Material::Blend::Filter) mesh.pass = Pass::Filter;
		mesh.is_two_sided = material.is_two_sided;
		mesh.writes_depth = material.writes_depth;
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
	for (std::vector<Draw>& cascade : shadow_draws) cascade.clear();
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
	for (FrameBuffer* const buffer : {&frame.scene, &frame.lamps, &frame.instances, &frame.bones, &frame.materials})
	{
		if (!buffer->data.empty()) engine.get_memory_manager().get_buffer(buffer->handle).update_data_bytes(buffer->data.data(), buffer->data.size());
	}
}

std::vector<ModelRenderer::Draw> ModelRenderer::collect_draws(Collection& collection, glm::vec3 camera_position, const Frustum& frustum, float min_radius, bool only_solid) const
{
	std::vector<Draw> collected;
	for (std::size_t i = 0; i < models.size(); i++)
	{
		if (collection.instances_by_model[i].empty()) continue;
		for (const Mesh& mesh : models[i].meshes)
		{
			if (only_solid && mesh.pass != Pass::Solid && mesh.pass != Pass::Ground) continue;
			const uint32_t first_instance = uint32_t(collection.instances.size());
			for (const ModelInstance* const instance : collection.instances_by_model[i])
			{
				if (only_solid && !instance->casts_shadow) continue;
				// bones already lead from the mesh into the model
				glm::mat4 transform = mesh.bones.empty() ? instance->transform * instance->nodes[mesh.node] : instance->transform;
				if (mesh.billboard) transform = turn_to_camera(instance->transform * instance->nodes[*mesh.billboard], camera_position) * transform;
				// how large something with bones is depends on its pose
				if (mesh.bones.empty())
				{
					const float radius = mesh.radius * std::max({glm::length(glm::vec3(transform[0])), glm::length(glm::vec3(transform[1])), glm::length(glm::vec3(transform[2]))});
					if (radius < min_radius || !frustum.touches_sphere(glm::vec3(transform * glm::vec4(mesh.center, 1.0f)), radius)) continue;
				}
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
				collection.instances.push_back({.transform = to_gpu(transform), .first_bone = uint32_t(collection.bones.size()), .highlight = instance->highlight, .material_state = material_state});
				for (const model::Bone& bone : mesh.bones) collection.bones.push_back(to_gpu(instance->nodes[bone.node] * bone.from_mesh));
			}
			const uint32_t instance_count = uint32_t(collection.instances.size()) - first_instance;
			if (instance_count > 0) collected.push_back({.mesh = &mesh, .first_instance = first_instance, .instance_count = instance_count});
		}
	}
	std::ranges::stable_sort(collected, {}, [](const Draw& draw) { return draw.mesh->pass; });
	return collected;
}

void ModelRenderer::prepare(vkte::Engine& engine, Uploads& uploads, const View& view, const std::array<ShadowMap::Cascade, cascade_count>& cascades)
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
	draws = collect_draws(collection, view.camera.position, Frustum(view.camera.view_projection), 0.0f, false);
	const bool has_shadows = view.environment.shadow_distance > 0.0f && view.environment.sun_color != glm::vec3(0.0f);
	for (std::size_t i = 0; i < cascade_count; i++)
	{
		// what is smaller than a texel or two would only cost time
		constexpr float min_radius_in_texels = 1.5f;
		shadow_draws[i].clear();
		if (has_shadows) shadow_draws[i] = collect_draws(collection, view.camera.position, Frustum(cascades[i].view_projection), cascades[i].texel_size * min_radius_in_texels, true);
	}

	// those that are closest, of those that can be seen
	std::vector<Lamp> lamps;
	const Frustum frustum(view.camera.view_projection);
	std::ranges::copy_if(view.environment.lamps, std::back_inserter(lamps), [&](const Lamp& lamp) { return frustum.touches_sphere(lamp.position, lamp.outer_radius); });
	std::ranges::sort(lamps, {}, [&](const Lamp& lamp) { return glm::distance(lamp.position, view.camera.position) - lamp.outer_radius; });
	lamps.resize(std::min(lamps.size(), max_lamps));

	const Environment& environment = view.environment;
	Frame& frame = frames[engine.get_current_frame()];
	reserve(memory_manager, frame.lamps, "lamps", std::as_bytes(std::span(lamps)));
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
		.lamp_count = uint32_t(lamps.size()),
		.shadow_distance = has_shadows ? environment.shadow_distance : 0.0f,
		.cascades = {}
	};
	for (std::size_t i = 0; i < cascade_count; i++) scene.cascades[i] = {.transform = to_gpu(cascades[i].view_projection), .image = cascades[i].image, .texel_size = cascades[i].texel_size, .bias = cascades[i].bias};
	reserve(memory_manager, frame.scene, "scene", std::as_bytes(std::span(&scene, 1)));
	reserve(memory_manager, frame.instances, "model instances", std::as_bytes(std::span(collection.instances)));
	reserve(memory_manager, frame.bones, "model bones", std::as_bytes(std::span(collection.bones)));
	reserve(memory_manager, frame.materials, "material states", std::as_bytes(std::span(collection.materials)));
}

void ModelRenderer::draw(vkte::Engine& engine, vk::CommandBuffer cb, bool is_transparent) const
{
	std::optional<Pass> bound;
	for (const Draw& draw : draws)
	{
		const Mesh& mesh = *draw.mesh;
		if ((mesh.pass >= Pass::Alpha) != is_transparent) continue;
		const vkte::PipelineHandle pipeline = pipelines[std::size_t(mesh.pass)];
		if (bound != mesh.pass)
		{
			engine.bind(cb, pipeline);
			if (mesh.pass == Pass::Filter) cb.setColorBlendEquationEXT(0, filter_equation);
			// the first side of the game's triangles has its corners counterclockwise
			cb.setFrontFace(vk::FrontFace::eCounterClockwise);
			bound = mesh.pass;
		}
		cb.setDepthWriteEnable(!is_transparent && mesh.writes_depth);
		draw_mesh(engine, cb, draw, pipeline, std::nullopt);
	}
}

void ModelRenderer::draw_shadows(vkte::Engine& engine, vk::CommandBuffer cb, std::size_t cascade) const
{
	if (shadow_draws[cascade].empty()) return;
	engine.bind(cb, shadow_pipeline);
	for (const Draw& draw : shadow_draws[cascade]) draw_mesh(engine, cb, draw, shadow_pipeline, cascade);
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
		// the shader for shadows only knows materials
		.materials = mesh.pass == Pass::Ground && !cascade ? grounds.buffer : materials.buffer,
		.material = mesh.pass == Pass::Ground && cascade ? no_material : mesh.material,
		.cascade = uint32_t(cascade.value_or(0)),
		.material_states = frame.materials.handle
	};
	cb.pushConstants(engine.get_pipeline_layout(pipeline), push_constant_stages, 0, sizeof(PushConstants), &push_constants);
	cb.bindIndexBuffer(engine.get_memory_manager().get_buffer(mesh.indices).get(), 0, vk::IndexType::eUint32);
	cb.drawIndexed(mesh.index_count, draw.instance_count, 0, 0, draw.first_instance);
}
} // namespace render
