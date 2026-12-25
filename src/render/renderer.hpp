#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "model/model.hpp"
#include "render/frame_markers.hpp"
#include "render/model_renderer.hpp"
#include "render/particle_renderer.hpp"
#include "render/screen_renderer.hpp"
#include "render/shadow_map.hpp"
#include "render/uploads.hpp"
#include "render/view.hpp"
#include "vkte/engine.hpp"

struct ImFont;

namespace render
{
struct RendererSettings
{
	std::string window_title;
	uint32_t window_width = 1600;
	uint32_t window_height = 900;
	// part of the name of the GPU to use; empty chooses one automatically
	std::string gpu_name;
	bool validation = false;
	// where the compiled shaders are; empty for those of the build
	std::string shader_directory;
};

// Owns the window and draws the frames into it.
class Renderer
{
public:
	explicit Renderer(const RendererSettings& settings);
	~Renderer();
	Renderer(const Renderer&) = delete;
	Renderer& operator=(const Renderer&) = delete;

	// Draws and presents one frame; draw_ui adds to the debug window, which may be hidden, and can open other ones. Returns false if
	// there was nothing to draw into, such as while the window is minimized or its size changes.
	bool draw_frame(const View& view, const std::function<void()>& draw_ui, bool show_debug_window);
	// returns what ModelInstance::model refers to
	uint32_t add_model(const model::Model& model);
	// the same for several of them, which is a lot faster than one after the other
	std::vector<uint32_t> add_models(std::span<const model::Model* const> models);
	// for ParticleBatch::texture; cleared with the models
	uint32_t add_particle_texture(const model::Texture& texture) { return particle_renderer.add_texture(engine, uploads, texture); }
	void clear_models()
	{
		// it is all destroyed now
		uploads.clear();
		shadow_map.reset();
		model_renderer.clear_models(engine.get_memory_manager());
		particle_renderer.clear_textures(engine.get_memory_manager());
	}
	// The picture of the sky, a panorama of what is above the horizon. The models' textures and this one are cleared together.
	void set_sky(const std::optional<model::Texture>& texture) { model_renderer.set_sky(engine, uploads, texture); }
	// For ImGui, which calls it an ImTextureID. It stays until the end. Not to be called while a frame is drawn.
	uint64_t add_picture(const model::Texture& texture);
	// It isn't drawn anymore. Waits until the last frames are done, so it is only for many at once.
	void remove_pictures(std::span<const uint64_t> ids);
	// The same for a picture that changes all the time, with four bytes per pixel. There is only one of these.
	uint64_t show_moving_picture(uint32_t width, uint32_t height, std::span<const std::byte> pixels);
	// For the interface, from a TrueType file. Only before the first frame; the first one is the usual one.
	ImFont* add_font(std::vector<std::byte> file, float size);
	std::size_t get_draw_count() const { return model_renderer.get_draw_count(); }
	// the next frame first adapts to the window's new size
	void request_resize() { resize_requested = true; }
	// writes the next drawn frame as a binary PPM image
	void request_screenshot(const std::filesystem::path& path) { screenshot_path = path; }
	// of three bytes for red, green and blue, from the upper left corner
	struct Picture
	{
		uint32_t width = 0;
		uint32_t height = 0;
		std::vector<uint8_t> pixels;
	};
	// The function gets the next drawn frame, without the interface, made smaller until it isn't wider than that.
	void request_picture(uint32_t max_width, std::function<void(Picture)> function) { picture_request = PictureRequest{.max_width = max_width, .function = std::move(function)}; }
	// hides the mouse pointer and keeps it from leaving the window
	void set_mouse_captured(bool is_captured);
	std::string get_gpu_name() const;
	// name, driver and size of the picture, for a report
	std::string describe_graphics();
	// What is known about why the GPU doesn't work anymore, for a report. That is after a vk::DeviceLostError, which any function here may throw; then the renderer can only be destroyed.
	std::string describe_loss();
	vk::Extent2D get_resolution();

private:
	struct FrameResources
	{
		vkte::SemaphoreHandle image_available;
		vkte::CommandBufferHandle command_buffer;
	};

	// before the engine, which they have to outlive
	ModelRenderer model_renderer;
	ParticleRenderer particle_renderer;
	ScreenRenderer screen_renderer;
	ShadowMap shadow_map;
	FrameMarkers markers;
	vkte::Engine engine;
	std::array<FrameResources, vkte::frames_in_flight> frames;
	// per swapchain image, since presenting uses them until the image is acquired again
	std::vector<vkte::SemaphoreHandle> render_finished;
	// by what ImGui knows them as
	std::unordered_map<uint64_t, vkte::ImageHandle> pictures;
	struct MovingPicture
	{
		vkte::ImageHandle image;
		uint64_t id = 0;
		uint32_t width = 0;
		uint32_t height = 0;
	};
	std::optional<MovingPicture> moving_picture;
	// ImGui reads them until the end
	std::vector<std::vector<std::byte>> font_files;
	// for profiling: when the parts of a frame begin and end on the GPU; only there if somebody has asked for it
	std::optional<vkte::DeviceTimerHandle> timer;
	bool resize_requested = false;
	// how much the latest frame had to draw
	std::string workload;
	// of models and their textures; the next frame waits for them
	Uploads uploads;
	std::optional<std::filesystem::path> screenshot_path;
	struct PictureRequest
	{
		uint32_t max_width = 0;
		std::function<void(Picture)> function;
	};
	std::optional<PictureRequest> picture_request;

	bool resize();
	void ensure_render_finished_semaphores();
	std::optional<uint32_t> acquire_image(const FrameResources& frame);
	void draw_shadows(vk::CommandBuffer cb);
	void draw_scene(vk::CommandBuffer cb, const View& view);
	// what is measured on the GPU, with the numbers of FrameMarkers
	enum class Part : uint8_t
	{
		Shadows,
		Depth,
		Occlusion,
		Solid,
		Transparent,
		Window
	};
	static constexpr std::size_t part_count = 6;
	void measure(vk::CommandBuffer cb, Part part, bool begins);
	void record(vk::CommandBuffer cb, uint32_t image_idx, const View& view, const std::function<void()>& draw_ui, bool show_debug_window, const std::optional<vkte::ResourceHandle>& screenshot_buffer, const std::optional<vkte::ResourceHandle>& picture_buffer);
	// from the image that is drawn into, which is left for being drawn into again or for being shown
	void copy_image(vk::CommandBuffer cb, vk::Image image, vkte::ResourceHandle buffer, bool is_shown_next);
	void present(uint32_t image_idx);
	vkte::ResourceHandle create_screenshot_buffer();
	Picture read_picture(vkte::ResourceHandle buffer);
	void write_screenshot(vkte::ResourceHandle buffer, const std::filesystem::path& path);
};
} // namespace render
