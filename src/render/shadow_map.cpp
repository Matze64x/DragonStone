#include "render/shadow_map.hpp"

#include <algorithm>
#include <cmath>

#include "vkte/image.hpp"

namespace render
{
namespace
{
constexpr uint32_t resolution = 2048;
// where the parts end, relative to the distance up to which there are shadows
constexpr std::array<float, cascade_count> ends{0.03f, 0.11f, 0.36f, 1.0f};
// what casts a shadow into a part is that much closer to the sun, at most; relative to that distance as well
constexpr float caster_distance = 1.2f;
// each part is drawn in one of that many frames
constexpr std::array<uint32_t, cascade_count> periods{1, 1, 2, 3};
// how much larger those are that aren't drawn in every frame, so that the camera can move meanwhile
constexpr float spare_room = 1.08f;
// The shaders don't use the edge of an image. Has to be at most what scene_common.slang has.
constexpr float usable_part = 0.98f;
constexpr float bias_in_texels = 1.5f;
constexpr vk::PipelineStageFlags2 depth_stages = vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests;
} // namespace

void ShadowMap::construct(vkte::MemoryManager& memory_manager)
{
	for (Cascade& cascade : cascades)
	{
		vkte::Image::Settings settings;
		settings.width = resolution;
		settings.height = resolution;
		settings.format = shadow_format;
		settings.usage_flags = vk::ImageUsageFlagBits::eDepthStencilAttachment | vk::ImageUsageFlagBits::eSampled;
		settings.queues = QueueFamilyFlags::Graphics;
		settings.sampler = {.filter = vk::Filter::eNearest, .address_mode_u = vk::SamplerAddressMode::eClampToEdge, .address_mode_v = vk::SamplerAddressMode::eClampToEdge, .max_anisotropy = 1.0f};
		settings.descriptor_layout = vk::ImageLayout::eShaderReadOnlyOptimal;
		cascade.image = memory_manager.add_bindless_image("shadow map", settings);
	}
}

void ShadowMap::destruct(vkte::MemoryManager& memory_manager)
{
	for (const Cascade& cascade : cascades) memory_manager.destroy(cascade.image);
}

void ShadowMap::update(const View& view)
{
	const float max_distance = view.environment.shadow_distance;
	if (max_distance <= 0.0f || view.environment.sun_color == glm::vec3(0.0f)) return reset();
	const glm::vec3 to_sun = view.environment.sun_direction;
	const glm::vec3 right = glm::normalize(glm::cross(std::abs(to_sun.z) > 0.99f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f), to_sun));
	const glm::vec3 up = glm::cross(to_sun, right);

	// the directions of the picture's corners, up to a depth of 1
	const glm::mat4 from_clip_space = glm::inverse(view.camera.view_projection);
	const auto unproject = [&](glm::vec2 corner, float depth)
	{
		const glm::vec4 point = from_clip_space * glm::vec4(corner, depth, 1.0f);
		return glm::vec3(point) / point.w;
	};
	const glm::vec3 forward = glm::normalize(unproject(glm::vec2(0.0f), 0.5f) - view.camera.position);
	std::array<glm::vec3, 4> corners;
	for (std::size_t i = 0; i < corners.size(); i++)
	{
		const glm::vec3 direction = unproject({i % 2 == 0 ? -1.0f : 1.0f, i < 2 ? -1.0f : 1.0f}, 0.5f) - view.camera.position;
		corners[i] = direction / glm::dot(direction, forward);
	}

	float start = 0.0f;
	for (std::size_t i = 0; i < cascade_count; i++)
	{
		const float end = max_distance * ends[i];
		// A sphere around the part keeps its size while the camera turns. It touches the corners at both ends.
		const float slope = glm::length(corners[0] - forward);
		const float center_depth = std::min((start + end) / 2.0f * (1.0f + slope * slope), end);
		const float needed_radius = std::ceil(std::max(glm::length(glm::vec2(end - center_depth, end * slope)), glm::length(glm::vec2(center_depth - start, start * slope))));
		const glm::vec3 center = view.camera.position + forward * center_depth;
		start = end;
		Covered& old = covered[i];
		constexpr float same_direction = 0.999999f;
		const bool is_covered = old.age && glm::dot(old.to_sun, to_sun) > same_direction && glm::distance(old.center, center) + needed_radius <= old.radius * usable_part;
		cascades[i].is_due = !is_covered || *old.age + 1 >= periods[i];
		if (!cascades[i].is_due)
		{
			(*old.age)++;
			continue;
		}
		const float radius = periods[i] > 1 ? std::ceil(needed_radius * spare_room) : needed_radius;
		// it has no age until it is really drawn
		old = {.center = center, .radius = radius, .to_sun = to_sun, .age = std::nullopt};
		const float texel_size = 2.0f * radius / float(resolution);
		// moves in steps of whole texels, or the edges of shadows would crawl
		const glm::vec2 middle = glm::floor(glm::vec2(glm::dot(center, right), glm::dot(center, up)) / texel_size) * texel_size;
		const float depth_range = 2.0f * radius + max_distance * caster_distance;
		const float first_depth = -glm::dot(center, to_sun) - radius - max_distance * caster_distance;
		cascades[i].view_projection = glm::transpose(glm::mat4(glm::vec4(right / radius, -middle.x / radius), glm::vec4(up / radius, -middle.y / radius), glm::vec4(-to_sun / depth_range, -first_depth / depth_range), glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)));
		cascades[i].texel_size = texel_size;
		cascades[i].bias = bias_in_texels * texel_size / depth_range;
	}
}

void ShadowMap::begin(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, std::size_t cascade) const
{
	vkte::Image& image = memory_manager.get_image(cascades[cascade].image);
	// the previous frame may still read it
	vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{
		.image = image.get_image(),
		.range = {.aspect = vk::ImageAspectFlagBits::eDepth},
		.old_layout = vk::ImageLayout::eUndefined,
		.new_layout = vk::ImageLayout::eDepthStencilAttachmentOptimal,
		.src_stage = vk::PipelineStageFlagBits2::eFragmentShader,
		.dst_stage = depth_stages,
		.dst_access = vk::AccessFlagBits2::eDepthStencilAttachmentRead | vk::AccessFlagBits2::eDepthStencilAttachmentWrite
	});
	vk::RenderingAttachmentInfo depth_attachment;
	depth_attachment.imageView = image.get_view();
	depth_attachment.imageLayout = vk::ImageLayout::eDepthStencilAttachmentOptimal;
	depth_attachment.loadOp = vk::AttachmentLoadOp::eClear;
	depth_attachment.storeOp = vk::AttachmentStoreOp::eStore;
	depth_attachment.clearValue.depthStencil = vk::ClearDepthStencilValue(1.0f, 0);
	const vk::Rect2D area(vk::Offset2D(0, 0), vk::Extent2D(resolution, resolution));
	vk::RenderingInfo rendering_info;
	rendering_info.renderArea = area;
	rendering_info.layerCount = 1;
	rendering_info.pDepthAttachment = &depth_attachment;
	cb.beginRendering(rendering_info);
	cb.setViewportWithCount(vk::Viewport(0.0f, 0.0f, float(resolution), float(resolution), 0.0f, 1.0f));
	cb.setScissorWithCount(area);
}

void ShadowMap::end(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, std::size_t cascade)
{
	cb.endRendering();
	covered[cascade].age = 0;
	vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{
		.image = memory_manager.get_image(cascades[cascade].image).get_image(),
		.range = {.aspect = vk::ImageAspectFlagBits::eDepth},
		.old_layout = vk::ImageLayout::eDepthStencilAttachmentOptimal,
		.new_layout = vk::ImageLayout::eShaderReadOnlyOptimal,
		.src_stage = depth_stages,
		.src_access = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
		.dst_stage = vk::PipelineStageFlagBits2::eFragmentShader,
		.dst_access = vk::AccessFlagBits2::eShaderSampledRead
	});
}
} // namespace render
