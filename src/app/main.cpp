#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include "app/console.hpp"
#include "app/crash_report.hpp"
#include "app/input_script.hpp"
#include "app/installation.hpp"
#include "app/game_ui.hpp"
#include "app/game_view.hpp"
#include "app/join_view.hpp"
#include "app/key_bindings.hpp"
#include "app/level_scene.hpp"
#include "app/level_viewer.hpp"
#include "app/main_menu.hpp"
#include "app/menu_screen.hpp"
#include "app/model_viewer.hpp"
#include "app/options.hpp"
#include "app/product.hpp"
#include "app/settings.hpp"
#include "app/sound_player.hpp"
#include "app/updates.hpp"
#include "app/viewer.hpp"
#include "parallel/for_each.hpp"
#include "profile/profile.hpp"
#include "formats/game_files.hpp"
#include "render/renderer.hpp"
#include "update/system.hpp"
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

std::filesystem::path get_crash_directory(const app::Options& options)
{
	return (get_user_directory(options) / "crashes").make_preferred();
}

// Those of the last times are kept, as the player may start the program again before looking for what went wrong.
void keep_old_logs(const std::filesystem::path& path)
{
	constexpr int kept_count = 3;
	const auto get_old_path = [&](int age) { return path.parent_path() / std::format("log-{}.txt", age); };
	std::error_code error;
	for (int age = kept_count; age > 1; age--) std::filesystem::rename(get_old_path(age - 1), get_old_path(age), error);
	std::filesystem::rename(path, get_old_path(1), error);
}

void start_log(const app::Options& options)
{
	// a check doesn't touch what is there about the player's games
	if (options.is_automated() && !options.user_directory) return;
	try
	{
		keep_old_logs(get_log_path(options));
		spdlog::default_logger()->sinks().push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(get_log_path(options).string(), true));
	}
	catch (const spdlog::spdlog_ex& e)
	{
		spdlog::warn("There is no log file: {}", e.what());
	}
	spdlog::flush_on(spdlog::level::info);
	spdlog::info("{} {}", app::product_name, app::product_version);
	app::start_crash_reports(get_crash_directory(options), get_log_path(options));
}

std::filesystem::path get_settings_path(const app::Options& options)
{
	return get_user_directory(options) / "settings.txt";
}

void save_settings(const app::Settings& settings, const app::Options& options)
{
	try
	{
		app::save_settings(settings, get_settings_path(options));
	}
	catch (const std::exception& e)
	{
		// they are asked for again next time
		spdlog::warn("{}", e.what());
	}
}

std::filesystem::path get_save_directory(const app::Options& options)
{
	return get_user_directory(options) / "saves";
}

// lets the user choose one; none if that was canceled
std::optional<std::filesystem::path> ask_for_directory()
{
	struct Answer
	{
		std::atomic<bool> is_there = false;
		std::optional<std::filesystem::path> path;
	};
	Answer answer;
	// it may come from another thread
	const SDL_DialogFileCallback take = [](void* user_data, const char* const* paths, int)
	{
		Answer& result = *static_cast<Answer*>(user_data);
		if (!paths) spdlog::error("The folder can't be chosen: {}", SDL_GetError());
		else if (paths[0]) result.path = std::filesystem::path(reinterpret_cast<const char8_t*>(paths[0]));
		result.is_there = true;
	};
	SDL_ShowOpenFolderDialog(take, &answer, nullptr, nullptr, false);
	while (!answer.is_there)
	{
		SDL_PumpEvents();
		SDL_Delay(20);
	}
	return answer.path;
}

// Asks where the game is until it is found, and remembers it. None if the user doesn't want to.
std::optional<std::filesystem::path> ask_for_game(const app::Options& options, std::string problem)
{
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) throw std::runtime_error("Divinity II: Developer's Cut was not found, and nobody can be asked for it.");
	std::optional<std::filesystem::path> found;
	while (!found)
	{
		const std::string text = (problem.empty() ? "" : problem + "\n\n") + app::product_name + " needs an installed copy of Divinity II: Developer's Cut, and didn't find it. Please choose its folder, the one that contains \"bin\" and \"Data\".";
		constexpr std::array<SDL_MessageBoxButtonData, 2> buttons{{{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"}, {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose folder..."}}};
		const SDL_MessageBoxData box{.flags = SDL_MESSAGEBOX_INFORMATION, .window = nullptr, .title = app::product_name, .message = text.c_str(), .numbuttons = int(buttons.size()), .buttons = buttons.data(), .colorScheme = nullptr};
		int button = 0;
		if (!SDL_ShowMessageBox(&box, &button) || button != 1) break;
		const std::optional<std::filesystem::path> chosen = ask_for_directory();
		if (!chosen) continue;
		const std::expected<std::filesystem::path, std::string> game = app::find_game_in(*chosen);
		if (game) found = *game;
		else problem = game.error();
	}
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	if (!found) return std::nullopt;
	app::Settings settings = app::load_settings(get_settings_path(options));
	settings.game_directory = found;
	save_settings(settings, options);
	return found;
}

// none if the user was asked and doesn't want to tell
std::optional<std::filesystem::path> get_game_directory(const app::Options& options)
{
	if (options.game_directory)
	{
		const std::expected<std::filesystem::path, std::string> game = app::find_game_in(*options.game_directory);
		if (!game) throw std::runtime_error(*options.game_directory + ": " + game.error());
		return *game;
	}
	std::string problem;
	if (const std::optional<std::filesystem::path> directory = app::load_settings(get_settings_path(options)).game_directory)
	{
		const std::expected<std::filesystem::path, std::string> game = app::find_game_in(*directory);
		if (game) return *game;
		problem = directory->string() + ": " + game.error();
	}
	const std::vector<std::filesystem::path> installations = app::find_installations();
	if (!installations.empty()) return installations[0];
	if (options.is_automated()) throw std::runtime_error("Divinity II: Developer's Cut was not found. Tell where it is installed with --game <directory>.");
	return ask_for_game(options, std::move(problem));
}

std::unique_ptr<render::Renderer> make_renderer(const app::Options& options)
{
	render::RendererSettings settings;
	settings.window_title = app::product_name;
	settings.gpu_name = options.gpu_name;
	settings.validation = options.validation;
	// an installed program has them next to it
	const char* const program_directory = SDL_GetBasePath();
	const std::filesystem::path shader_directory = std::filesystem::path(program_directory ? program_directory : "") / "shaders";
	if (std::filesystem::exists(shader_directory)) settings.shader_directory = shader_directory.generic_string();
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
	Shell(const app::Options& options, render::Renderer& renderer, const app::GameUi& ui, app::KeyBindings& keys) : options(options), renderer(renderer), ui(ui), keys(keys), gpu_name(renderer.get_gpu_name())
	{
		if (options.input_path) input_script.emplace(*options.input_path);
	}

	// one frame; returns false if the program should end
	bool show(app::Viewer& viewer)
	{
		event_handler.begin_frame();
		keys.begin_frame();
		if (input_script) input_script->play(drawn_frames, [&](const std::string& path) { renderer.request_screenshot(path); });
		SDL_Event event;
		while (SDL_PollEvent(&event))
		{
			if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return false;
			if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event.type == SDL_EVENT_WINDOW_RESTORED) renderer.request_resize();
			if (event.type == SDL_EVENT_WINDOW_MINIMIZED) is_minimized = true;
			if (event.type == SDL_EVENT_WINDOW_RESTORED || event.type == SDL_EVENT_WINDOW_MAXIMIZED) is_minimized = false;
			event_handler.dispatch_event(event);
			keys.dispatch_event(event);
		}
		if (keys.was_pressed(app::KeyAction::DebugWindow)) show_debug_ui = !show_debug_ui;
		const std::chrono::steady_clock::time_point time = std::chrono::steady_clock::now();
		viewer.update(event_handler, std::chrono::duration<float>(time - last_time).count());
		last_time = time;
		if (options.crash_kind && drawn_frames == crash_frame) crash(*options.crash_kind);
		if (profile::is_enabled()) profile::add("frame: 1 update", std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - time).count());
		const float milliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - time).count();
		update_milliseconds += (milliseconds - update_milliseconds) * 0.05f;
		renderer.set_mouse_captured(viewer.captures_mouse());

		if (options.screenshot_path && drawn_frames + 1 == *options.frame_limit) renderer.request_screenshot(*options.screenshot_path);
		// a minimized window has no size to draw into
		if (!is_minimized && renderer.draw_frame(viewer.get_view(renderer.get_resolution()), [&] { draw_debug_ui(viewer); }, show_debug_ui)) drawn_frames++;
		// nothing paces the loop while nothing is drawn
		else std::this_thread::sleep_for(std::chrono::milliseconds(10));
		return !options.frame_limit || drawn_frames < *options.frame_limit;
	}

private:
	// to try out what the program does then
	static constexpr uint32_t crash_frame = 60;
	static void crash(app::Options::CrashKind kind)
	{
		using Kind = app::Options::CrashKind;
		if (kind == Kind::Error) throw std::runtime_error("This error is only a test");
		if (kind == Kind::Thread) parallel::for_each(8, [](std::size_t i) { if (i == 5) throw std::runtime_error("This error of a thread is only a test"); });
		if (kind == Kind::Graphics) throw vk::DeviceLostError("This is only a test");
		if (kind == Kind::Abort) std::abort();
		int* volatile nothing = nullptr;
		*nothing = 1;
	}

	const app::Options& options;
	render::Renderer& renderer;
	const app::GameUi& ui;
	app::KeyBindings& keys;
	std::string gpu_name;
	// needs the renderer's UI, which gets the events first
	vkte::EventHandler event_handler;
	std::optional<app::InputScript> input_script;
	bool show_debug_ui = false;
	bool is_minimized = false;
	uint32_t drawn_frames = 0;
	// on average
	float update_milliseconds = 0.0f;
	std::chrono::steady_clock::time_point last_time = std::chrono::steady_clock::now();

	void draw_debug_ui(app::Viewer& viewer)
	{
		// it only has to be readable
		constexpr float font_size = 18.0f;
		ImGui::SetWindowFontScale(font_size / ui.text->FontSize);
		const vk::Extent2D resolution = renderer.get_resolution();
		ImGui::SetWindowSize(ImVec2(0.0f, 0.0f)); // fits the contents
		ImGui::Text("%s", gpu_name.c_str());
		ImGui::Text("%u x %u, %.1f fps, %.2f ms for the game", resolution.width, resolution.height, double(ImGui::GetIO().Framerate), double(update_milliseconds));
		viewer.draw_debug_ui();
		ImGui::Text("%s %s, %s hides this window", app::product_name, app::product_version, keys.get_name(app::KeyAction::DebugWindow).c_str());
		viewer.draw_overlay();
	}
};

// ends the program, after a report was written
class Crash : public std::runtime_error
{
public:
	Crash(const std::string& message, std::optional<std::filesystem::path> new_report) : std::runtime_error(message), report(std::move(new_report)) {}
	const std::optional<std::filesystem::path>& get_report() const { return report; }

private:
	std::optional<std::filesystem::path> report;
};

// Does something, and leaves a report if that fails, with the game that is played, if any.
template<class Function>
auto guard(render::Renderer& renderer, app::GameView* game, const Function& function)
{
	try
	{
		return function();
	}
	catch (const std::exception& e)
	{
		// the report needs what is on the stack now, so nothing else comes first
		const bool is_loss = dynamic_cast<const vk::DeviceLostError*>(&e) != nullptr;
		if (game) app::set_crash_context("Game", game->describe());
		const std::string details = is_loss ? renderer.describe_loss() : std::string();
		const std::optional<std::filesystem::path> report = app::write_crash_report(e, details, game ? game->write_for_report() : std::vector<std::byte>());
		spdlog::error("{}\n{}", e.what(), details);
		std::string message = is_loss ? "The graphics driver has stopped working, so the program can't go on. A newer driver of the graphics card may help." : std::string(e.what()) + "\n\nThe program can't go on.";
		// after any other error, something may be wrong with the game itself
		if (is_loss && game && game->save_before_end()) message += "\n\nThe game was saved automatically.";
		if (report) message += "\n\nA report that helps to find the cause is in " + report->string();
		throw Crash(message, report);
	}
}

void run(const app::Options& options, app::Updates* updates)
{
	if (options.input_path) app::InputScript::prepare();
	const std::optional<std::filesystem::path> game_directory = get_game_directory(options);
	if (!game_directory) return;
	spdlog::info("The game is in {}", game_directory->string());
	const std::chrono::steady_clock::time_point start_time = std::chrono::steady_clock::now();
	const formats::GameFiles files(formats::find_archives(*game_directory));
	if (profile::is_enabled()) profile::add("start: archives", std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start_time).count());
	const std::unique_ptr<render::Renderer> renderer = [&]
	{
		const profile::Scope scope("start: renderer");
		return make_renderer(options);
	}();
	app::set_crash_context("Graphics", "\n" + renderer->describe_graphics());
	const app::GameUi ui = [&]
	{
		const profile::Scope scope("start: interface");
		return app::GameUi::load(files, *renderer);
	}();
	app::KeyBindings keys(app::load_settings(get_settings_path(options)).keys);
	Shell shell(options, *renderer, ui, keys);
	const auto show_frame = [&](app::Viewer& viewer) { return guard(*renderer, nullptr, [&] { return shell.show(viewer); }); };
	if (!options.model_name.empty())
	{
		app::ModelViewer viewer(files, *renderer, options.model_name, options.animation_name, options.animation_time);
		while (show_frame(viewer)) {}
		return;
	}
	app::LevelScene scene(files, *renderer);
	if (options.flies)
	{
		app::EffectScene effects(files, scene.get_catalog(), scene.get_textures(), *renderer);
		effects.set_original(options.shows_original_effects);
		const std::string level_name = options.level_name.empty() ? "BrokenValley_2/Main" : options.level_name;
		app::LevelViewer viewer(files, scene, *renderer, app::LevelViewer::Start{.level_name = level_name, .position = options.position, .direction = options.direction, .lighting_name = options.lighting_name, .effect_names = options.effect_names, .effects = &effects, .has_fixed_steps = options.is_automated()});
		while (show_frame(viewer)) {}
		return;
	}

	// automated checks are silent, except if they choose the driver for it
	const bool has_sound = !options.is_automated() || SDL_getenv("SDL_AUDIO_DRIVER");
	app::SoundPlayer sounds(files, *game_directory, has_sound);
	// automated checks only write into a directory of their own
	const bool has_user_data = !options.is_automated() || options.user_directory;
	app::CheatWindow cheats(files);
	app::MenuContext context{.ui = ui, .saves = app::SaveStore(has_user_data ? get_save_directory(options) : std::filesystem::path()), .settings = app::load_settings(get_settings_path(options)), .settings_path = get_settings_path(options), .updates = updates, .sounds = sounds, .renderer = *renderer, .keys = keys, .cheats = cheats, .crash_report = has_user_data ? app::take_untold_crash(get_crash_directory(options)) : std::nullopt};
	sounds.set_volumes(context.settings);
	if (context.settings.is_fullscreen && !options.window_size) app::set_fullscreen(true);
	app::GameView::Start start{.level_name = options.level_name, .position = options.position, .direction = options.direction, .lighting_name = options.lighting_name, .save = {}, .video_directory = *game_directory / "Data" / "Video", .has_sound = has_sound};
	start.is_open = options.is_open;
	start.is_only_here = options.is_automated();
	bool shows_menu = options.level_name.empty() && options.join_address.empty();
	std::string join_address = options.join_address;
	std::string notice;
	while (true)
	{
		if (shows_menu)
		{
			app::MainMenu menu(context, std::exchange(notice, {}));
			while (!menu.is_over())
			{
				if (!show_frame(menu)) return;
			}
			using Kind = app::MenuScreen::Action::Kind;
			const app::MenuScreen::Action& action = menu.get_action();
			if (action.kind == Kind::InstallUpdate) updates->install_and_restart();
			if (action.kind != Kind::Begin && action.kind != Kind::Load && action.kind != Kind::Join) return;
			start.episode = action.episode;
			start.save = action.save;
			start.place = action.place;
			join_address = action.kind == Kind::Join ? action.address : std::string();
			// these are only for the first game
			start.level_name.clear();
			start.position.reset();
			start.direction.reset();
			start.is_open = false;
		}
		shows_menu = true;
		start.joined.reset();
		if (!join_address.empty())
		{
			const std::vector<std::filesystem::path> saves = context.saves.find_all();
			app::JoinView view(files, context, join_address, start.save.empty() && !saves.empty() ? saves.front() : start.save);
			while (!view.is_over())
			{
				if (!show_frame(view)) return;
			}
			join_address.clear();
			start.joined = view.get_result();
			notice = view.get_error();
			if (!start.joined) continue;
		}
		const std::unique_ptr<app::GameView> view = guard(*renderer, nullptr, [&] { return std::make_unique<app::GameView>(files, scene, *renderer, context, start); });
		uint64_t frame_count = 0;
		while (!view->is_over())
		{
			// for a crash that comes without an error
			constexpr uint64_t description_interval = 30;
			if (frame_count++ % description_interval == 0) app::set_crash_context("Game", view->describe());
			if (!guard(*renderer, view.get(), [&] { return shell.show(*view); })) return;
		}
		app::set_crash_context("Game", "");
		notice = view->get_leaving_reason();
	}
}

// only if the player starts an installed program as usual
std::optional<std::string> find_update_url(const app::Options& options)
{
	if (options.update_url) return options.update_url;
	const bool is_usual = options.level_name.empty() && options.model_name.empty() && !options.flies && !options.is_automated();
	if (!is_usual || !update::is_installed()) return std::nullopt;
	return app::update_url;
}

// the program with its window
void show(const app::Options& options)
{
	// the installer starts it again afterwards if it was asked to
	if (!update::register_running_program(app::product_id)) return;
	start_log(options);
	if (options.profiles) profile::enable();
	std::optional<app::Updates> updates;
	if (const std::optional<std::string> url = find_update_url(options)) updates.emplace(*url, get_user_directory(options) / "updates", get_save_directory(options), app::load_settings(get_settings_path(options)).updates_automatically);
	try
	{
		run(options, updates ? &*updates : nullptr);
	}
	catch (...)
	{
		// the newer version may be the one that works
		if (updates) updates->finish();
		throw;
	}
	if (updates) updates->finish();
	if (options.profiles) spdlog::info("What took how long, in milliseconds:\n{}", profile::report());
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
		show(*options);
	}
	catch (const Crash& e)
	{
		std::fprintf(stderr, "%s\n", e.what());
		if (options->is_automated()) return EXIT_FAILURE;
		constexpr std::array<SDL_MessageBoxButtonData, 2> buttons{{{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Close"}, {0, 1, "Show the report"}}};
		const SDL_MessageBoxData box{.flags = SDL_MESSAGEBOX_ERROR, .window = nullptr, .title = app::product_name, .message = e.what(), .numbuttons = e.get_report() ? 2 : 1, .buttons = buttons.data(), .colorScheme = nullptr};
		int button = 0;
		if (SDL_ShowMessageBox(&box, &button) && button == 1) app::open_directory(*e.get_report());
		return EXIT_FAILURE;
	}
	catch (const std::exception& e)
	{
		std::fprintf(stderr, "%s\n", e.what());
		if (!options->is_automated()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, app::product_name, e.what(), nullptr);
		return EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}
