#include "render/particle_renderer.hpp"

#include <algorithm>
#include <span>
#include <utility>

#include "render/blending.hpp"
#include "render/screen_renderer.hpp"
#include "render/textures.hpp"

namespace render
{
namespace
{
using Blend = model::Material::Blend;

constexpr vk::ShaderStageFlags push_constant_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;

// both are laid out like in particle_common.slang
struct GpuParticle
{
	glm::vec3 position;
	float radius;
	glm::vec4 color;
	float angle;
};
static_assert(sizeof(GpuParticle) == 36);

struct PushConstants
{
	vkte::BufferHandle scene;
	vkte::BufferHandle particles;
	vkte::ImageHandle texture;
	float exposure;
	// 0: transparent, 1: additive, 2: a filter
	uint32_t blend;
	uint32_t ignores_alpha;
};
static_assert(sizeof(PushConstants) == 36);
} // namespace

void ParticleRenderer::declare_resources(vkte::ResourceDeclarations& declarations, vkte::MemoryManager&, const vkte::FrameSettings& frame_settings)
{
	using BlendMode = vkte::Pipeline::BlendMode;
	vkte::Pipeline::GraphicsSettings settings;
	settings.shaders.emplace_back("particle.vert.slang", vk::ShaderStageFlagBits::eVertex);
	settings.shaders.emplace_back("particle.frag.slang", vk::ShaderStageFlagBits::eFragment);
	settings.color_formats = {scene_format};
	settings.depth_format = frame_settings.depth_format;
	settings.pcrs.emplace_back(push_constant_stages, 0, uint32_t(sizeof(PushConstants)));
	settings.blend_mode = BlendMode::AlphaBlend;
	alpha_pipeline = declarations.add_pipeline(settings);
	settings.blend_mode = BlendMode::Additive;
	additive_pipeline = declarations.add_pipeline(settings);
}

void ParticleRenderer::destruct(vkte::MemoryManager& memory_manager)
{
	clear_textures(memory_manager);
	for (const Frame& frame : frames)
	{
		if (frame.buffer.valid()) memory_manager.destroy(frame.buffer);
	}
}

uint32_t ParticleRenderer::add_texture(vkte::Engine& engine, Uploads& uploads, const model::Texture& texture)
{
	const auto [found, is_new] = texture_numbers.try_emplace(texture.name, uint32_t(textures.size()));
	if (is_new) textures.push_back(render::add_texture(engine, uploads, "particle " + texture.name, texture, ColorSpace::Srgb));
	return found->second;
}

void ParticleRenderer::clear_textures(vkte::MemoryManager& memory_manager)
{
	for (const vkte::ImageHandle& texture : textures) memory_manager.destroy(texture);
	textures.clear();
	texture_numbers.clear();
	draws.clear();
}

void ParticleRenderer::prepare(vkte::Engine& engine, const View& view)
{
	exposure = view.environment.exposure;
	draws.clear();
	data.clear();
	// what is further away comes first, among the clouds and within each of them
	std::vector<std::pair<float, const ParticleBatch*>> batches;
	for (const ParticleBatch& batch : view.particles)
	{
		if (batch.sprites.empty() || batch.texture >= textures.size()) continue;
		glm::vec3 sum(0.0f);
		for (const model::ParticleSprite& sprite : batch.sprites) sum += sprite.position;
		batches.emplace_back(glm::distance(sum / float(batch.sprites.size()), view.camera.position), &batch);
	}
	std::ranges::stable_sort(batches, std::ranges::greater(), &std::pair<float, const ParticleBatch*>::first);
	std::vector<GpuParticle> particles;
	for (const auto& [distance, batch] : batches)
	{
		const uint32_t first = uint32_t(particles.size());
		for (const model::ParticleSprite& sprite : batch->sprites) particles.push_back({.position = sprite.position, .radius = sprite.radius, .color = sprite.color, .angle = sprite.angle});
		const auto get_distance = [&](const GpuParticle& particle)
		{
			const glm::vec3 way = particle.position - view.camera.position;
			return glm::dot(way, way);
		};
		if (batch->blend == Blend::Alpha || batch->blend == Blend::None) std::sort(particles.begin() + first, particles.end(), [&](const GpuParticle& a, const GpuParticle& b) { return get_distance(a) > get_distance(b); });
		draws.push_back({.texture = batch->texture, .first = first, .count = uint32_t(batch->sprites.size()), .blend = batch->blend, .ignores_alpha = batch->ignores_alpha});
	}
	const std::span<const std::byte> bytes = std::as_bytes(std::span(particles));
	data.assign(bytes.begin(), bytes.end());
	Frame& frame = frames[engine.get_current_frame()];
	if (data.size() <= frame.byte_capacity) return;
	vkte::MemoryManager& memory_manager = engine.get_memory_manager();
	if (frame.buffer.valid()) memory_manager.destroy(frame.buffer);
	frame.byte_capacity = std::max(data.size(), frame.byte_capacity * 2);
	vkte::Buffer::Settings settings;
	settings.byte_size = frame.byte_capacity;
	settings.usage_flags = vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress;
	settings.location = vkte::MemoryLocation::HostVisible;
	settings.queues = QueueFamilyFlags::Graphics;
	frame.buffer = memory_manager.add_bindless_buffer("particles", settings);
}

void ParticleRenderer::write_frame_data(vkte::Engine& engine)
{
	if (!data.empty()) engine.get_memory_manager().get_buffer(frames[engine.get_current_frame()].buffer).update_data_bytes(data.data(), data.size());
}

void ParticleRenderer::draw(vkte::Engine& engine, vk::CommandBuffer cb, vkte::BufferHandle scene) const
{
	for (const Draw& draw : draws)
	{
		const bool is_additive = draw.blend == Blend::Additive;
		const vkte::PipelineHandle pipeline = is_additive ? additive_pipeline : alpha_pipeline;
		engine.bind(cb, pipeline);
		if (draw.blend == Blend::Filter) cb.setColorBlendEquationEXT(0, filter_equation);
		cb.setCullMode(vk::CullModeFlagBits::eNone);
		cb.setDepthWriteEnable(VK_FALSE);
		const PushConstants constants{.scene = scene, .particles = frames[engine.get_current_frame()].buffer, .texture = textures[draw.texture], .exposure = exposure, .blend = is_additive ? 1u : draw.blend == Blend::Filter ? 2u : 0u, .ignores_alpha = is_additive && draw.ignores_alpha ? 1u : 0u};
		cb.pushConstants(engine.get_pipeline_layout(pipeline), push_constant_stages, 0, sizeof(constants), &constants);
		cb.draw(6, draw.count, 0, draw.first);
	}
}
} // namespace render
