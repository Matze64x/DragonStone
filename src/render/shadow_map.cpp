#include "render/shadow_map.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "vkte/image.hpp"

namespace render
{
namespace
{
// of each part, like in scene_common.slang
constexpr uint32_t resolution = 2048;
// up to which distance from the camera the parts are, relative to that up to which there are shadows
constexpr std::array<float, cascade_count> ends{0.032f, 0.11f, 0.36f, 1.0f};
// how much larger they are, so that the camera can move for a while
constexpr std::array<float, cascade_count> spare_room{1.3f, 1.2f, 1.15f, 1.1f};
// the last ones without anything that moves
constexpr std::size_t moving_count = 3;
// what casts a shadow into a part is that much closer to the sun, at most; relative to the distance of all shadows
constexpr float caster_distance = 1.2f;
// The shaders don't use the edge of an image. Has to be at most what scene_common.slang has.
constexpr float usable_part = 0.98f;
constexpr float bias_in_texels = 1.5f;
constexpr vk::PipelineStageFlags2 depth_stages = vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests;
} // namespace

void ShadowMap::construct(vkte::MemoryManager& memory_manager)
{
	using Usage = vk::ImageUsageFlagBits;
	const auto add_image = [&](const char* name, vk::ImageUsageFlags usage)
	{
		vkte::Image::Settings settings;
		settings.width = resolution * 2;
		settings.height = resolution * 2;
		settings.format = shadow_format;
		settings.usage_flags = Usage::eDepthStencilAttachment | Usage::eSampled | usage;
		settings.queues = QueueFamilyFlags::Graphics;
		settings.sampler = {.filter = vk::Filter::eNearest, .address_mode_u = vk::SamplerAddressMode::eClampToEdge, .address_mode_v = vk::SamplerAddressMode::eClampToEdge, .max_anisotropy = 1.0f};
		settings.descriptor_layout = vk::ImageLayout::eShaderReadOnlyOptimal;
		return memory_manager.add_bindless_image(name, settings);
	};
	image = add_image("shadow map", Usage::eTransferDst);
	still_image = add_image("shadow map of what stands still", Usage::eTransferSrc);
	for (std::size_t i = 0; i < cascade_count; i++) cascades[i].has_moving = i < moving_count;
}

void ShadowMap::destruct(vkte::MemoryManager& memory_manager)
{
	memory_manager.destroy(image);
	memory_manager.destroy(still_image);
}

void ShadowMap::update(const View& view, uint64_t still_version)
{
	const float max_distance = view.environment.shadow_distance;
	if (max_distance <= 0.0f || view.environment.sun_color == glm::vec3(0.0f)) return reset();
	const glm::vec3 to_sun = view.environment.sun_direction;
	const glm::vec3 right = glm::normalize(glm::cross(std::abs(to_sun.z) > 0.99f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f), to_sun));
	const glm::vec3 up = glm::cross(to_sun, right);
	const glm::vec3 center = view.camera.position;
	// what can wait is drawn one after the other, so that no frame takes long
	bool is_busy = false;
	for (std::size_t i = 0; i < cascade_count; i++)
	{
		const float needed_radius = max_distance * ends[i];
		cascades[i].end = needed_radius;
		const Covered& old = covered[i];
		constexpr float same_direction = 0.999999f;
		const float spare = old.radius * usable_part - needed_radius;
		const float way = glm::distance(old.center, center);
		const bool is_usable = old.is_there && glm::dot(old.to_sun, to_sun) > same_direction && way <= spare;
		const bool can_wait = old.still_version == still_version && way < spare * 0.6f;
		cascades[i].is_due = !is_usable || (!can_wait && !is_busy);
		if (!cascades[i].is_due) continue;
		is_busy = true;
		const float radius = needed_radius * spare_room[i];
		// it isn't there until it is really drawn
		covered[i] = {.center = center, .radius = radius, .to_sun = to_sun, .still_version = still_version};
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

void ShadowMap::draw(vkte::MemoryManager& memory_manager, vk::CommandBuffer cb, const std::function<void(std::size_t cascade, bool is_still)>& draw_things, const std::array<Area, cascade_count>& moving_areas)
{
	using Stage = vk::PipelineStageFlagBits2;
	using Access = vk::AccessFlagBits2;
	using Layout = vk::ImageLayout;
	constexpr vk::AccessFlags2 depth_access = Access::eDepthStencilAttachmentRead | Access::eDepthStencilAttachmentWrite;
	const auto change_layout = [&](vkte::ImageHandle changed, Layout from, Layout to, vk::PipelineStageFlags2 from_stage, vk::AccessFlags2 from_access, vk::PipelineStageFlags2 to_stage, vk::AccessFlags2 to_access)
	{
		vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{.image = memory_manager.get_image(changed).get_image(), .range = {.aspect = vk::ImageAspectFlagBits::eDepth}, .old_layout = from, .new_layout = to, .src_stage = from_stage, .src_access = from_access, .dst_stage = to_stage, .dst_access = to_access});
	};
	const auto get_corner = [](std::size_t cascade) { return vk::Offset2D(int32_t(cascade % 2 * resolution), int32_t(cascade / 2 * resolution)); };
	const auto draw_into = [&](vkte::ImageHandle target, std::size_t cascade, bool is_still)
	{
		vk::RenderingAttachmentInfo depth_attachment;
		depth_attachment.imageView = memory_manager.get_image(target).get_view();
		depth_attachment.imageLayout = Layout::eDepthStencilAttachmentOptimal;
		depth_attachment.loadOp = is_still ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eLoad;
		depth_attachment.storeOp = vk::AttachmentStoreOp::eStore;
		depth_attachment.clearValue.depthStencil = vk::ClearDepthStencilValue(1.0f, 0);
		const vk::Offset2D corner = get_corner(cascade);
		const vk::Rect2D area(corner, vk::Extent2D(resolution, resolution));
		vk::RenderingInfo rendering_info;
		rendering_info.renderArea = area;
		rendering_info.layerCount = 1;
		rendering_info.pDepthAttachment = &depth_attachment;
		cb.beginRendering(rendering_info);
		cb.setViewportWithCount(vk::Viewport(float(corner.x), float(corner.y), float(resolution), float(resolution), 0.0f, 1.0f));
		cb.setScissorWithCount(area);
		draw_things(cascade, is_still);
		cb.endRendering();
	};

	const auto is_due = [&](std::size_t i, bool has_moving) { return cascades[i].is_due && cascades[i].has_moving == has_moving; };
	const auto any = [](const auto& condition)
	{
		for (std::size_t i = 0; i < cascade_count; i++)
		{
			if (condition(i)) return true;
		}
		return false;
	};
	// the previous frame may still read them
	if (any([&](std::size_t i) { return is_due(i, true); }))
	{
		change_layout(still_image, has_begun ? Layout::eTransferSrcOptimal : Layout::eUndefined, Layout::eDepthStencilAttachmentOptimal, Stage::eCopy, {}, depth_stages, depth_access);
		for (std::size_t i = 0; i < cascade_count; i++)
		{
			if (is_due(i, true)) draw_into(still_image, i, true);
		}
		change_layout(still_image, Layout::eDepthStencilAttachmentOptimal, Layout::eTransferSrcOptimal, depth_stages, Access::eDepthStencilAttachmentWrite, Stage::eCopy, Access::eTransferRead);
	}

	std::vector<vk::ImageCopy> regions;
	for (std::size_t i = 0; i < cascade_count; i++)
	{
		if (!cascades[i].has_moving) continue;
		Area changed = covered[i].moving_area;
		changed.add(moving_areas[i]);
		if (cascades[i].is_due) changed = {.start = glm::vec2(-1.0f), .end = glm::vec2(1.0f)};
		covered[i].moving_area = moving_areas[i];
		const auto to_texel = [](float place) { return int32_t(std::clamp((place * 0.5f + 0.5f) * float(resolution), 0.0f, float(resolution))); };
		const glm::ivec2 start(to_texel(changed.start.x), to_texel(changed.start.y));
		const glm::ivec2 end(std::min(to_texel(changed.end.x) + 1, int32_t(resolution)), std::min(to_texel(changed.end.y) + 1, int32_t(resolution)));
		if (changed.is_empty() || end.x <= start.x || end.y <= start.y) continue;
		const vk::ImageSubresourceLayers layers(vk::ImageAspectFlagBits::eDepth, 0, 0, 1);
		const vk::Offset3D place(get_corner(i).x + start.x, get_corner(i).y + start.y, 0);
		regions.emplace_back(layers, place, layers, place, vk::Extent3D(uint32_t(end.x - start.x), uint32_t(end.y - start.y), 1));
	}
	const bool draws_moving = any([&](std::size_t i) { return cascades[i].has_moving && !moving_areas[i].is_empty(); });
	const bool draws_far = any([&](std::size_t i) { return is_due(i, false); });
	Layout layout = has_begun ? Layout::eShaderReadOnlyOptimal : Layout::eUndefined;
	vk::PipelineStageFlags2 stage = Stage::eFragmentShader;
	vk::AccessFlags2 access;
	const auto go_to = [&](Layout next, vk::PipelineStageFlags2 next_stage, vk::AccessFlags2 next_access, vk::AccessFlags2 written)
	{
		if (layout != next) change_layout(image, layout, next, stage, access, next_stage, next_access);
		layout = next;
		stage = next_stage;
		access = written;
	};
	if (!regions.empty())
	{
		go_to(Layout::eTransferDstOptimal, Stage::eCopy, Access::eTransferWrite, Access::eTransferWrite);
		cb.copyImage(memory_manager.get_image(still_image).get_image(), Layout::eTransferSrcOptimal, memory_manager.get_image(image).get_image(), Layout::eTransferDstOptimal, regions);
	}
	if (draws_moving || draws_far)
	{
		go_to(Layout::eDepthStencilAttachmentOptimal, depth_stages, depth_access, Access::eDepthStencilAttachmentWrite);
		for (std::size_t i = 0; i < cascade_count; i++)
		{
			if (is_due(i, false)) draw_into(image, i, true);
			else if (cascades[i].has_moving && !moving_areas[i].is_empty()) draw_into(image, i, false);
		}
	}
	go_to(Layout::eShaderReadOnlyOptimal, Stage::eFragmentShader, Access::eShaderSampledRead, {});
	for (std::size_t i = 0; i < cascade_count; i++)
	{
		if (cascades[i].is_due) covered[i].is_there = true;
	}
	has_begun = true;
}
} // namespace render
