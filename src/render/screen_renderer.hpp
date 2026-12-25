#pragma once

#include <array>

#include "render/view.hpp"
#include "vkte/component.hpp"
#include "vkte/engine.hpp"

namespace render
{
// brightness is stored without a limit until the whole picture is there
constexpr vk::Format scene_format = vk::Format::eR16G16B16A16Sfloat;

// What covers all of the picture: the sky behind everything, and the last step that brings the brightness into the range of the display.
class ScreenRenderer : public vkte::Component
{
public:
	const char* name() const override { return "screen_renderer"; }
	// frame_settings are those of the window
	void declare_resources(vkte::ResourceDeclarations& declarations, vkte::MemoryManager& memory_manager, const vkte::FrameSettings& frame_settings) override;
	void destruct(vkte::MemoryManager& memory_manager) override;

	// the picture before the last step; the GPU must not use the old one anymore
	void resize(vkte::MemoryManager& memory_manager, vk::Extent2D size);
	vkte::Image& get_scene_image(vkte::MemoryManager& memory_manager) const { return memory_manager.get_image(scene_image); }
	// where nothing is yet; the scene is that of the model renderer
	void draw_sky(const vkte::Engine& engine, vk::CommandBuffer cb, const Camera& camera, vkte::BufferHandle scene) const;
	// into the window
	void draw_picture(const vkte::Engine& engine, vk::CommandBuffer cb, float exposure, const Tint& tint) const;

private:
	vkte::PipelineHandle sky_pipeline;
	vkte::PipelineHandle picture_pipeline;
	vkte::ImageHandle scene_image;
};
} // namespace render
