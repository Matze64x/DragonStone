#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "model/model.hpp"
#include "render/uploads.hpp"
#include "render/view.hpp"
#include "vkte/component.hpp"
#include "vkte/engine.hpp"

namespace render
{
// Draws flames, smoke and the like: squares that face the camera, with their own light.
class ParticleRenderer : public vkte::Component
{
public:
	const char* name() const override { return "particle_renderer"; }
	void declare_resources(vkte::ResourceDeclarations& declarations, vkte::MemoryManager& memory_manager, const vkte::FrameSettings& frame_settings) override;
	void destruct(vkte::MemoryManager& memory_manager) override;

	// returns what ParticleBatch::texture refers to
	uint32_t add_texture(vkte::Engine& engine, Uploads& uploads, const model::Texture& texture);
	void clear_textures(vkte::MemoryManager& memory_manager);
	// as in ModelRenderer
	void prepare(vkte::Engine& engine, const View& view);
	void write_frame_data(vkte::Engine& engine);
	void draw(vkte::Engine& engine, vk::CommandBuffer cb, vkte::BufferHandle scene) const;

private:
	struct Frame
	{
		vkte::BufferHandle buffer;
		std::size_t byte_capacity = 0;
	};
	struct Draw
	{
		uint32_t texture = 0;
		uint32_t first = 0;
		uint32_t count = 0;
		model::Material::Blend blend = model::Material::Blend::Alpha;
		bool ignores_alpha = false;
	};

	vkte::PipelineHandle alpha_pipeline;
	vkte::PipelineHandle additive_pipeline;
	std::vector<vkte::ImageHandle> textures;
	std::map<std::string, uint32_t> texture_numbers;
	std::array<Frame, vkte::frames_in_flight> frames;
	std::vector<std::byte> data;
	std::vector<Draw> draws;
	float exposure = 1.0f;
};
} // namespace render
