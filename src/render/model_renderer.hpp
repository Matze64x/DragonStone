#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "model/model.hpp"
#include "render/frustum.hpp"
#include "render/mesh_data.hpp"
#include "render/screen_renderer.hpp"
#include "render/shadow_map.hpp"
#include "render/textures.hpp"
#include "render/uploads.hpp"
#include "render/view.hpp"
#include "vkte/component.hpp"
#include "vkte/engine.hpp"

namespace render
{
// Draws any number of models, each of them any number of times.
class ModelRenderer : public vkte::Component
{
public:
	const char* name() const override { return "model_renderer"; }
	void declare_resources(vkte::ResourceDeclarations& declarations, vkte::MemoryManager& memory_manager, const vkte::FrameSettings& frame_settings) override;
	void destruct(vkte::MemoryManager& memory_manager) override;

	// Returns what ModelInstance::model refers to. The other data are from prepare_meshes().
	uint32_t add_model(vkte::Engine& engine, Uploads& uploads, const model::Model& source, std::vector<MeshData> prepared);
	// their resources live on until no frame uses them
	void clear_models(vkte::MemoryManager& memory_manager);
	// Collects what is to be drawn. Has to come before the engine begins the frame, as new buffers are only known to the shaders from then on.
	void prepare(vkte::Engine& engine, Uploads& uploads, const View& view, const std::array<ShadowMap::Cascade, cascade_count>& cascades, const SceneImages& images);
	// Writes what prepare() has collected. Has to come after the engine has begun the frame: before that, the GPU may still read the buffers for an older one.
	void write_frame_data(vkte::Engine& engine);
	// either what stands still or what moves
	void draw_shadows(vkte::Engine& engine, vk::CommandBuffer cb, std::size_t cascade, bool is_still) const { draw_shadows(engine, cb, cascade, (is_still ? still_draws : moving_draws)[cascade]); }
	// where in each cascade something moves
	const std::array<ShadowMap::Area, cascade_count>& get_moving_areas() const { return moving_areas; }
	// none for a sky without a picture
	void set_sky(vkte::Engine& engine, Uploads& uploads, const std::optional<model::Texture>& texture);
	// What prepare() was called with: what covers things, and after the sky what can be seen through. The scene's image has to be bound.
	// Only the depth of what can't be seen through, before everything else: then no pixel is lit that something else covers later.
	void draw_depth(vkte::Engine& engine, vk::CommandBuffer cb) const;
	void draw_solid(vkte::Engine& engine, vk::CommandBuffer cb) const { draw(engine, cb, Pass::Ground, Pass::Solid); }
	// needs a copy of the picture without it
	void draw_water(vkte::Engine& engine, vk::CommandBuffer cb) const { draw(engine, cb, Pass::Water, Pass::Water); }
	bool has_water() const { return std::ranges::any_of(draws, [](const Draw& draw) { return draw.mesh->pass == Pass::Water; }); }
	void draw_transparent(vkte::Engine& engine, vk::CommandBuffer cb) const { draw(engine, cb, Pass::Alpha, Pass::Filter); }
	// light and camera of the frame, for shaders
	vkte::BufferHandle get_scene(const vkte::Engine& engine) const { return frames[engine.get_current_frame()].scene.handle; }
	// how many calls the GPU got for the last frame
	std::size_t get_draw_count() const { return draws.size(); }

private:
	// a matrix without its fourth row, which is always the same
	using GpuTransform = std::array<glm::vec4, 3>;
	// laid out like in model_common.slang
	struct GpuInstance
	{
		GpuTransform transform;
		uint32_t first_bone;
		float highlight;
		// among those of the frame, plus 1; 0 if the material doesn't change
		uint32_t material_state;
	};
	// laid out like in model_common.slang
	struct GpuMaterialState
	{
		glm::vec3 emission;
		float opacity;
		// two rows for each picture
		std::array<glm::vec3, 6> pictures;
	};

	// in the order in which they are drawn
	enum class Pass : uint8_t
	{
		Ground,
		Solid,
		Water,
		Alpha,
		Additive,
		ForceField,
		Filter
	};
	static constexpr std::size_t pass_count = 7;

	struct Mesh
	{
		vkte::BufferHandle vertices;
		// invalid for rigid meshes
		vkte::BufferHandle skinning;
		vkte::BufferHandle indices;
		std::vector<MeshData::Level> levels;
		uint32_t node = 0;
		// the node above it (or itself) that turns towards the camera
		std::optional<uint32_t> billboard;
		std::vector<model::Bone> bones;
		// around all vertices, within the mesh
		glm::vec3 center{0.0f};
		float radius = 0.0f;
		// in the buffer of all materials, or of all grounds
		uint32_t material = 0;
		Pass pass = Pass::Solid;
		bool is_two_sided = false;
		// whether a part of its picture can be seen through
		bool has_holes = false;
		bool writes_depth = true;
	};
	struct Model
	{
		std::vector<Mesh> meshes;
	};
	struct Draw
	{
		const Mesh* mesh = nullptr;
		const MeshData::Level* level = nullptr;
		uint32_t first_instance = 0;
		uint32_t instance_count = 0;
	};
	// grows as necessary
	struct FrameBuffer
	{
		vkte::BufferHandle handle;
		std::size_t byte_capacity = 0;
		// for write_frame_data()
		std::vector<std::byte> data;
	};
	struct Frame
	{
		FrameBuffer scene;
		FrameBuffer lamps;
		FrameBuffer lamp_tiles;
		FrameBuffer instances;
		FrameBuffer bones;
		FrameBuffer materials;
	};

	// grows until the models are cleared, as it is on the GPU
	struct Table
	{
		std::vector<std::byte> data;
		uint32_t count = 0;
		vkte::BufferHandle buffer;
		bool has_changed = false;
	};

	std::array<vkte::PipelineHandle, pass_count> pipelines;
	std::vector<Model> models;
	// by name and color space
	std::map<std::pair<std::string, ColorSpace>, vkte::ImageHandle> textures;
	Table materials;
	Table grounds;
	// where those that several meshes have are in the table
	std::map<const model::Ground*, uint32_t> ground_indices;
	std::array<Frame, vkte::frames_in_flight> frames;
	std::vector<Draw> draws;
	// for what has no holes, and for what has some
	std::array<vkte::PipelineHandle, 2> depth_pipelines;
	std::array<vkte::PipelineHandle, 2> shadow_pipelines;
	// for the shadows
	std::array<std::vector<Draw>, cascade_count> still_draws;
	std::array<std::vector<Draw>, cascade_count> moving_draws;
	std::array<ShadowMap::Area, cascade_count> moving_areas;
	vkte::ImageHandle sky;

	// what is collected for a frame
	struct Collection
	{
		// by model
		std::vector<std::vector<const ModelInstance*>> instances_by_model;
		std::vector<GpuInstance> instances;
		std::vector<GpuTransform> bones;
		std::vector<GpuMaterialState> materials;
	};
	// how exact something has to be: at a distance of 1 for a camera, or anywhere for shadows, which also leave out what is smaller than something
	struct Detail
	{
		float max_error = 0.0f;
		float min_size = 0.0f;
	};
	enum class Selection : uint8_t
	{
		All,
		// what casts shadows
		Still,
		Moving
	};
	std::vector<Draw> collect_draws(Collection& collection, glm::vec3 camera_position, const Frustum& frustum, const Detail& detail, Selection selection, const std::function<void(glm::vec3 center, float radius)>& found_sphere = {}) const;
	void draw_shadows(vkte::Engine& engine, vk::CommandBuffer cb, std::size_t cascade, std::span<const Draw> shadow_draws) const;
	// into a part of the shadows, if there is one
	void draw_mesh(vkte::Engine& engine, vk::CommandBuffer cb, const Draw& draw, vkte::PipelineHandle pipeline, std::optional<std::size_t> cascade) const;

	vkte::ImageHandle find_texture(vkte::Engine& engine, Uploads& uploads, const std::optional<model::Texture>& texture, ColorSpace color_space);
	uint32_t add_material(vkte::Engine& engine, Uploads& uploads, const model::Material& material);
	uint32_t add_ground(vkte::Engine& engine, Uploads& uploads, const model::Ground& ground);
	void draw(vkte::Engine& engine, vk::CommandBuffer cb, Pass first, Pass last) const;
	static bool has_early_depth(const Mesh& mesh) { return mesh.pass <= Pass::Solid && mesh.writes_depth; }
	// makes the buffer large enough for the data, which is written later
	void reserve(vkte::MemoryManager& memory_manager, FrameBuffer& buffer, const std::string& name, std::span<const std::byte> data) const;
};
} // namespace render
