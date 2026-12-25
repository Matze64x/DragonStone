#include "render/renderer.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <format>
#include <fstream>
#include <stdexcept>

#include <backends/imgui_impl_vulkan.h>
#include <imgui.h>

#include "parallel/for_each.hpp"
#include "profile/profile.hpp"
#include "vkte/image.hpp"
#include "vkte/vkte_log.hpp"

namespace render
{
namespace
{
// FIFO would block for as long as the window isn't visible on Wayland, and the whole game with it
constexpr vkte::PresentSettings usual_present_settings{.mode = vk::PresentModeKHR::eMailbox, .limit_to_refresh_rate = true};

vkte::EngineSettings to_engine_settings(const RendererSettings& settings)
{
	vkte::EngineSettings engine_settings;
	engine_settings.shader_root_dir = settings.shader_directory.empty() ? ENGINE_SHADER_DIR : settings.shader_directory;
	engine_settings.window_title = settings.window_title;
	engine_settings.window_width = settings.window_width;
	engine_settings.window_height = settings.window_height;
	engine_settings.present_settings = usual_present_settings;
	engine_settings.features.swapchain = true;
	engine_settings.features.khronos_validation = settings.validation;
	engine_settings.features.synchronization_validation = settings.validation;
	engine_settings.features.device_features.fault_diagnostics = true;
	engine_settings.features.device_selection.mode = vkte::DeviceSelection::Mode::Automatic;
	engine_settings.features.device_selection.preferred_name = settings.gpu_name;
	return engine_settings;
}
} // namespace

namespace
{
// what is measured on the GPU
constexpr std::array<const char*, 6> gpu_parts{"gpu: 1 shadows", "gpu: 2 depth", "gpu: 3 occlusion", "gpu: 4 solid", "gpu: 5 water and transparent", "gpu: 6 window"};

// a number that is another one if something that stands still is at another place
uint64_t get_still_version(std::span<const ModelInstance> instances)
{
	uint64_t version = 14695981039346656037ull;
	const auto add = [&](uint64_t value) { version = (version ^ value) * 1099511628211ull; };
	for (const ModelInstance& instance : instances)
	{
		if (!instance.is_still || !instance.casts_shadow) continue;
		add(instance.model);
		for (int i = 0; i < 4; i++)
		{
			const std::array<uint32_t, 4> bits = std::bit_cast<std::array<uint32_t, 4>>(instance.transform[i]);
			add(uint64_t(bits[0]) << 32u | bits[1]);
			add(uint64_t(bits[2]) << 32u | bits[3]);
		}
	}
	return version;
}

// each pixel is the average of those that it stands for
Renderer::Picture shrink(const Renderer::Picture& source, uint32_t max_width)
{
	const uint32_t factor = std::max((source.width + max_width - 1) / max_width, 1u);
	Renderer::Picture picture{.width = source.width / factor, .height = source.height / factor, .pixels = {}};
	picture.pixels.reserve(std::size_t(picture.width) * picture.height * 3);
	for (uint32_t y = 0; y < picture.height; y++)
	{
		for (uint32_t x = 0; x < picture.width; x++)
		{
			for (uint32_t channel = 0; channel < 3; channel++)
			{
				uint32_t sum = 0;
				for (uint32_t i = 0; i < factor * factor; i++) sum += source.pixels[(std::size_t(y * factor + i / factor) * source.width + x * factor + i % factor) * 3 + channel];
				picture.pixels.push_back(uint8_t(sum / (factor * factor)));
			}
		}
	}
	return picture;
}
} // namespace

Renderer::Renderer(const RendererSettings& settings) : engine(to_engine_settings(settings))
{
	// it would write where its windows were into the current directory
	ImGui::GetIO().IniFilename = nullptr;
	for (FrameResources& frame : frames)
	{
		frame.image_available = engine.add_semaphore();
		frame.command_buffer = engine.get_command().add_command_buffer(QueueFamilyFlags::Graphics);
	}
	ensure_render_finished_semaphores();

	engine.register_component(model_renderer);
	engine.register_component(particle_renderer);
	engine.register_component(screen_renderer);
	vkte::FrameSettings frame_settings;
	frame_settings.color_format = engine.get_swapchain().get_color_format();
	frame_settings.depth_format = engine.get_swapchain().get_depth_format();
	engine.construct_components(frame_settings);
	static_assert(gpu_parts.size() == part_count && FrameMarkers::part_count == part_count + 1);
	markers.construct(engine);
	if (profile::is_enabled()) timer = engine.add_device_timer(uint32_t(frames.size() * gpu_parts.size()));
	shadow_map.construct(engine.get_memory_manager());
	screen_renderer.resize(engine.get_memory_manager(), engine.get_swapchain().get_extent());
}

Renderer::~Renderer()
{
	try
	{
		engine.wait_idle();
	}
	catch (const vk::DeviceLostError&)
	{
		// then it does nothing anymore either
	}
	markers.destruct(engine);
	for (const auto& [id, picture] : pictures) engine.get_memory_manager().destroy(picture);
	if (moving_picture) engine.get_memory_manager().destroy(moving_picture->image);
	shadow_map.destruct(engine.get_memory_manager());
	engine.destruct_components();
}

uint32_t Renderer::add_model(const model::Model& model)
{
	const model::Model* const pointer = &model;
	return add_models(std::span(&pointer, 1)).front();
}

std::vector<uint32_t> Renderer::add_models(std::span<const model::Model* const> models)
{
	// so that it doesn't need twice the memory of a whole level
	constexpr std::size_t max_byte_size = std::size_t(256) << 20;
	std::vector<std::vector<MeshData>> prepared(models.size());
	parallel::for_each(models.size(), [&](std::size_t i) { prepared[i] = prepare_meshes(*models[i]); });
	std::vector<uint32_t> numbers;
	for (std::size_t i = 0; i < models.size(); i++)
	{
		numbers.push_back(model_renderer.add_model(engine, uploads, *models[i], std::move(prepared[i])));
		if (uploads.get_byte_size() > max_byte_size) uploads.finish(engine);
	}
	return numbers;
}

uint64_t Renderer::add_picture(const model::Texture& texture)
{
	// the window doesn't convert colors, so these have to stay as they are
	Uploads own;
	const vkte::ImageHandle handle = add_texture(engine, own, "picture " + texture.name, texture, ColorSpace::Linear);
	own.finish(engine);
	const vkte::Image& image = engine.get_memory_manager().get_image(handle);
	const uint64_t id = uint64_t(ImGui_ImplVulkan_AddTexture(image.get_sampler(), image.get_view(), VkImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal)));
	pictures.emplace(id, handle);
	return id;
}

void Renderer::remove_pictures(std::span<const uint64_t> ids)
{
	engine.wait_idle();
	for (const uint64_t id : ids)
	{
		const auto picture = pictures.find(id);
		if (picture == pictures.end()) continue;
		ImGui_ImplVulkan_RemoveTexture(VkDescriptorSet(id));
		engine.get_memory_manager().destroy(picture->second);
		pictures.erase(picture);
	}
}

uint64_t Renderer::show_moving_picture(uint32_t width, uint32_t height, std::span<const std::byte> pixels)
{
	engine.wait_idle();
	if (moving_picture && moving_picture->width == width && moving_picture->height == height)
	{
		replace_pixels(engine, moving_picture->image, width, height, pixels);
		return moving_picture->id;
	}
	if (moving_picture)
	{
		ImGui_ImplVulkan_RemoveTexture(VkDescriptorSet(moving_picture->id));
		engine.get_memory_manager().destroy(moving_picture->image);
	}
	formats::NifPixels source{.format = formats::NifPixels::Format::Rgba, .levels = {{.width = width, .height = height, .offset = 0, .byte_size = pixels.size()}}, .face_count = 1, .data = {pixels.begin(), pixels.end()}};
	const model::Texture texture{.name = "moving picture", .pixels = std::make_shared<const formats::NifPixels>(std::move(source)), .repeats_u = false, .repeats_v = false};
	Uploads own;
	const vkte::ImageHandle handle = add_texture(engine, own, texture.name, texture, ColorSpace::Linear);
	own.finish(engine);
	const vkte::Image& image = engine.get_memory_manager().get_image(handle);
	moving_picture = MovingPicture{.image = handle, .id = uint64_t(ImGui_ImplVulkan_AddTexture(image.get_sampler(), image.get_view(), VkImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal))), .width = width, .height = height};
	return moving_picture->id;
}

ImFont* Renderer::add_font(std::vector<std::byte> file, float size)
{
	font_files.push_back(std::move(file));
	ImFontConfig config;
	config.FontDataOwnedByAtlas = false;
	// Latin letters, and dashes, quotation marks and dots of printed texts
	static constexpr std::array<ImWchar, 5> ranges{0x0020, 0x00ff, 0x2010, 0x2026, 0};
	config.GlyphRanges = ranges.data();
	return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(font_files.back().data(), int(font_files.back().size()), size, &config);
}

bool Renderer::draw_frame(const View& view, const std::function<void()>& draw_ui, bool show_debug_window)
{
	if (resize_requested && !resize()) return false;
	workload = std::format("Latest frame: {} models, {} batches of particles\n", view.instances.size(), view.particles.size());

	const FrameResources& frame = frames[engine.get_current_frame()];
	{
		const profile::Scope scope("frame: 2 prepare");
		shadow_map.update(view, get_still_version(view.instances));
		SceneImages images = screen_renderer.get_images();
		images.shadows = shadow_map.get_image();
		model_renderer.prepare(engine, uploads, view, shadow_map.get_cascades(), images);
		particle_renderer.prepare(engine, view);
		uploads.finish(engine);
	}
	{
		const profile::Scope scope("frame: 3 wait");
		engine.begin_frame();
	}
	markers.begin_frame(engine);
	if (timer)
	{
		for (std::size_t i = 0; i < gpu_parts.size(); i++)
		{
			if (const double milliseconds = engine.get(*timer).get_result(uint32_t(engine.get_current_frame() * gpu_parts.size() + i)); milliseconds >= 0.0) profile::add(gpu_parts[i], float(milliseconds));
		}
	}
	{
		const profile::Scope scope("frame: 4 write data");
		model_renderer.write_frame_data(engine);
		particle_renderer.write_frame_data(engine);
	}
	const std::optional<uint32_t> image_idx = acquire_image(frame);
	if (!image_idx)
	{
		engine.end_frame();
		return false;
	}

	std::optional<vkte::ResourceHandle> screenshot_buffer;
	if (screenshot_path) screenshot_buffer = create_screenshot_buffer();
	std::optional<vkte::ResourceHandle> picture_buffer;
	if (picture_request) picture_buffer = create_screenshot_buffer();

	vkte::Command& command = engine.get_command();
	const vk::CommandBuffer cb = command.begin(frame.command_buffer);
	{
		const profile::Scope scope("frame: 5 record");
		record(cb, *image_idx, view, draw_ui, show_debug_window, screenshot_buffer, picture_buffer);
	}
	markers.mark(engine, cb, part_count);
	cb.end();

	const vk::SemaphoreSubmitInfo wait_info(engine.get(frame.image_available), 0, vk::PipelineStageFlagBits2::eColorAttachmentOutput);
	const vk::SemaphoreSubmitInfo signal_info(engine.get(render_finished[*image_idx]), 0, vk::PipelineStageFlagBits2::eAllCommands);
	const vk::CommandBufferSubmitInfo command_buffer_info(cb);
	command.submit_graphics(vk::SubmitInfo2({}, wait_info, command_buffer_info, signal_info));
	present(*image_idx);

	if (screenshot_buffer)
	{
		engine.wait_idle();
		write_screenshot(*screenshot_buffer, *screenshot_path);
		engine.get_storage().destroy(*screenshot_buffer);
		screenshot_path.reset();
	}
	if (picture_buffer)
	{
		engine.wait_idle();
		const PictureRequest request = std::move(*picture_request);
		picture_request.reset();
		Picture picture = read_picture(*picture_buffer);
		engine.get_storage().destroy(*picture_buffer);
		request.function(shrink(picture, request.max_width));
	}
	engine.end_frame();
	return true;
}

void Renderer::set_mouse_captured(bool is_captured)
{
	if (engine.get_window().get_relative_mouse_mode() != is_captured) engine.get_window().set_relative_mouse_mode(is_captured);
}

std::string Renderer::get_gpu_name() const
{
	return engine.get_physical_device_properties().deviceName.data();
}

std::string Renderer::describe_graphics()
{
	const vk::PhysicalDeviceProperties properties = engine.get_physical_device_properties();
	const vk::Extent2D extent = engine.get_swapchain().get_extent();
	return std::format("GPU: {}, vendor 0x{:04x}, device 0x{:04x}, driver 0x{:08x}, Vulkan {}.{}.{}\nPicture: {} x {}\n", properties.deviceName.data(), properties.vendorID, properties.deviceID, properties.driverVersion, VK_API_VERSION_MAJOR(properties.apiVersion), VK_API_VERSION_MINOR(properties.apiVersion), VK_API_VERSION_PATCH(properties.apiVersion), extent.width, extent.height);
}

std::string Renderer::describe_loss()
{
	const std::string fault = engine.describe_device_fault();
	return "Driver: " + (fault.empty() ? "tells nothing\n" : fault) + markers.describe(engine) + workload;
}

vk::Extent2D Renderer::get_resolution()
{
	return engine.get_swapchain().get_extent();
}

bool Renderer::resize()
{
	// a minimized window has no size that a swapchain could have
	const vk::Extent2D window_size = engine.get_window().get_pixel_size();
	if (window_size.width == 0 || window_size.height == 0) return false;
	engine.wait_idle();
	if (!engine.resize(usual_present_settings)) return false;
	ensure_render_finished_semaphores();
	screen_renderer.resize(engine.get_memory_manager(), engine.get_swapchain().get_extent());
	resize_requested = false;
	return true;
}

void Renderer::ensure_render_finished_semaphores()
{
	while (render_finished.size() < engine.get_swapchain().get_image_count()) render_finished.push_back(engine.add_semaphore());
}

std::optional<uint32_t> Renderer::acquire_image(const FrameResources& frame)
{
	try
	{
		const vk::ResultValue<uint32_t> image_idx = engine.acquire_next_image(engine.get(frame.image_available));
		// still usable, and its semaphore will be signaled, so this frame has to be drawn
		if (image_idx.result == vk::Result::eSuboptimalKHR) resize_requested = true;
		else if (image_idx.result != vk::Result::eSuccess) throw std::runtime_error("Failed to acquire a swapchain image: " + vk::to_string(image_idx.result));
		return image_idx.value;
	}
	catch (const vk::OutOfDateKHRError&)
	{
		resize_requested = true;
		return std::nullopt;
	}
}

void Renderer::draw_shadows(vk::CommandBuffer cb)
{
	shadow_map.draw(engine.get_memory_manager(), cb, [&](std::size_t cascade, bool is_still) { model_renderer.draw_shadows(engine, cb, cascade, is_still); }, model_renderer.get_moving_areas());
}

void Renderer::draw_scene(vk::CommandBuffer cb, const View& view)
{
	using Stage = vk::PipelineStageFlagBits2;
	using Access = vk::AccessFlagBits2;
	vkte::MemoryManager& memory_manager = engine.get_memory_manager();
	vkte::Image& image = screen_renderer.get_scene_image(memory_manager);
	vkte::Image& depth_image = screen_renderer.get_depth_image(memory_manager);
	const vk::PipelineStageFlags2 depth_stages = Stage::eEarlyFragmentTests | Stage::eLateFragmentTests;
	const vk::AccessFlags2 depth_access = Access::eDepthStencilAttachmentRead | Access::eDepthStencilAttachmentWrite;
	const auto change_layout = [&](vkte::Image& changed, vk::ImageAspectFlagBits aspect, vk::ImageLayout from, vk::ImageLayout to, vk::PipelineStageFlags2 from_stage, vk::AccessFlags2 from_access, vk::PipelineStageFlags2 to_stage, vk::AccessFlags2 to_access)
	{
		vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{.image = changed.get_image(), .range = {.aspect = aspect}, .old_layout = from, .new_layout = to, .src_stage = from_stage, .src_access = from_access, .dst_stage = to_stage, .dst_access = to_access});
	};
	// the previous frame may still read them
	change_layout(image, vk::ImageAspectFlagBits::eColor, vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal, Stage::eFragmentShader | Stage::eCopy, {}, Stage::eColorAttachmentOutput, Access::eColorAttachmentRead | Access::eColorAttachmentWrite);
	change_layout(depth_image, vk::ImageAspectFlagBits::eDepth, vk::ImageLayout::eUndefined, vk::ImageLayout::eDepthStencilAttachmentOptimal, Stage::eFragmentShader | Stage::eCopy | depth_stages, Access::eDepthStencilAttachmentWrite, depth_stages, depth_access);

	vk::RenderingAttachmentInfo color_attachment;
	color_attachment.imageView = image.get_view();
	color_attachment.imageLayout = vk::ImageLayout::eColorAttachmentOptimal;
	// the sky covers what nothing else does
	color_attachment.loadOp = vk::AttachmentLoadOp::eDontCare;
	color_attachment.storeOp = vk::AttachmentStoreOp::eStore;
	vk::RenderingAttachmentInfo depth_attachment;
	depth_attachment.imageView = depth_image.get_view();
	depth_attachment.imageLayout = vk::ImageLayout::eDepthStencilAttachmentOptimal;
	depth_attachment.loadOp = vk::AttachmentLoadOp::eClear;
	depth_attachment.storeOp = vk::AttachmentStoreOp::eStore;
	depth_attachment.clearValue.depthStencil = vk::ClearDepthStencilValue(1.0f, 0);
	const vk::Extent2D resolution = engine.get_swapchain().get_extent();
	const auto begin = [&](bool has_color)
	{
		vk::RenderingInfo rendering_info;
		rendering_info.renderArea = vk::Rect2D(vk::Offset2D(0, 0), resolution);
		rendering_info.layerCount = 1;
		if (has_color) rendering_info.setColorAttachments(color_attachment);
		rendering_info.pDepthAttachment = &depth_attachment;
		cb.beginRendering(rendering_info);
		// flipped, so that the second clip space coordinate points up
		cb.setViewportWithCount(vk::Viewport(0.0f, float(resolution.height), float(resolution.width), -float(resolution.height), 0.0f, 1.0f));
		cb.setScissorWithCount(vk::Rect2D(vk::Offset2D(0, 0), resolution));
	};
	measure(cb, Part::Depth, true);
	begin(false);
	model_renderer.draw_depth(engine, cb);
	cb.endRendering();
	measure(cb, Part::Depth, false);

	const vkte::BufferHandle scene = model_renderer.get_scene(engine);
	measure(cb, Part::Occlusion, true);
	change_layout(depth_image, vk::ImageAspectFlagBits::eDepth, vk::ImageLayout::eDepthStencilAttachmentOptimal, vk::ImageLayout::eShaderReadOnlyOptimal, depth_stages, Access::eDepthStencilAttachmentWrite, Stage::eFragmentShader, Access::eShaderSampledRead);
	screen_renderer.draw_occlusion(engine, memory_manager, cb, view.camera, scene);
	change_layout(depth_image, vk::ImageAspectFlagBits::eDepth, vk::ImageLayout::eShaderReadOnlyOptimal, vk::ImageLayout::eDepthStencilAttachmentOptimal, Stage::eFragmentShader, {}, depth_stages, depth_access);
	measure(cb, Part::Occlusion, false);

	measure(cb, Part::Solid, true);
	depth_attachment.loadOp = vk::AttachmentLoadOp::eLoad;
	begin(true);
	model_renderer.draw_solid(engine, cb);
	screen_renderer.draw_sky(engine, cb, view.camera, scene);
	color_attachment.loadOp = vk::AttachmentLoadOp::eLoad;
	measure(cb, Part::Solid, false);
	measure(cb, Part::Transparent, true);
	if (model_renderer.has_water())
	{
		cb.endRendering();
		screen_renderer.copy_scene(memory_manager, cb);
		begin(true);
		model_renderer.draw_water(engine, cb);
	}
	model_renderer.draw_transparent(engine, cb);
	particle_renderer.draw(engine, cb, scene);
	cb.endRendering();
	measure(cb, Part::Transparent, false);
	change_layout(image, vk::ImageAspectFlagBits::eColor, vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::eShaderReadOnlyOptimal, Stage::eColorAttachmentOutput, Access::eColorAttachmentWrite, Stage::eFragmentShader, Access::eShaderSampledRead);
}

void Renderer::measure(vk::CommandBuffer cb, Part part, bool begins)
{
	if (begins) markers.mark(engine, cb, std::size_t(part));
	if (!timer) return;
	const uint32_t index = uint32_t(engine.get_current_frame() * part_count + std::size_t(part));
	if (begins) engine.get(*timer).start(cb, index, vk::PipelineStageFlagBits2::eAllCommands);
	else engine.get(*timer).stop(cb, index, vk::PipelineStageFlagBits2::eAllCommands);
}

void Renderer::record(vk::CommandBuffer cb, uint32_t image_idx, const View& view, const std::function<void()>& draw_ui, bool show_debug_window, const std::optional<vkte::ResourceHandle>& screenshot_buffer, const std::optional<vkte::ResourceHandle>& picture_buffer)
{
	const vkte::Swapchain& swapchain = engine.get_swapchain();
	const vk::Image color_image = swapchain.get_image(image_idx);
	// not possible between the parts, which may be in the middle of drawing
	for (std::size_t i = 0; i < part_count && timer; i++) engine.get(*timer).reset(cb, uint32_t(engine.get_current_frame() * part_count + i));
	measure(cb, Part::Shadows, true);
	draw_shadows(cb);
	measure(cb, Part::Shadows, false);
	draw_scene(cb, view);
	measure(cb, Part::Window, true);

	vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{
		.image = color_image,
		.old_layout = vk::ImageLayout::eUndefined,
		.new_layout = vk::ImageLayout::eColorAttachmentOptimal,
		.src_stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
		.dst_stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
		.dst_access = vk::AccessFlagBits2::eColorAttachmentWrite
	});

	vk::RenderingAttachmentInfo color_attachment;
	color_attachment.imageView = swapchain.get_view(image_idx);
	color_attachment.imageLayout = vk::ImageLayout::eColorAttachmentOptimal;
	// the picture covers all of it
	color_attachment.loadOp = vk::AttachmentLoadOp::eDontCare;
	color_attachment.storeOp = vk::AttachmentStoreOp::eStore;
	vk::RenderingAttachmentInfo depth_attachment;
	depth_attachment.imageView = swapchain.get_depth_view();
	depth_attachment.imageLayout = vk::ImageLayout::eDepthStencilAttachmentOptimal;
	depth_attachment.loadOp = vk::AttachmentLoadOp::eClear;
	depth_attachment.storeOp = vk::AttachmentStoreOp::eDontCare;
	depth_attachment.clearValue.depthStencil = vk::ClearDepthStencilValue(1.0f, 0);

	vk::RenderingInfo rendering_info;
	rendering_info.renderArea = vk::Rect2D(vk::Offset2D(0, 0), swapchain.get_extent());
	rendering_info.layerCount = 1;
	rendering_info.setColorAttachments(color_attachment);
	rendering_info.pDepthAttachment = &depth_attachment;
	rendering_info.pStencilAttachment = vkte::has_stencil(swapchain.get_depth_format()) ? &depth_attachment : nullptr;
	cb.beginRendering(rendering_info);
	const vk::Extent2D resolution = swapchain.get_extent();
	cb.setViewportWithCount(vk::Viewport(0.0f, 0.0f, float(resolution.width), float(resolution.height), 0.0f, 1.0f));
	cb.setScissorWithCount(vk::Rect2D(vk::Offset2D(0, 0), resolution));
	screen_renderer.draw_picture(engine, cb, view.environment.exposure, view.tint);
	if (picture_buffer)
	{
		cb.endRendering();
		copy_image(cb, color_image, *picture_buffer, false);
		color_attachment.loadOp = vk::AttachmentLoadOp::eLoad;
		cb.beginRendering(rendering_info);
	}
	// ImGui skips windows that are fully transparent, along with their input
	ImGui::GetStyle().Alpha = show_debug_window ? 1.0f : 0.0f;
	engine.get_ui().new_frame("Debug");
	ImGui::GetStyle().Alpha = 1.0f;
	draw_ui();
	engine.get_ui().end_frame(cb);
	cb.endRendering();
	measure(cb, Part::Window, false);

	if (screenshot_buffer) return copy_image(cb, color_image, *screenshot_buffer, true);
	vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{
		.image = color_image,
		.old_layout = vk::ImageLayout::eColorAttachmentOptimal,
		.new_layout = vk::ImageLayout::ePresentSrcKHR,
		.src_stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
		.src_access = vk::AccessFlagBits2::eColorAttachmentWrite
	});
}

void Renderer::copy_image(vk::CommandBuffer cb, vk::Image image, vkte::ResourceHandle buffer, bool is_shown_next)
{
	vkte::perform_image_layout_transition(cb, vkte::ImageTransitionDescription{
		.image = image,
		.old_layout = vk::ImageLayout::eColorAttachmentOptimal,
		.new_layout = vk::ImageLayout::eTransferSrcOptimal,
		.src_stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
		.src_access = vk::AccessFlagBits2::eColorAttachmentWrite,
		.dst_stage = vk::PipelineStageFlagBits2::eCopy,
		.dst_access = vk::AccessFlagBits2::eTransferRead
	});
	const vk::BufferImageCopy region(0, 0, 0, vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, 1), vk::Offset3D(), vk::Extent3D(engine.get_swapchain().get_extent(), 1));
	cb.copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, engine.get_storage().get_buffer(buffer).get(), region);
	const vk::MemoryBarrier2 host_barrier(vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite, vk::PipelineStageFlagBits2::eHost, vk::AccessFlagBits2::eHostRead);
	cb.pipelineBarrier2(vk::DependencyInfo({}, host_barrier, {}, {}));
	vkte::ImageTransitionDescription afterwards{
		.image = image,
		.old_layout = vk::ImageLayout::eTransferSrcOptimal,
		.new_layout = vk::ImageLayout::ePresentSrcKHR,
		.src_stage = vk::PipelineStageFlagBits2::eCopy,
		.src_access = vk::AccessFlagBits2::eNone
	};
	if (!is_shown_next)
	{
		afterwards.new_layout = vk::ImageLayout::eColorAttachmentOptimal;
		afterwards.dst_stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
		afterwards.dst_access = vk::AccessFlagBits2::eColorAttachmentRead | vk::AccessFlagBits2::eColorAttachmentWrite;
	}
	vkte::perform_image_layout_transition(cb, afterwards);
}

void Renderer::present(uint32_t image_idx)
{
	const vk::Semaphore wait_semaphore = engine.get(render_finished[image_idx]);
	const vk::PresentInfoKHR present_info(wait_semaphore, engine.get_swapchain().get(), image_idx);
	try
	{
		if (engine.present(present_info) == vk::Result::eSuboptimalKHR) resize_requested = true;
	}
	catch (const vk::OutOfDateKHRError&)
	{
		resize_requested = true;
	}
}

vkte::ResourceHandle Renderer::create_screenshot_buffer()
{
	const vk::Extent2D extent = engine.get_swapchain().get_extent();
	vkte::Buffer::Settings settings;
	settings.byte_size = std::size_t(extent.width) * extent.height * 4;
	settings.usage_flags = vk::BufferUsageFlagBits::eTransferDst;
	settings.location = vkte::MemoryLocation::HostCached;
	settings.queues = QueueFamilyFlags::Graphics;
	return engine.get_storage().add_buffer("screenshot", settings);
}

Renderer::Picture Renderer::read_picture(vkte::ResourceHandle buffer)
{
	const vk::Format format = engine.get_swapchain().get_color_format();
	const bool is_bgra = format == vk::Format::eB8G8R8A8Unorm || format == vk::Format::eB8G8R8A8Srgb;
	const bool is_rgba = format == vk::Format::eR8G8B8A8Unorm || format == vk::Format::eR8G8B8A8Srgb;
	if (!is_bgra && !is_rgba) throw std::runtime_error("Screenshots don't support the swapchain format " + vk::to_string(format));

	const vk::Extent2D extent = engine.get_swapchain().get_extent();
	std::vector<uint8_t> pixels(std::size_t(extent.width) * extent.height * 4);
	engine.get_storage().get_buffer(buffer).obtain_data_bytes(pixels.data(), pixels.size());
	Picture picture{.width = extent.width, .height = extent.height, .pixels = {}};
	picture.pixels.reserve(pixels.size() / 4 * 3);
	for (std::size_t i = 0; i < pixels.size(); i += 4)
	{
		picture.pixels.push_back(pixels[i + (is_bgra ? 2 : 0)]);
		picture.pixels.push_back(pixels[i + 1]);
		picture.pixels.push_back(pixels[i + (is_bgra ? 0 : 2)]);
	}
	return picture;
}

void Renderer::write_screenshot(vkte::ResourceHandle buffer, const std::filesystem::path& path)
{
	const Picture picture = read_picture(buffer);
	std::ofstream file(path, std::ios::binary);
	file << "P6\n" << picture.width << ' ' << picture.height << "\n255\n";
	file.write(reinterpret_cast<const char*>(picture.pixels.data()), std::streamsize(picture.pixels.size()));
	if (!file) throw std::runtime_error("Failed to write the screenshot to " + path.string());
	VKTE_INFO("Wrote a screenshot to {}", path.string());
}
} // namespace render
