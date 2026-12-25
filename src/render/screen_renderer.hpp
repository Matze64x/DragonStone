#pragma once

#include <array>

#include "render/view.hpp"
#include "vkte/component.hpp"
#include "vkte/engine.hpp"

namespace render
{
// brightness is stored without a limit until the whole picture is there
constexpr vk::Format scene_format = vk::Format::eR16G16B16A16Sfloat;
constexpr vk::Format scene_depth_format = vk::Format::eD32Sfloat;

// Images that shaders read, see scene_common.slang.
struct SceneImages
{
	vkte::ImageHandle behind;
	vkte::ImageHandle depth;
	vkte::ImageHandle occlusion;
	vkte::ImageHandle shadows;
};

// What covers all of the picture: the sky behind everything, how much of its light gets into corners, and the last step that brings the brightness into the range of the display.
class ScreenRenderer : public vkte::Component
{
public:
	const char* name() const override { return "screen_renderer"; }
	// frame_settings are those of the window
	void declare_resources(vkte::ResourceDeclarations& declarations, vkte::MemoryManager& memory_manager, const vkte::FrameSettings& frame_settings) override;
	void destruct(vkte::MemoryManager& memory_manager) override;

	// the picture before the last step; the GPU must not use the old one anymore
	void resize(vkte::MemoryManager& memory_manager, vk::Extent2D new_size);
	vkte::Image& get_scene_image(vkte::MemoryManager& memory_manager) const { return memory_manager.get_image(scene_image); }
	vkte::Image& get_depth_image(vkte::MemoryManager& memory_manager) const { return memory_manager.get_image(depth_image); }
	SceneImages get_images() const { return {.behind = behind_image, .depth = behind_depth_image, .occlusion = occlusion_images[1]}; }
	// From the depth of all that is solid, which has to be in a layout for reading. Outside of any other rendering.
	void draw_occlusion(const vkte::Engine& engine, vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, const Camera& camera, vkte::BufferHandle scene) const;
	// Copies the picture and its depth for the water, before that is drawn. Both have to be in the layouts of attachments, and are so afterwards.
	void copy_scene(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb) const;
	// where nothing is yet; the scene is that of the model renderer
	void draw_sky(const vkte::Engine& engine, vk::CommandBuffer cb, const Camera& camera, vkte::BufferHandle scene) const;
	// into the window
	void draw_picture(const vkte::Engine& engine, vk::CommandBuffer cb, float exposure, const Tint& tint) const;

private:
	vkte::PipelineHandle sky_pipeline;
	vkte::PipelineHandle picture_pipeline;
	vkte::PipelineHandle occlusion_pipeline;
	vkte::PipelineHandle blur_pipeline;
	vk::Extent2D size;
	vkte::ImageHandle scene_image;
	vkte::ImageHandle depth_image;
	vkte::ImageHandle behind_image;
	vkte::ImageHandle behind_depth_image;
	// as it is found, and then without its noise
	std::array<vkte::ImageHandle, 2> occlusion_images;
};
} // namespace render
