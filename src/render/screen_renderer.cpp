#include "render/screen_renderer.hpp"

namespace render
{
namespace
{
constexpr vk::ShaderStageFlags push_constant_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;

// laid out like in sky.frag.slang
struct SkyConstants
{
	glm::mat4 from_clip_space;
	vkte::BufferHandle scene;
};
static_assert(sizeof(SkyConstants) == 72);

// laid out like in picture.frag.slang
struct PictureConstants
{
	vkte::ImageHandle image;
	float exposure;
	glm::vec3 middle_tint;
	glm::vec3 edge_tint;
};
static_assert(sizeof(PictureConstants) == 36);
} // namespace

void ScreenRenderer::declare_resources(vkte::ResourceDeclarations& declarations, vkte::MemoryManager&, const vkte::FrameSettings& frame_settings)
{
	vkte::Pipeline::GraphicsSettings settings;
	settings.shaders.emplace_back("screen.vert.slang", vk::ShaderStageFlagBits::eVertex);
	settings.shaders.emplace_back("sky.frag.slang", vk::ShaderStageFlagBits::eFragment);
	settings.color_formats = {scene_format};
	settings.depth_format = frame_settings.depth_format;
	settings.pcrs.emplace_back(push_constant_stages, 0, uint32_t(sizeof(SkyConstants)));
	sky_pipeline = declarations.add_pipeline(settings);
	settings.shaders.clear();
	settings.shaders.emplace_back("screen.vert.slang", vk::ShaderStageFlagBits::eVertex);
	settings.shaders.emplace_back("picture.frag.slang", vk::ShaderStageFlagBits::eFragment);
	settings.color_formats = {frame_settings.color_format};
	settings.pcrs.clear();
	settings.pcrs.emplace_back(push_constant_stages, 0, uint32_t(sizeof(PictureConstants)));
	picture_pipeline = declarations.add_pipeline(settings);
}

void ScreenRenderer::destruct(vkte::MemoryManager& memory_manager)
{
	if (scene_image.valid()) memory_manager.destroy(scene_image);
}

void ScreenRenderer::resize(vkte::MemoryManager& memory_manager, vk::Extent2D size)
{
	if (scene_image.valid()) memory_manager.destroy(scene_image);
	vkte::Image::Settings settings;
	settings.width = size.width;
	settings.height = size.height;
	settings.format = scene_format;
	settings.usage_flags = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled;
	settings.queues = QueueFamilyFlags::Graphics;
	settings.descriptor_layout = vk::ImageLayout::eShaderReadOnlyOptimal;
	scene_image = memory_manager.add_bindless_image("scene", settings);
}

void ScreenRenderer::draw_sky(const vkte::Engine& engine, vk::CommandBuffer cb, const Camera& camera, vkte::BufferHandle scene) const
{
	engine.bind(cb, sky_pipeline);
	cb.setCullMode(vk::CullModeFlagBits::eNone);
	cb.setDepthWriteEnable(VK_FALSE);
	// it is as far away as possible
	cb.setDepthCompareOp(vk::CompareOp::eLessOrEqual);
	const SkyConstants constants{.from_clip_space = glm::inverse(camera.view_projection), .scene = scene};
	cb.pushConstants(engine.get_pipeline_layout(sky_pipeline), push_constant_stages, 0, sizeof(constants), &constants);
	cb.draw(3, 1, 0, 0);
}

void ScreenRenderer::draw_picture(const vkte::Engine& engine, vk::CommandBuffer cb, float exposure, const Tint& tint) const
{
	engine.bind(cb, picture_pipeline);
	cb.setCullMode(vk::CullModeFlagBits::eNone);
	cb.setDepthTestEnable(VK_FALSE);
	cb.setDepthWriteEnable(VK_FALSE);
	const PictureConstants constants{.image = scene_image, .exposure = exposure, .middle_tint = tint.middle, .edge_tint = tint.edge};
	cb.pushConstants(engine.get_pipeline_layout(picture_pipeline), push_constant_stages, 0, sizeof(constants), &constants);
	cb.draw(3, 1, 0, 0);
}
} // namespace render
