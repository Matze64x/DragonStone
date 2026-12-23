#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "model/model.hpp"
#include "render/textures.hpp"
#include "vkte/component.hpp"
#include "vkte/engine.hpp"

namespace render
{
// a model somewhere in the world
struct ModelInstance
{
	// what ModelRenderer::add_model() returned
	uint32_t model = 0;
	glm::mat4 transform{1.0f};
	// where its nodes are within the model; have to exist until the frame is recorded
	std::span<const glm::mat4> nodes;
};

struct Camera
{
	glm::mat4 view_projection{1.0f};
	glm::vec3 position{0.0f};
};

struct ModelView
{
	Camera camera;
	// has to exist until the frame is recorded
	std::span<const ModelInstance> instances;
};

// Draws any number of models, each of them any number of times.
class ModelRenderer : public vkte::Component
{
public:
	const char* name() const override { return "model_renderer"; }
	void declare_resources(vkte::ResourceDeclarations& declarations, vkte::MemoryManager& memory_manager, const vkte::FrameSettings& frame_settings) override;
	void destruct(vkte::MemoryManager& memory_manager) override;

	// returns what ModelInstance::model refers to
	uint32_t add_model(vkte::Engine& engine, const model::Model& source);
	// their resources live on until no frame uses them
	void clear_models(vkte::MemoryManager& memory_manager);
	// Collects what is to be drawn. Has to come before the engine begins the frame.
	void prepare(vkte::Engine& engine, const ModelView& view);
	// what prepare() was called with, first what covers things, then what can be seen through
	void draw(vkte::Engine& engine, vk::CommandBuffer cb) const;

private:
	struct Mesh
	{
		vkte::BufferHandle vertices;
		// invalid for rigid meshes
		vkte::BufferHandle skinning;
		vkte::BufferHandle indices;
		uint32_t index_count = 0;
		uint32_t node = 0;
		std::vector<model::Bone> bones;
		// in the buffer of all materials
		uint32_t material = 0;
		model::Material::Blend blend = model::Material::Blend::None;
		bool is_two_sided = false;
		bool writes_depth = true;
	};
	struct Model
	{
		std::vector<Mesh> meshes;
	};
	struct Draw
	{
		const Mesh* mesh = nullptr;
		uint32_t first_instance = 0;
		uint32_t instance_count = 0;
	};
	// grows as necessary
	struct FrameBuffer
	{
		vkte::BufferHandle handle;
		std::size_t byte_capacity = 0;
	};
	struct Frame
	{
		FrameBuffer scene;
		FrameBuffer instances;
		FrameBuffer bones;
	};

	std::array<vkte::PipelineHandle, 3> pipelines;
	std::vector<Model> models;
	// by name and color space
	std::map<std::pair<std::string, ColorSpace>, vkte::ImageHandle> textures;
	// as they are on the GPU
	std::vector<std::byte> materials;
	uint32_t material_count = 0;
	vkte::BufferHandle material_buffer;
	bool has_new_materials = false;
	std::array<Frame, vkte::frames_in_flight> frames;
	std::vector<Draw> draws;

	vkte::ImageHandle find_texture(vkte::Engine& engine, const std::optional<model::Texture>& texture, ColorSpace color_space);
	uint32_t add_material(vkte::Engine& engine, const model::Material& material);
	void upload(vkte::MemoryManager& memory_manager, FrameBuffer& buffer, const std::string& name, std::span<const std::byte> data) const;
};
} // namespace render
