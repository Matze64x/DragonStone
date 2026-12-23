#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include "app/console.hpp"
#include "app/input_script.hpp"
#include "app/installation.hpp"
#include "app/game_view.hpp"
#include "app/level_scene.hpp"
#include "app/level_viewer.hpp"
#include "app/model_viewer.hpp"
#include "app/options.hpp"
#include "app/product.hpp"
#include "app/viewer.hpp"
#include "formats/game_files.hpp"
#include "render/renderer.hpp"
#include "vkte_window/event_handler.hpp"

namespace
{
std::filesystem::path get_user_directory(const app::Options& options)
{
	if (options.user_directory) return *options.user_directory;
	char* const path = SDL_GetPrefPath(nullptr, app::product_id);
	const std::filesystem::path directory = path ? path : ".";
	SDL_free(path);
	return directory;
}

std::filesystem::path get_log_path(const app::Options& options)
{
	return (get_user_directory(options) / "log.txt").make_preferred();
}

void start_log(const app::Options& options)
{
	try
	{
		spdlog::default_logger()->sinks().push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(get_log_path(options).string(), true));
	}
	catch (const spdlog::spdlog_ex& e)
	{
		spdlog::warn("There is no log file: {}", e.what());
	}
	spdlog::flush_on(spdlog::level::info);
	spdlog::info("{} {}", app::product_name, app::product_version);
}

std::filesystem::path get_game_directory(const app::Options& options)
{
	if (options.game_directory)
	{
		const std::expected<std::filesystem::path, std::string> game = app::find_game_in(*options.game_directory);
		if (!game) throw std::runtime_error(*options.game_directory + ": " + game.error());
		return *game;
	}
	const std::vector<std::filesystem::path> installations = app::find_installations();
	if (installations.empty()) throw std::runtime_error("Divinity II: Developer's Cut was not found. Tell where it is installed with --game <directory>.");
	return installations[0];
}

std::unique_ptr<render::Renderer> make_renderer(const app::Options& options)
{
	render::RendererSettings settings;
	settings.window_title = app::product_name;
	settings.gpu_name = options.gpu_name;
	settings.validation = options.validation;
	if (options.window_size)
	{
		settings.window_width = (*options.window_size)[0];
		settings.window_height = (*options.window_size)[1];
	}
	try
	{
		return std::make_unique<render::Renderer>(settings);
	}
	catch (const std::exception& e)
	{
		spdlog::error("{}", e.what());
		throw std::runtime_error("The graphics can't be started. This needs a graphics card with a driver for Vulkan 1.4; a newer driver often helps.\n\nDetails are in " + get_log_path(options).string());
	}
}

// The window with what happens in every frame.
class Shell
{
public:
	Shell(const app::Options& options, render::Renderer& renderer, app::Viewer& viewer) : options(options), renderer(renderer), viewer(viewer), gpu_name(renderer.get_gpu_name())
	{
		if (options.input_path) input_script.emplace(*options.input_path);
	}

	// one frame; returns false if the program should end
	bool show()
	{
		event_handler.begin_frame();
		if (input_script) input_script->play(drawn_frames, [&](const std::string& path) { renderer.request_screenshot(path); });
		SDL_Event event;
		while (SDL_PollEvent(&event))
		{
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return false;
			if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event.type == SDL_EVENT_WINDOW_RESTORED) renderer.request_resize();
			if (event.type == SDL_EVENT_WINDOW_MINIMIZED) is_minimized = true;
			if (event.type == SDL_EVENT_WINDOW_RESTORED || event.type == SDL_EVENT_WINDOW_MAXIMIZED) is_minimized = false;
			event_handler.dispatch_event(event);
		}
		if (event_handler.was_key_pressed(vkte::Key::F1)) show_debug_ui = !show_debug_ui;
		const std::chrono::steady_clock::time_point time = std::chrono::steady_clock::now();
		viewer.update(event_handler, std::chrono::duration<float>(time - last_time).count());
		last_time = time;
		const float milliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - time).count();
		update_milliseconds += (milliseconds - update_milliseconds) * 0.05f;
		renderer.set_mouse_captured(viewer.captures_mouse());

		if (options.screenshot_path && drawn_frames + 1 == *options.frame_limit) renderer.request_screenshot(*options.screenshot_path);
		// a minimized window has no size to draw into
		if (!is_minimized && renderer.draw_frame(viewer.get_view(renderer.get_resolution()), [&] { draw_debug_ui(); }, show_debug_ui)) drawn_frames++;
		// nothing paces the loop while nothing is drawn
		else std::this_thread::sleep_for(std::chrono::milliseconds(10));
		return !options.frame_limit || drawn_frames < *options.frame_limit;
	}

private:
	const app::Options& options;
	render::Renderer& renderer;
	app::Viewer& viewer;
	std::string gpu_name;
	// needs the renderer's UI, which gets the events first
	vkte::EventHandler event_handler;
	std::optional<app::InputScript> input_script;
	bool show_debug_ui = true;
	bool is_minimized = false;
	uint32_t drawn_frames = 0;
	// on average
	float update_milliseconds = 0.0f;
	std::chrono::steady_clock::time_point last_time = std::chrono::steady_clock::now();

	void draw_debug_ui()
	{
		const vk::Extent2D resolution = renderer.get_resolution();
		ImGui::SetWindowSize(ImVec2(0.0f, 0.0f)); // fits the contents
		ImGui::Text("%s", gpu_name.c_str());
		ImGui::Text("%u x %u, %.1f fps, %.2f ms for the game", resolution.width, resolution.height, double(ImGui::GetIO().Framerate), double(update_milliseconds));
		viewer.draw_debug_ui();
		ImGui::Text("F1 hides this window");
		viewer.draw_overlay();
	}
};

void run(const app::Options& options)
{
	start_log(options);
	if (options.input_path) app::InputScript::prepare();
	const std::filesystem::path game_directory = get_game_directory(options);
	spdlog::info("The game is in {}", game_directory.string());
	const formats::GameFiles files(formats::find_archives(game_directory));
	const std::unique_ptr<render::Renderer> renderer = make_renderer(options);
	std::optional<app::LevelScene> scene;
	std::unique_ptr<app::Viewer> viewer;
	const std::string flown_level_name = options.level_name.empty() ? "BrokenValley_2/Main" : options.level_name;
	if (options.model_name.empty()) scene.emplace(files, *renderer);
	if (!options.model_name.empty()) viewer = std::make_unique<app::ModelViewer>(files, *renderer, options.model_name, options.animation_name, options.animation_time);
	else if (options.flies) viewer = std::make_unique<app::LevelViewer>(files, *scene, *renderer, app::LevelViewer::Start{.level_name = flown_level_name, .position = options.position, .direction = options.direction, .lighting_name = options.lighting_name});
	else viewer = std::make_unique<app::GameView>(files, *scene, *renderer, app::GameView::Start{.level_name = options.level_name, .position = options.position, .direction = options.direction, .lighting_name = options.lighting_name});
	Shell shell(options, *renderer, *viewer);
	while (shell.show()) {}
}
} // namespace

int main(int argc, char** argv)
{
	app::attach_console();
	const std::expected<app::Options, std::string> options = app::parse_options(std::span<const char* const>(argv, std::size_t(argc)).subspan(argc > 0 ? 1 : 0));
	if (!options)
	{
		std::fprintf(stderr, "%s\n%s", options.error().c_str(), app::usage);
		return EXIT_FAILURE;
	}
	if (options->show_help)
	{
		std::fputs(app::usage, stdout);
		return EXIT_SUCCESS;
	}
	try
	{
		run(*options);
	}
	catch (const std::exception& e)
	{
		std::fprintf(stderr, "%s\n", e.what());
		if (!options->is_automated()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, app::product_name, e.what(), nullptr);
		return EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}
