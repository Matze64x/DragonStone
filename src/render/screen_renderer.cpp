#include "render/screen_renderer.hpp"

#include <algorithm>
#include <tuple>

#include "vkte/image.hpp"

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

// laid out like in occlusion.frag.slang
struct OcclusionConstants
{
	glm::mat4 from_clip_space;
	vkte::BufferHandle scene;
	vkte::ImageHandle depth;
};
static_assert(sizeof(OcclusionConstants) == 80);

// laid out like in occlusion_blur.frag.slang
struct BlurConstants
{
	vkte::BufferHandle scene;
	vkte::ImageHandle depth;
	vkte::ImageHandle image;
};
static_assert(sizeof(BlurConstants) == 24);

constexpr vk::Format occlusion_format = vk::Format::eR8Unorm;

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
	settings.depth_format = scene_depth_format;
	settings.pcrs.emplace_back(push_constant_stages, 0, uint32_t(sizeof(SkyConstants)));
	sky_pipeline = declarations.add_pipeline(settings);
	settings.shaders.clear();
	settings.shaders.emplace_back("screen.vert.slang", vk::ShaderStageFlagBits::eVertex);
	settings.shaders.emplace_back("picture.frag.slang", vk::ShaderStageFlagBits::eFragment);
	settings.color_formats = {frame_settings.color_format};
	settings.depth_format = frame_settings.depth_format;
	settings.pcrs.clear();
	settings.pcrs.emplace_back(push_constant_stages, 0, uint32_t(sizeof(PictureConstants)));
	picture_pipeline = declarations.add_pipeline(settings);
	settings.color_formats = {occlusion_format};
	settings.depth_format = vk::Format::eUndefined;
	for (const auto& [shader, constant_size, pipeline] : {std::tuple("occlusion.frag.slang", sizeof(OcclusionConstants), &occlusion_pipeline), std::tuple("occlusion_blur.frag.slang", sizeof(BlurConstants), &blur_pipeline)})
	{
		settings.shaders.clear();
		settings.shaders.emplace_back("screen.vert.slang", vk::ShaderStageFlagBits::eVertex);
		settings.shaders.emplace_back(shader, vk::ShaderStageFlagBits::eFragment);
		settings.pcrs.clear();
		settings.pcrs.emplace_back(push_constant_stages, 0, uint32_t(constant_size));
		*pipeline = declarations.add_pipeline(settings);
	}
}

void ScreenRenderer::destruct(vkte::MemoryManager& memory_manager)
{
	for (const vkte::ImageHandle& image : {scene_image, depth_image, behind_image, behind_depth_image, occlusion_images[0], occlusion_images[1]})
	{
		if (image.valid()) memory_manager.destroy(image);
	}
}

void ScreenRenderer::resize(vkte::MemoryManager& memory_manager, vk::Extent2D new_size)
{
	using Usage = vk::ImageUsageFlagBits;
	destruct(memory_manager);
	size = new_size;
	const auto add_image = [&](const char* image_name, vk::Extent2D extent, vk::Format format, vk::ImageUsageFlags usage)
	{
		vkte::Image::Settings settings;
		settings.width = extent.width;
		settings.height = extent.height;
		settings.format = format;
		settings.usage_flags = usage | Usage::eSampled;
		settings.queues = QueueFamilyFlags::Graphics;
		settings.sampler = {.filter = format == scene_depth_format ? vk::Filter::eNearest : vk::Filter::eLinear, .address_mode_u = vk::SamplerAddressMode::eClampToEdge, .address_mode_v = vk::SamplerAddressMode::eClampToEdge, .max_anisotropy = 1.0f};
		settings.descriptor_layout = vk::ImageLayout::eShaderReadOnlyOptimal;
		return memory_manager.add_bindless_image(image_name, settings);
	};
	scene_image = add_image("scene", size, scene_format, Usage::eColorAttachment | Usage::eTransferSrc);
	depth_image = add_image("scene depth", size, scene_depth_format, Usage::eDepthStencilAttachment | Usage::eTransferSrc);
	behind_image = add_image("behind the water", size, scene_format, Usage::eTransferDst);
	behind_depth_image = add_image("depth behind the water", size, scene_depth_format, Usage::eTransferDst);
	const vk::Extent2D half(std::max(size.width / 2, 1u), std::max(size.height / 2, 1u));
	for (vkte::ImageHandle& image : occlusion_images) image = add_image("occlusion", half, occlusion_format, Usage::eColorAttachment);
}

void ScreenRenderer::draw_occlusion(const vkte::Engine& engine, vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, const Camera& camera, vkte::BufferHandle scene) const
{
	const vk::Extent2D half(std::max(size.width / 2, 1u), std::max(size.height / 2, 1u));
	for (std::size_t i = 0; i < occlusion_images.size(); i++)
	{
		vkte::Image& image = memory_manager.get_image(occlusion_images[i]);
		vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{
			.image = image.get_image(),
			.old_layout = vk::ImageLayout::eUndefined,
			.new_layout = vk::ImageLayout::eColorAttachmentOptimal,
			.src_stage = vk::PipelineStageFlagBits2::eFragmentShader,
			.dst_stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			.dst_access = vk::AccessFlagBits2::eColorAttachmentWrite
		});
		vk::RenderingAttachmentInfo attachment;
		attachment.imageView = image.get_view();
		attachment.imageLayout = vk::ImageLayout::eColorAttachmentOptimal;
		attachment.loadOp = vk::AttachmentLoadOp::eDontCare;
		attachment.storeOp = vk::AttachmentStoreOp::eStore;
		vk::RenderingInfo rendering_info;
		rendering_info.renderArea = vk::Rect2D(vk::Offset2D(0, 0), half);
		rendering_info.layerCount = 1;
		rendering_info.setColorAttachments(attachment);
		cb.beginRendering(rendering_info);
		const vkte::PipelineHandle pipeline = i == 0 ? occlusion_pipeline : blur_pipeline;
		engine.bind(cb, pipeline);
		cb.setViewportWithCount(vk::Viewport(0.0f, 0.0f, float(half.width), float(half.height), 0.0f, 1.0f));
		cb.setScissorWithCount(rendering_info.renderArea);
		cb.setCullMode(vk::CullModeFlagBits::eNone);
		cb.setDepthTestEnable(VK_FALSE);
		cb.setDepthWriteEnable(VK_FALSE);
		if (i == 0)
		{
			const OcclusionConstants constants{.from_clip_space = glm::inverse(camera.view_projection), .scene = scene, .depth = depth_image};
			cb.pushConstants(engine.get_pipeline_layout(pipeline), push_constant_stages, 0, sizeof(constants), &constants);
		}
		else
		{
			const BlurConstants constants{.scene = scene, .depth = depth_image, .image = occlusion_images[0]};
			cb.pushConstants(engine.get_pipeline_layout(pipeline), push_constant_stages, 0, sizeof(constants), &constants);
		}
		cb.draw(3, 1, 0, 0);
		cb.endRendering();
		cb.setDepthTestEnable(VK_TRUE);
		vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{
			.image = image.get_image(),
			.old_layout = vk::ImageLayout::eColorAttachmentOptimal,
			.new_layout = vk::ImageLayout::eShaderReadOnlyOptimal,
			.src_stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
			.src_access = vk::AccessFlagBits2::eColorAttachmentWrite,
			.dst_stage = vk::PipelineStageFlagBits2::eFragmentShader,
			.dst_access = vk::AccessFlagBits2::eShaderSampledRead
		});
	}
}

void ScreenRenderer::copy_scene(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb) const
{
	using Stage = vk::PipelineStageFlagBits2;
	using Access = vk::AccessFlagBits2;
	struct Copy
	{
		vkte::ImageHandle from;
		vkte::ImageHandle to;
		vk::ImageAspectFlagBits aspect;
		vk::ImageLayout layout;
		vk::PipelineStageFlags2 stages;
		vk::AccessFlags2 write;
		vk::AccessFlags2 read;
	};
	const std::array<Copy, 2> copies{{{scene_image, behind_image, vk::ImageAspectFlagBits::eColor, vk::ImageLayout::eColorAttachmentOptimal, Stage::eColorAttachmentOutput, Access::eColorAttachmentWrite, Access::eColorAttachmentRead},
		{depth_image, behind_depth_image, vk::ImageAspectFlagBits::eDepth, vk::ImageLayout::eDepthStencilAttachmentOptimal, Stage::eEarlyFragmentTests | Stage::eLateFragmentTests, Access::eDepthStencilAttachmentWrite, Access::eDepthStencilAttachmentRead}}};
	for (const Copy& copy : copies)
	{
		const vk::Image from = memory_manager.get_image(copy.from).get_image();
		const vk::Image to = memory_manager.get_image(copy.to).get_image();
		vkte::perform_image_layout_transition(cb, std::vector<vkte::ImageTransitionDescription>{
			{.image = from, .range = {.aspect = copy.aspect}, .old_layout = copy.layout, .new_layout = vk::ImageLayout::eTransferSrcOptimal, .src_stage = copy.stages, .src_access = copy.write, .dst_stage = Stage::eCopy, .dst_access = Access::eTransferRead},
			{.image = to, .range = {.aspect = copy.aspect}, .old_layout = vk::ImageLayout::eUndefined, .new_layout = vk::ImageLayout::eTransferDstOptimal, .src_stage = Stage::eFragmentShader, .dst_stage = Stage::eCopy, .dst_access = Access::eTransferWrite}});
		const vk::ImageSubresourceLayers layers(copy.aspect, 0, 0, 1);
		cb.copyImage(from, vk::ImageLayout::eTransferSrcOptimal, to, vk::ImageLayout::eTransferDstOptimal, vk::ImageCopy(layers, {}, layers, {}, vk::Extent3D(size, 1)));
		vkte::perform_image_layout_transition(cb, std::vector<vkte::ImageTransitionDescription>{
			{.image = from, .range = {.aspect = copy.aspect}, .old_layout = vk::ImageLayout::eTransferSrcOptimal, .new_layout = copy.layout, .src_stage = Stage::eCopy, .dst_stage = copy.stages, .dst_access = copy.write | copy.read},
			{.image = to, .range = {.aspect = copy.aspect}, .old_layout = vk::ImageLayout::eTransferDstOptimal, .new_layout = vk::ImageLayout::eShaderReadOnlyOptimal, .src_stage = Stage::eCopy, .src_access = Access::eTransferWrite, .dst_stage = Stage::eFragmentShader, .dst_access = Access::eShaderSampledRead}});
	}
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
