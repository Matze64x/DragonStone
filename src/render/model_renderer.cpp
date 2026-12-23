#include "render/model_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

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

// a matrix without its fourth row, which is always the same
using GpuTransform = std::array<glm::vec4, 3>;

struct GpuInstance
{
	GpuTransform transform;
	uint32_t first_bone;
};
static_assert(sizeof(GpuInstance) == 52);

struct GpuMaterial
{
	vkte::ImageHandle color;
	vkte::ImageHandle normal;
	vkte::ImageHandle specular;
	vkte::ImageHandle glow;
	glm::vec3 specular_color;
	float glossiness;
	glm::vec3 emission;
	float opacity;
	float alpha_threshold;
};
static_assert(sizeof(vkte::ImageHandle) == 8);
static_assert(sizeof(GpuMaterial) == 68);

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
};
static_assert(sizeof(GpuScene) == 156);

struct PushConstants
{
	vkte::BufferHandle scene;
	vkte::BufferHandle vertices;
	vkte::BufferHandle skinning;
	vkte::BufferHandle instances;
	vkte::BufferHandle bones;
	vkte::BufferHandle materials;
	uint32_t material;
};
static_assert(sizeof(vkte::BufferHandle) == 8);
static_assert(sizeof(PushConstants) == 52);

GpuTransform to_gpu(const glm::mat4& matrix)
{
	const glm::mat4 rows = glm::transpose(matrix);
	return {rows[0], rows[1], rows[2]};
}

uint32_t pack_color(glm::vec4 color)
{
	const glm::uvec4 bytes(glm::round(glm::clamp(color, 0.0f, 1.0f) * 255.0f));
	return bytes.r | bytes.g << 8 | bytes.b << 16 | bytes.a << 24;
}

template<class T>
vkte::BufferHandle add_buffer(vkte::MemoryManager& memory_manager, const std::string& name, const std::vector<T>& data, vk::BufferUsageFlags usage)
{
	vkte::Buffer::Settings settings;
	settings.initial_data = std::as_bytes(std::span(data));
	settings.element_count = data.size();
	settings.usage_flags = usage;
	settings.queues = QueueFamilyFlags::Graphics | QueueFamilyFlags::Transfer;
	return memory_manager.add_bindless_buffer(name, settings);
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
	constexpr std::array<std::pair<const char*, BlendMode>, pass_count> passes{{{"ground.frag.slang", BlendMode::None}, {"model.frag.slang", BlendMode::None}, {"water.frag.slang", BlendMode::None}, {"model.frag.slang", BlendMode::AlphaBlend}, {"model.frag.slang", BlendMode::Additive}}};
	for (std::size_t i = 0; i < pass_count; i++)
	{
		settings.shaders.clear();
		settings.shaders.emplace_back("model.vert.slang", vk::ShaderStageFlagBits::eVertex);
		settings.shaders.emplace_back(passes[i].first, vk::ShaderStageFlagBits::eFragment);
		settings.blend_mode = passes[i].second;
		pipelines[i] = declarations.add_pipeline(settings);
	}
}

void ModelRenderer::destruct(vkte::MemoryManager& memory_manager)
{
	clear_models(memory_manager);
	for (const Frame& frame : frames)
	{
		for (const FrameBuffer* const buffer : {&frame.scene, &frame.instances, &frame.bones})
		{
			if (buffer->handle.valid()) memory_manager.destroy(buffer->handle);
		}
	}
}

vkte::ImageHandle ModelRenderer::find_texture(vkte::Engine& engine, const std::optional<model::Texture>& texture, ColorSpace color_space)
{
	if (!texture) return {};
	// how it is repeated is a part of the image as well
	const std::string key = texture->name + (texture->repeats_u ? "" : "|u") + (texture->repeats_v ? "" : "|v");
	const auto [found, is_new] = textures.try_emplace({key, color_space});
	if (is_new) found->second = add_texture(engine, texture->name, *texture, color_space);
	return found->second;
}

uint32_t ModelRenderer::add_material(vkte::Engine& engine, const model::Material& material)
{
	const GpuMaterial gpu_material{
		.color = find_texture(engine, material.color, ColorSpace::Srgb),
		.normal = find_texture(engine, material.normal, ColorSpace::Linear),
		.specular = find_texture(engine, material.specular, ColorSpace::Srgb),
		.glow = find_texture(engine, material.glow, ColorSpace::Srgb),
		.specular_color = material.specular_color,
		.glossiness = material.glossiness,
		.emission = material.emission,
		.opacity = material.opacity,
		.alpha_threshold = material.alpha_threshold
	};
	const std::span<const std::byte> bytes = std::as_bytes(std::span(&gpu_material, 1));
	materials.data.insert(materials.data.end(), bytes.begin(), bytes.end());
	materials.has_changed = true;
	return materials.count++;
}

uint32_t ModelRenderer::add_ground(vkte::Engine& engine, const model::Ground& ground)
{
	const auto [found, is_new] = ground_indices.try_emplace(&ground, grounds.count);
	if (!is_new) return found->second;
	GpuGround gpu_ground{.masks = {}, .normal = find_texture(engine, ground.normal, ColorSpace::Linear), .layer_count = uint32_t(std::min(ground.layers.size(), model::max_ground_layers)), .layers = {}};
	for (std::size_t i = 0; i < ground.masks.size(); i++) gpu_ground.masks[i] = find_texture(engine, ground.masks[i], ColorSpace::Linear);
	for (std::size_t i = 0; i < gpu_ground.layer_count; i++)
	{
		const model::Ground::Layer& layer = ground.layers[i];
		gpu_ground.layers[i] = {.color = find_texture(engine, layer.color, ColorSpace::Srgb), .normal = find_texture(engine, layer.normal, ColorSpace::Linear), .tiling = layer.tiling, .mask_channel = layer.mask_channel.value_or(0)};
	}
	const std::span<const std::byte> bytes = std::as_bytes(std::span(&gpu_ground, 1));
	grounds.data.insert(grounds.data.end(), bytes.begin(), bytes.end());
	grounds.has_changed = true;
	return grounds.count++;
}

uint32_t ModelRenderer::add_model(vkte::Engine& engine, const model::Model& source)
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
		mesh.vertices = add_buffer(memory_manager, "model vertices", vertices, shader_buffer_usage);
		mesh.indices = add_buffer(memory_manager, "model indices", source_mesh.indices, vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress);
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
			mesh.skinning = add_buffer(memory_manager, "model skinning", skinning, shader_buffer_usage);
		}
		mesh.node = source_mesh.node;
		mesh.bones = source_mesh.bones;
		const model::Material& material = source_mesh.material;
		mesh.material = material.ground ? add_ground(engine, *material.ground) : add_material(engine, material);
		if (material.ground) mesh.pass = Pass::Ground;
		else if (material.is_water) mesh.pass = Pass::Water;
		else if (material.blend == model::Material::Blend::Alpha) mesh.pass = Pass::Alpha;
		else if (material.blend == model::Material::Blend::Additive) mesh.pass = Pass::Additive;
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
	draws.clear();
}

void ModelRenderer::upload(vkte::MemoryManager& memory_manager, FrameBuffer& buffer, const std::string& name, std::span<const std::byte> data) const
{
	if (data.empty()) return;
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
	memory_manager.get_buffer(buffer.handle).update_data_bytes(data.data(), data.size());
}

void ModelRenderer::prepare(vkte::Engine& engine, const View& view)
{
	vkte::MemoryManager& memory_manager = engine.get_memory_manager();
	for (Table* const table : {&materials, &grounds})
	{
		if (!table->has_changed) continue;
		if (table->buffer.valid()) memory_manager.destroy(table->buffer);
		table->buffer = add_buffer(memory_manager, "materials", table->data, shader_buffer_usage);
		table->has_changed = false;
	}

	std::vector<std::vector<const ModelInstance*>> instances_by_model(models.size());
	for (const ModelInstance& instance : view.instances)
	{
		if (glm::distance(glm::vec3(instance.transform[3]), view.camera.position) <= instance.max_distance) instances_by_model.at(instance.model).push_back(&instance);
	}
	const Frustum frustum(view.camera.view_projection);
	const auto is_visible = [&](const Mesh& mesh, const glm::mat4& transform)
	{
		const float scale = std::max({glm::length(glm::vec3(transform[0])), glm::length(glm::vec3(transform[1])), glm::length(glm::vec3(transform[2]))});
		return frustum.touches_sphere(glm::vec3(transform * glm::vec4(mesh.center, 1.0f)), mesh.radius * scale);
	};
	std::vector<GpuInstance> instances;
	std::vector<GpuTransform> bones;
	draws.clear();
	for (std::size_t i = 0; i < models.size(); i++)
	{
		if (instances_by_model[i].empty()) continue;
		for (const Mesh& mesh : models[i].meshes)
		{
			const uint32_t first_instance = uint32_t(instances.size());
			for (const ModelInstance* const instance : instances_by_model[i])
			{
				// bones already lead from the mesh into the model
				const glm::mat4 transform = mesh.bones.empty() ? instance->transform * instance->nodes[mesh.node] : instance->transform;
				// how large something with bones is depends on its pose
				if (mesh.bones.empty() && !is_visible(mesh, transform)) continue;
				instances.push_back({.transform = to_gpu(transform), .first_bone = uint32_t(bones.size())});
				for (const model::Bone& bone : mesh.bones) bones.push_back(to_gpu(instance->nodes[bone.node] * bone.from_mesh));
			}
			const uint32_t instance_count = uint32_t(instances.size()) - first_instance;
			if (instance_count > 0) draws.push_back({.mesh = &mesh, .first_instance = first_instance, .instance_count = instance_count});
		}
	}
	std::ranges::stable_sort(draws, {}, [](const Draw& draw) { return draw.mesh->pass; });

	const Environment& environment = view.environment;
	const GpuScene scene{
		.view_projection = view.camera.view_projection,
		.camera_position = view.camera.position,
		.sun_direction = environment.sun_direction,
		.sun_color = environment.sun_color,
		.sky_light = environment.sky_light,
		.ground_light = environment.ground_light,
		.horizon_color = environment.horizon_color,
		.zenith_color = environment.zenith_color,
		.fog_density = environment.fog_density,
		.seconds = environment.seconds
	};
	Frame& frame = frames[engine.get_current_frame()];
	upload(memory_manager, frame.scene, "scene", std::as_bytes(std::span(&scene, 1)));
	upload(memory_manager, frame.instances, "model instances", std::as_bytes(std::span(instances)));
	upload(memory_manager, frame.bones, "model bones", std::as_bytes(std::span(bones)));
}

void ModelRenderer::draw(vkte::Engine& engine, vk::CommandBuffer cb, bool is_transparent) const
{
	const Frame& frame = frames[engine.get_current_frame()];
	std::optional<Pass> bound;
	for (const Draw& draw : draws)
	{
		const Mesh& mesh = *draw.mesh;
		if ((mesh.pass >= Pass::Alpha) != is_transparent) continue;
		const vkte::PipelineHandle pipeline = pipelines[std::size_t(mesh.pass)];
		if (bound != mesh.pass)
		{
			engine.bind(cb, pipeline);
			// the first side of the game's triangles has its corners counterclockwise
			cb.setFrontFace(vk::FrontFace::eCounterClockwise);
			bound = mesh.pass;
		}
		cb.setCullMode(mesh.is_two_sided ? vk::CullModeFlagBits::eNone : vk::CullModeFlagBits::eBack);
		cb.setDepthWriteEnable(!is_transparent && mesh.writes_depth);
		const PushConstants push_constants{
			.scene = frame.scene.handle,
			.vertices = mesh.vertices,
			.skinning = mesh.skinning,
			.instances = frame.instances.handle,
			.bones = frame.bones.handle,
			.materials = mesh.pass == Pass::Ground ? grounds.buffer : materials.buffer,
			.material = mesh.material
		};
		cb.pushConstants(engine.get_pipeline_layout(pipeline), push_constant_stages, 0, sizeof(PushConstants), &push_constants);
		cb.bindIndexBuffer(engine.get_memory_manager().get_buffer(mesh.indices).get(), 0, vk::IndexType::eUint32);
		cb.drawIndexed(mesh.index_count, draw.instance_count, 0, 0, draw.first_instance);
	}
}
} // namespace render
