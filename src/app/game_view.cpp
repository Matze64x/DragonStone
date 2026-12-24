#include "app/game_view.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <random>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <imgui.h>
#include <spdlog/spdlog.h>

#include "formats/text.hpp"
#include "model/texture_cache.hpp"

namespace app
{
namespace
{
constexpr const char* character_file = "Win32/Characters/Templates/PlayerHumanMale.cat";
constexpr const char* character_animations = "Win32/Characters/HumanMale/Player_M_Base.kfm";
constexpr const char* death_animations = "Win32/Characters/HumanMale/Human_M_Die.kfm";
constexpr const char* player_speaker = "Player";
// what the camera looks at, above the feet
constexpr float eye_height = 1.55f;
// a slow machine shows fewer pictures, but then the game runs slower as well instead of trying to catch up forever
constexpr float max_seconds_per_frame = 0.1f;
constexpr ImU32 text_color = IM_COL32(255, 240, 210, 255);
constexpr ImU32 shade_color = IM_COL32(0, 0, 0, 150);

// The texts have names such as [JUMP] for keys.
std::string insert_keys(std::string text)
{
	constexpr std::array<std::pair<std::string_view, std::string_view>, 7> keys{{{"[PLAYER_FORWARD]", "W"}, {"[PLAYER_BACKWARDS]", "S"}, {"[PLAYER_STRAFE_LEFT]", "A"}, {"[PLAYER_STRAFE_RIGHT]", "D"}, {"[JUMP]", "Space"}, {"[INTERACT_ITEM]", "E"}, {"[QUESTLOG_TOGGLE]", "L"}}};
	for (const auto& [name, key] : keys)
	{
		for (std::size_t position = text.find(name); position != std::string::npos; position = text.find(name, position)) text.replace(position, name.size(), key);
	}
	return text;
}

float get_font_size()
{
	return std::max(ImGui::GetIO().DisplaySize.y / 36.0f, 14.0f);
}

// of the current window
void set_font_size(float size)
{
	// ImGui::GetFontSize() would include the scale that the window still has from the last frame
	ImGui::SetWindowFontScale(size / ImGui::GetFont()->FontSize);
}

// In the middle of the screen, as wide as a part of it. The height is that of its lower or upper end, as a part of the screen.
void draw_text(const std::string& text, float height, bool grows_up, float size_factor = 1.0f)
{
	constexpr float max_width = 0.7f;
	if (text.empty()) return;
	ImDrawList* const list = ImGui::GetForegroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float size = get_font_size() * size_factor;
	const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(size, screen.x * max_width, screen.x * max_width, text.c_str());
	const ImVec2 position((screen.x - extent.x) / 2.0f, screen.y * height - (grows_up ? extent.y : 0.0f));
	const float margin = size * 0.4f;
	list->AddRectFilled(ImVec2(position.x - margin, position.y - margin), ImVec2(position.x + extent.x + margin, position.y + extent.y + margin), shade_color, margin);
	list->AddText(ImGui::GetFont(), size, position, text_color, text.c_str(), nullptr, screen.x * max_width);
}
} // namespace

GameView::GameView(const formats::GameFiles& files, LevelScene& scene, render::Renderer& renderer, MenuContext& context, const Start& start) : files(files), scene(scene), renderer(renderer), library(files, scene.get_catalog(), scene.get_textures()), characters(library, renderer), lighting_name(start.lighting_name), context(context), sounds(files, context.sounds), menu(context), video_directory(start.video_directory), video(renderer, start.has_sound), skill_video(renderer, start.has_sound), episode(start.episode)
{
	if (!start.level_name.empty())
	{
		const std::vector<std::string> levels = world::find_levels(files);
		const auto level = std::ranges::find_if(levels, [&](const std::string& name) { return formats::to_lower(name).contains(formats::to_lower(start.level_name)); });
		if (level == levels.end()) throw std::runtime_error("The game has no level whose name contains \"" + start.level_name + "\"");
		episode = world::get_episode(*level);
		first_level = game::LevelRequest{.level_directory = *level};
		// where players usually begin, or at any other place with a name
		const world::Triggers triggers = world::load_triggers(files, episode);
		const world::Point* place = nullptr;
		for (const auto& [name, point] : triggers.points)
		{
			if (formats::to_lower(point.level_directory) == formats::to_lower(*level) && (!place || (point.is_beginning && !place->is_beginning))) place = &point;
		}
		if (place)
		{
			first_level->position = place->position;
			first_level->yaw = std::atan2(place->direction.x, place->direction.y);
		}
		if (start.position) first_level->position = {(*start.position)[0], (*start.position)[1], (*start.position)[2]};
		if (start.direction) first_level->yaw = glm::radians((*start.direction)[0]);
	}
	if (start.direction) first_pitch = glm::radians((*start.direction)[1]);
	begin_game();
	if (!start.save.empty()) load_game(start.save);
}

void GameView::begin_game()
{
	// the new hero may wear something else in the same level
	outfit_version = ~uint64_t(0);
	sounds.clear();
	game = std::make_unique<game::Game>(files, game::Game::Setup{.episode = episode, .seed = std::random_device()(), .get_animation_times = [this](const std::string& model_file) { return characters.get_animation_times(model_file); }, .get_player_animation_times = [this](const std::string& weapon) { return std::make_shared<const sim::AnimationTimes>(sim::read_animation_times(library.load_set(get_player_animation_files(weapon))->get_animations())); }, .shows_videos = true});
	game->start(first_level);
}

void GameView::save_game(const std::filesystem::path& path, const char* notice)
{
	if (!context.saves.is_usable()) return;
	if (!game->can_save())
	{
		game->show_notice("The game can't be saved now.");
		return;
	}
	try
	{
		context.saves.write(path, game::write_save(game->save()));
		game->show_notice(notice);
		constexpr uint32_t picture_width = 640;
		renderer.request_picture(picture_width, [saves = context.saves, path](render::Renderer::Picture picture)
		{
			try
			{
				saves.write_picture(path, {.width = picture.width, .height = picture.height, .pixels = std::move(picture.pixels)});
			}
			catch (const std::exception& e)
			{
				// one can do without
				spdlog::warn("{}", e.what());
			}
		});
	}
	catch (const std::exception& e)
	{
		spdlog::error("{}", e.what());
		game->show_notice(e.what());
	}
}

void GameView::load_game(const std::filesystem::path& path)
{
	try
	{
		game::SaveData data = game::read_save(read_file(path));
		if (data.episode != game->get_episode())
		{
			episode = data.episode;
			first_level.reset();
			begin_game();
		}
		game->load(std::move(data));
		video.stop();
		shows_menu = false;
		dead_seconds = 0.0f;
		spdlog::info("Loaded {}", path.string());
	}
	catch (const std::runtime_error& e)
	{
		spdlog::warn("{}: {}", path.string(), e.what());
		game->show_notice("This game can't be loaded.");
	}
}

void GameView::open_menu(MenuScreen::Page page)
{
	menu.open(page);
	shows_menu = true;
}

void GameView::act(const MenuScreen::Action& action)
{
	using Kind = MenuScreen::Action::Kind;
	switch (action.kind)
	{
		case Kind::Resume: shows_menu = false; break;
		case Kind::Save:
			save_game(action.save.empty() ? context.saves.find_new_path() : action.save, "Saved");
			shows_menu = false;
			break;
		case Kind::Load: load_game(action.save); break;
		case Kind::Leave: wants_to_leave = true; break;
		// these are only in the main menu
		case Kind::None:
		case Kind::Begin:
		case Kind::Quit:
		case Kind::InstallUpdate: break;
	}
}

bool GameView::play_video(const vkte::EventHandler& event_handler, float seconds)
{
	if (video.is_playing())
	{
		if (event_handler.was_key_pressed(vkte::Key::Escape) || event_handler.was_key_pressed(vkte::Key::Space)) video.stop();
		else video.update(seconds);
		if (!video.is_playing()) game->end_video();
		return true;
	}
	const std::string* const wanted = game->get_video();
	if (!wanted) return false;
	std::string name = formats::normalize_path(*wanted);
	// some names begin with the directory
	if (name.starts_with("video/")) name.erase(0, 6);
	if (std::error_code error; !std::filesystem::exists(video_directory / name, error) || !video.begin(video_directory / name)) game->end_video();
	return true;
}

std::vector<std::string> GameView::get_player_animation_files(const std::string& weapon) const
{
	std::string name = weapon;
	std::ranges::transform(name, name.begin(), [](unsigned char letter) { return char(std::toupper(letter)); });
	return {std::format("Win32/Characters/HumanMale/Player_M_Base_{}.kfm", name), character_animations, death_animations};
}

void GameView::dress_player()
{
	holds_weapons = game->get_simulation() && game->get_simulation()->is_fighting(own_player);
	const std::string weapon = game->get_weapon_name(own_player);
	weapon_ending = "_" + weapon;
	const std::shared_ptr<const model::CharacterModel> source = library.load(character_file, get_player_animation_files(weapon), game->get_outfit(own_player, holds_weapons));
	const auto [renderer_model, is_new] = player_models.try_emplace(source.get());
	if (is_new) renderer_model->second = renderer.add_model(source->model);
	player_view.emplace(source, renderer_model->second);
	outfit_version = game->get_outfit_version();
}

void GameView::change_level()
{
	const std::string directory = game->get_level_request()->level_directory;
	// some doors lead to another place in the same level
	if (!player_view || formats::to_lower(directory) != formats::to_lower(scene.get_level().name))
	{
		scene.load(game->get_episode(), directory, lighting_name);
		player_view.reset();
		player_models.clear();
		characters.clear();
		dress_player();
	}
	else characters.clear();
	game->enter(scene.get_level());
	sounds.enter(game->get_episode(), scene.get_level());
	last_state = game->get_simulation()->get_player(own_player);
	shown_position = last_state.position;
	shown_yaw = last_state.yaw;
	remaining_seconds = 0.0f;
	camera_yaw = last_state.yaw;
	camera_pitch = std::exchange(first_pitch, std::nullopt).value_or(-0.15f);
	camera_distance = wanted_distance;
	scene.adapt_exposure(shown_position, {});
	// what isn't there has to vanish
	visibility_version = game->get_visibility_version() - 1;
}

bool GameView::has_choices() const
{
	return game->get_message() || (game->get_dialog() && !game->get_dialog()->get_choices().empty());
}

void GameView::read_input(const vkte::EventHandler& event_handler)
{
	constexpr float radians_per_pixel = 0.0028f;
	constexpr float min_pitch = -1.3f;
	constexpr float max_pitch = 0.9f;
	// closes what is open first
	if (event_handler.was_key_pressed(vkte::Key::Escape))
	{
		if (game->get_trade()) input.command = {.kind = game::PlayerInput::Command::Kind::CloseTrade, .number = 0, .slot = {}};
		else if (game->get_open_container()) input.command = {.kind = game::PlayerInput::Command::Kind::CloseContainer, .number = 0, .slot = {}};
		else if (shows_skills) shows_skills = false;
		else if (shows_inventory) shows_inventory = false;
		else return open_menu(MenuScreen::Page::Pause);
	}
	if (event_handler.was_key_pressed(vkte::Key::F5)) save_game(context.saves.get_quick_path(), "Saved");
	if (event_handler.was_key_pressed(vkte::Key::H)) input.command = {.kind = game::PlayerInput::Command::Kind::RestoreHealth, .number = 0, .slot = {}};
	if (event_handler.was_key_pressed(vkte::Key::M)) input.command = {.kind = game::PlayerInput::Command::Kind::RestoreMana, .number = 0, .slot = {}};
	if (event_handler.was_key_pressed(vkte::Key::I)) shows_inventory = !shows_inventory;
	const bool is_free = !game->get_dialog() && !game->get_message() && !game->get_trade() && !game->is_cutscene();
	shows_skills = is_free && shows_skills != event_handler.was_key_pressed(vkte::Key::K);
	if (event_handler.was_key_pressed(vkte::Key::R) && game->get_open_container()) input.command = {.kind = game::PlayerInput::Command::Kind::TakeAll, .number = 0, .slot = {}};
	if (event_handler.was_key_pressed(vkte::Key::Tab)) walks = !walks;
	if (event_handler.was_key_pressed(vkte::Key::L)) shows_quests = !shows_quests;
	if (captures_mouse())
	{
		const vkte::MouseVector motion = event_handler.get_mouse_motion();
		camera_yaw += motion.x * radians_per_pixel;
		camera_pitch = std::clamp(camera_pitch - motion.y * radians_per_pixel, min_pitch, max_pitch);
	}
	wanted_distance = std::clamp(wanted_distance - event_handler.get_mouse_wheel_motion().y * 0.5f, 1.5f, 9.0f);
	const auto get_direction = [&](vkte::Key forwards, vkte::Key backwards) { return float(event_handler.is_key_down(forwards)) - float(event_handler.is_key_down(backwards)); };
	const float right = get_direction(vkte::Key::D, vkte::Key::A);
	const float forward = get_direction(vkte::Key::W, vkte::Key::S);
	input.movement.direction = glm::vec2(std::cos(camera_yaw), -std::sin(camera_yaw)) * right + glm::vec2(std::sin(camera_yaw), std::cos(camera_yaw)) * forward;
	input.movement.walks = walks;
	if (captures_mouse())
	{
		input.movement.attacks = input.movement.attacks || event_handler.is_key_down(vkte::Key::MouseLeft);
		// what is in the middle of the picture, as seen from the shoulder
		constexpr float far_away = 60.0f;
		constexpr float shoulder_height = 1.35f;
		const glm::vec3 view(std::cos(camera_pitch) * std::sin(camera_yaw), std::cos(camera_pitch) * std::cos(camera_yaw), std::sin(camera_pitch));
		const glm::vec3 start = camera.position + view * camera_distance;
		const float distance = game->get_collision()->cast_ray(start, view, far_away).value_or(far_away);
		input.movement.aim = start + view * distance - (shown_position + glm::vec3(0.0f, 0.0f, shoulder_height));
	}
	// these last until the next tick
	input.movement.jumps = input.movement.jumps || event_handler.was_key_pressed(vkte::Key::Space);
	input.interacts = input.interacts || event_handler.was_key_pressed(vkte::Key::E);
	input.skips = input.skips || event_handler.was_key_pressed(vkte::Key::Space) || event_handler.was_key_pressed(vkte::Key::MouseLeft);
	constexpr std::array number_keys{vkte::Key::One, vkte::Key::Two, vkte::Key::Three, vkte::Key::Four, vkte::Key::Five, vkte::Key::Six, vkte::Key::Seven, vkte::Key::Eight, vkte::Key::Nine};
	for (std::size_t i = 0; i < number_keys.size(); i++)
	{
		if (!event_handler.was_key_pressed(number_keys[i])) continue;
		// in the window for skills, it puts one there
		if (has_choices()) input.choice = uint32_t(i);
		else if (!shows_skills) input.skill = uint32_t(i);
	}
}

void GameView::update(const vkte::EventHandler& event_handler, float seconds)
{
	// first, one sees what happens
	constexpr float end_delay = 2.0f;
	act(std::exchange(menu_action, {}));
	if (event_handler.was_key_pressed(vkte::Key::F9))
	{
		if (const std::vector<std::filesystem::path> all = context.saves.find_all(); !all.empty()) load_game(all.front());
	}
	const bool shows_video = !wants_to_leave && play_video(event_handler, seconds);
	context.sounds.set_paused(shows_video);
	if (wants_to_leave || shows_video) return;
	if (is_loading())
	{
		if (!std::exchange(has_announced_loading, true)) return;
		change_level();
		has_announced_loading = false;
		// the time that it took doesn't count
		seconds = 0.0f;
	}
	if (shows_menu) menu.update();
	else read_input(event_handler);
	play_skill_video(seconds);
	seconds = std::min(seconds, max_seconds_per_frame);
	dead_seconds = game->is_dead(own_player) ? dead_seconds + seconds : 0.0f;
	if (dead_seconds > end_delay && !shows_menu) open_menu(MenuScreen::Page::End);
	if (!shows_menu) remaining_seconds += seconds;
	while (remaining_seconds >= sim::seconds_per_tick && !game->get_level_request() && !game->get_video())
	{
		last_state = game->get_simulation()->get_player(own_player);
		characters.remember(*game->get_simulation()->get_characters());
		game->tick(std::span(&input, 1));
		input = game::PlayerInput{.movement = {.direction = input.movement.direction, .walks = walks}};
		remaining_seconds -= sim::seconds_per_tick;
	}
	for (const std::string& problem : game->take_problems()) spdlog::warn("{}", problem);
	// the picture stays as it is until the next frame
	if (game->get_level_request()) return;
	if (context.saves.is_usable() && game->take_autosave_request()) save_game(context.saves.find_automatic_path(), "Saved automatically");
	if (outfit_version != game->get_outfit_version() || holds_weapons != game->get_simulation()->is_fighting(own_player)) dress_player();
	if (visibility_version != game->get_visibility_version())
	{
		scene.filter([this](const std::string& name) { return game->is_scenery_visible(name); }, [this](const world::Item& item) { return game->is_item_visible(item) ? std::optional(game->get_item_transform(item)) : std::nullopt; });
		visibility_version = game->get_visibility_version();
	}
	const sim::PlayerState& state = game->get_simulation()->get_player(own_player);
	const float part = remaining_seconds / sim::seconds_per_tick;
	// further than that in a tick, it was moved by the story
	constexpr float max_step = 2.0f;
	shown_position = glm::distance(last_state.position, state.position) < max_step ? glm::mix(last_state.position, state.position, part) : state.position;
	shown_yaw = last_state.yaw + std::remainder(state.yaw - last_state.yaw, 2.0f * std::acos(-1.0f)) * part;
	player_view->update({.speed = glm::length(glm::vec2(state.velocity)), .is_on_ground = state.is_on_ground, .air_seconds = state.air_seconds, .vertical_speed = state.velocity.z, .animation = game->get_dialog() ? game->get_dialog()->find_animation(player_speaker) : state.animation, .animation_start = game->get_dialog() ? 0 : state.animation_tick, .ending = holds_weapons && !game->get_dialog() ? weapon_ending : std::string(), .is_dead = state.is_dead}, seconds);

	const bool is_dialog_camera = place_story_camera();
	if (!is_dialog_camera) place_camera(seconds);
	sounds.update(*game, is_dialog_camera ? camera.position : shown_position + glm::vec3(0.0f, 0.0f, eye_height), glm::vec3(std::cos(camera.yaw), -std::sin(camera.yaw), 0.0f));
	scene.get_environment().seconds += seconds;
	scene.adapt_exposure(is_dialog_camera ? camera.position : shown_position, seconds);
	load_icons();
	target = game->get_trade() || game->get_message() ? std::nullopt : game->find_target(own_player);
	const auto get_index = [&](game::Target::Kind kind) { return target && target->kind == kind ? std::optional(target->index) : std::nullopt; };
	std::vector<render::ModelInstance>& all = scene.collect_instances(camera.position, get_index(game::Target::Kind::Item));
	// one would look into the body
	constexpr float min_distance = 0.8f;
	if (is_dialog_camera ? !hides_player : camera_distance > min_distance) all.push_back(player_view->get_instance(shown_position, shown_yaw));
	characters.update(*game->get_simulation()->get_characters(), part, seconds, camera.position);
	characters.add_instances(all, get_index(game::Target::Kind::Character));
	sounds.update_characters(*game, characters, *player_view, shown_position);
	instances = all;
}

bool GameView::place_story_camera()
{
	field_of_view.reset();
	hides_player = false;
	if (const std::optional<game::CameraShot> shot = game->get_camera_shot())
	{
		camera.position = shot->position;
		camera.yaw = std::atan2(shot->direction.x, shot->direction.y);
		camera.pitch = std::asin(std::clamp(shot->direction.z, -1.0f, 1.0f));
		field_of_view = shot->field_of_view;
		return true;
	}
	const game::DialogPlayer* const dialog = game->get_dialog();
	const world::Dialog::Camera* const source = dialog ? dialog->find_camera() : nullptr;
	if (!source) return false;
	camera.position = source->position;
	camera.yaw = source->yaw;
	if (!source->speaker.empty())
	{
		const std::optional<game::Game::Speaker> speaker = game->find_speaker(source->speaker);
		if (!speaker) return false;
		// it turns with whoever talks
		const float turn = speaker->yaw - source->speaker_yaw;
		const glm::vec3 offset = source->position;
		camera.position = speaker->position + glm::vec3(offset.x * std::cos(turn) + offset.y * std::sin(turn), offset.y * std::cos(turn) - offset.x * std::sin(turn), offset.z);
		camera.yaw = speaker->yaw + source->yaw;
		// whoever stands in front of the camera is left out
		constexpr float body_radius = 0.6f;
		const glm::vec2 way = glm::vec2(speaker->position - camera.position);
		const glm::vec2 player = glm::vec2(shown_position - camera.position);
		const float part = glm::dot(player, way) / std::max(glm::dot(way, way), 0.01f);
		const bool is_speaker = glm::distance(speaker->position, shown_position) < 0.1f;
		hides_player = !is_speaker && part > -0.3f && part < 1.0f && glm::distance(player, way * part) < body_radius;
	}
	camera.pitch = source->pitch;
	field_of_view = source->field_of_view;
	return true;
}

void GameView::place_camera(float seconds)
{
	constexpr float camera_radius = 0.2f;
	constexpr float return_speed = 6.0f;
	camera.yaw = camera_yaw;
	camera.pitch = camera_pitch;
	const glm::vec3 eye = shown_position + glm::vec3(0.0f, 0.0f, eye_height);
	const glm::vec3 backwards = -glm::vec3(std::cos(camera_pitch) * std::sin(camera_yaw), std::cos(camera_pitch) * std::cos(camera_yaw), std::sin(camera_pitch));
	// comes closer at once if something is in the way, and goes back slowly
	const float free_distance = game->get_collision()->cast_sphere(eye, camera_radius, backwards, wanted_distance).value_or(wanted_distance);
	camera_distance = std::min(free_distance, camera_distance + return_speed * seconds);
	camera.position = eye + backwards * camera_distance;
}

render::View GameView::get_view(vk::Extent2D resolution) const
{
	if (!player_view) return {};
	return {.camera = {.view_projection = camera.get_view_projection(float(resolution.width) / float(resolution.height), field_of_view), .position = camera.position}, .environment = scene.get_environment(), .instances = instances};
}

void GameView::draw_debug_ui()
{
	if (is_loading()) return;
	const sim::PlayerState& state = game->get_simulation()->get_player(own_player);
	ImGui::Text("%s", scene.get_level().name.c_str());
	ImGui::Text("At %.1f, %.1f, %.1f, %.1f m/s, %s", double(state.position.x), double(state.position.y), double(state.position.z), double(glm::length(state.velocity)), state.is_on_ground ? "on the ground" : "in the air");
}

void GameView::draw_overlay()
{
	if (video.is_playing() || game->get_video()) return video.draw();
	if (is_loading()) return draw_loading_screen(context.ui);
	if (shows_menu)
	{
		menu_action = menu.draw(game->can_save());
		return;
	}
	if (game->get_trade()) return draw_trade();
	draw_dialog();
	draw_message();
	if (shows_quests) draw_quests();
	if (shows_inventory) draw_inventory();
	if (shows_skills) return draw_skills();
	if (game->get_open_container()) draw_container();
	draw_fight();
	draw_text(insert_keys(game->get_hint()), 0.05f, false, 0.8f);
	draw_text(game->get_notice(), 0.6f, true, 0.8f);
	if (game->get_dialog() || game->get_message()) return;
	std::string remark;
	for (const std::unique_ptr<game::DialogPlayer>& player : game->get_remarks())
	{
		const world::Dialog::Line& line = player->get_line();
		if (!line.text.empty()) remark += std::format("{}{}: {}", remark.empty() ? "" : "\n", line.speaker, line.text);
	}
	draw_text(remark, 0.95f, true, 0.9f);
	draw_target();
}

void GameView::draw_dialog()
{
	const game::DialogPlayer* const dialog = game->get_dialog();
	if (!dialog) return;
	const std::vector<std::size_t>& choices = dialog->get_choices();
	const world::Dialog::Line& line = dialog->get_line();
	if (choices.empty())
	{
		if (!line.text.empty()) draw_text(std::format("{}: {}", line.speaker, line.text), 0.95f, true);
		return;
	}
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(screen.x / 2.0f, screen.y * 0.95f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
	ImGui::SetNextWindowSize(ImVec2(screen.x * 0.7f, 0.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
	ImGui::Begin("Dialog", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	set_font_size(get_font_size() * 0.9f);
	for (std::size_t i = 0; i < choices.size(); i++)
	{
		ImGui::PushID(int(i));
		const std::string text = std::format("{}. {}", i + 1, dialog->get_dialog().lines[choices[i]].text);
		const float width = ImGui::GetContentRegionAvail().x;
		const ImVec2 position = ImGui::GetCursorPos();
		if (ImGui::Selectable("##choice", false, 0, ImVec2(width, ImGui::CalcTextSize(text.c_str(), nullptr, false, width).y))) input.choice = uint32_t(i);
		ImGui::SetCursorPos(position);
		ImGui::TextWrapped("%s", text.c_str());
		ImGui::PopID();
	}
	ImGui::End();
	ImGui::PopStyleVar();
}

void GameView::draw_message()
{
	const std::optional<game::Message>& message = game->get_message();
	if (!message) return;
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(screen.x / 2.0f, screen.y / 2.0f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(screen.x * 0.45f, 0.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
	ImGui::Begin("Message", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	set_font_size(get_font_size());
	ImGui::TextWrapped("%s", message->text.c_str());
	for (std::size_t i = 0; i < message->buttons.size(); i++)
	{
		if (i > 0) ImGui::SameLine();
		if (ImGui::Button(std::format("{}. {}", i + 1, message->buttons[i]).c_str())) input.choice = uint32_t(i);
	}
	ImGui::End();
	ImGui::PopStyleVar();
}

void GameView::draw_quests() const
{
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(screen.x * 0.98f, screen.y * 0.15f), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
	ImGui::SetNextWindowSize(ImVec2(screen.x * 0.4f, 0.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
	ImGui::Begin("Quests", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	set_font_size(get_font_size() * 0.8f);
	const std::vector<game::Game::QuestEntry> quests = game->get_quests();
	if (quests.empty()) ImGui::TextUnformatted("There are no quests yet.");
	for (auto entry = quests.rbegin(); entry != quests.rend(); ++entry)
	{
		ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.4f, 1.0f), "%s (%s)", entry->quest->name.c_str(), entry->status ? entry->status->name.c_str() : "?");
		if (entry->status) ImGui::TextWrapped("%s", entry->status->description.c_str());
	}
	ImGui::End();
	ImGui::PopStyleVar();
}

std::optional<ImVec2> GameView::project(glm::vec3 place) const
{
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const glm::vec4 projected = camera.get_view_projection(screen.x / screen.y, field_of_view) * glm::vec4(place, 1.0f);
	if (projected.w < 0.1f) return std::nullopt;
	return ImVec2((projected.x / projected.w + 1.0f) / 2.0f * screen.x, (1.0f - projected.y / projected.w) / 2.0f * screen.y);
}

void GameView::draw_fight()
{
	if (game->get_dialog() || game->is_cutscene() || game->get_camera_shot()) return;
	constexpr ImU32 health_color = IM_COL32(190, 35, 30, 255);
	constexpr ImU32 mana_color = IM_COL32(45, 85, 200, 255);
	ImDrawList* const list = ImGui::GetBackgroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float unit = get_font_size();
	const auto draw_bar = [&](ImVec2 start, ImVec2 size, float part, ImU32 color)
	{
		list->AddRectFilled(ImVec2(start.x - 2.0f, start.y - 2.0f), ImVec2(start.x + size.x + 2.0f, start.y + size.y + 2.0f), IM_COL32(0, 0, 0, 170));
		list->AddRectFilled(start, ImVec2(start.x + size.x * std::clamp(part, 0.0f, 1.0f), start.y + size.y), color);
	};
	const sim::Characters& all = *game->get_simulation()->get_characters();
	for (std::size_t i = 0; i < all.get_count(); i++)
	{
		const sim::CharacterState& state = all.get_state(i);
		const world::Character& source = all.get_source(i);
		constexpr float max_distance = 35.0f;
		if (state.is_dead || !state.is_on_stage || !state.is_awake || !all.are_enemies(sim::CharacterId(own_player), sim::Characters::to_id(i)) || (!state.is_fighting && state.health >= state.max_health) || glm::distance(state.position, shown_position) > max_distance) continue;
		const std::optional<ImVec2> place = project(state.position + glm::vec3(0.0f, 0.0f, source.height + 0.2f));
		if (!place) continue;
		const ImVec2 size(unit * 4.0f, unit * 0.3f);
		draw_bar(ImVec2(place->x - size.x / 2.0f, place->y), size, state.health / state.max_health, health_color);
		const std::string name = std::format("{}{}{}", source.title, source.title.empty() ? "Level " : ", level ", source.combat.level);
		const float font_size = unit * 0.6f;
		const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(font_size, screen.x, 0.0f, name.c_str());
		list->AddText(ImGui::GetFont(), font_size, ImVec2(place->x - extent.x / 2.0f, place->y - extent.y - 3.0f), text_color, name.c_str());
	}
	// until there are real flames
	for (const sim::Zone& zone : all.get_zones())
	{
		constexpr int count = 48;
		const float time = scene.get_environment().seconds;
		for (int i = 0; i < count; i++)
		{
			const float angle = float(i) / float(count) * 2.0f * std::acos(-1.0f);
			const float phase = time * 1.7f + float(i) * 0.61f;
			const float rise = phase - std::floor(phase);
			const std::optional<ImVec2> flame = project(zone.position + glm::vec3(std::sin(angle) * zone.radius, std::cos(angle) * zone.radius, rise * 1.1f));
			if (!flame) continue;
			const float flame_size = std::clamp(unit * 5.0f / std::max(glm::distance(zone.position, camera.position), 1.0f), 1.5f, unit) * (1.0f - rise * 0.7f);
			list->AddCircleFilled(*flame, flame_size, IM_COL32(255, int(190.0f - 130.0f * rise), 40, int(190.0f * (1.0f - rise))));
		}
	}
	for (const sim::Projectile& projectile : all.get_projectiles())
	{
		const std::optional<ImVec2> front = project(projectile.position);
		const std::optional<ImVec2> back = project(projectile.position - glm::normalize(projectile.velocity) * 0.8f);
		if (!front || !back) continue;
		const float size = std::clamp(unit * 4.0f / std::max(glm::distance(projectile.position, camera.position), 1.0f), 1.5f, unit);
		if (projectile.impact.kind == rpg::DamageKind::Magic) list->AddCircleFilled(*front, size, IM_COL32(255, 150, 60, 230));
		else list->AddLine(*back, *front, IM_COL32(230, 215, 180, 255), std::max(size * 0.4f, 1.5f));
	}
	const rpg::Hero& hero = game->get_hero(own_player);
	const ImVec2 size(unit * 11.0f, unit * 0.7f);
	const ImVec2 start(unit, screen.y - unit * 3.0f);
	draw_bar(start, size, hero.health / float(rpg::get_max_health(hero)), health_color);
	draw_skill_bar();
	draw_bar(ImVec2(start.x, start.y + unit), size, hero.mana / float(rpg::get_max_mana(hero)), mana_color);
	// how many things there are that help, and what works
	const auto count = [&](bool (*restores)(const world::ItemPrototype&))
	{
		int sum = 0;
		for (const rpg::ItemStack& stack : hero.inventory.get_bag())
		{
			const world::ItemPrototype* const prototype = game->get_item_data().find(stack.prototype);
			if (prototype && restores(*prototype)) sum += stack.amount;
		}
		return sum;
	};
	const auto draw_label = [&](float line, const std::string& text) { list->AddText(ImGui::GetFont(), unit * 0.7f, ImVec2(start.x + size.x + unit * 0.5f, start.y + unit * line), text_color, text.c_str()); };
	if (const int amount = count(rpg::restores_health); amount > 0) draw_label(0.0f, std::format("H: {}", amount));
	if (const int amount = count(rpg::restores_mana); amount > 0) draw_label(1.0f, std::format("M: {}", amount));
	std::string effects;
	std::string_view last_source;
	for (const rpg::ActiveEffect& effect : hero.effects)
	{
		// a skill may have several
		if (!effect.source.empty() && effect.source == last_source) continue;
		last_source = effect.source;
		effects += std::format("{}{} {:.0f} s", effects.empty() ? "" : ", ", !effect.source.empty() ? effect.source : effect.type == "mmr" ? "armor" : effect.type, std::ceil(effect.seconds));
	}
	list->AddText(ImGui::GetFont(), unit * 0.7f, ImVec2(start.x, start.y - unit), text_color, effects.c_str());
	if (weapon_ending == "_bow" && holds_weapons) list->AddCircle(ImVec2(screen.x / 2.0f, screen.y / 2.0f), unit * 0.25f, text_color, 0, 2.0f);
	// a red shade for a moment after a blow
	constexpr float shade_ticks = 20.0f;
	const float age = float(game->get_tick_count() - game->get_last_hit_tick());
	if (game->get_last_hit_tick() > 0 && age < shade_ticks) list->AddRectFilled(ImVec2(0.0f, 0.0f), screen, IM_COL32(160, 0, 0, int(35.0f * (1.0f - age / shade_ticks))));
}

void GameView::draw_target()
{
	if (!target) return;
	std::string name;
	const char* action = "Use";
	glm::vec3 place(0.0f);
	if (target->kind == game::Target::Kind::Character)
	{
		const sim::Characters& all = *game->get_simulation()->get_characters();
		if (target->index >= all.get_count()) return;
		name = all.get_source(target->index).title;
		const bool is_dead = all.get_state(target->index).is_dead;
		action = is_dead ? "Search" : "Talk";
		if (is_dead && !name.empty()) name += " (dead)";
		place = all.get_state(target->index).position + glm::vec3(0.0f, 0.0f, is_dead ? 0.6f : all.get_source(target->index).height + 0.25f);
	}
	else
	{
		const world::Item& item = scene.get_level().items[target->index];
		name = item.title;
		place = glm::vec3(game->get_item_transform(item)[3]) + glm::vec3(0.0f, 0.0f, item.type == "Door" ? 1.6f : 0.9f);
	}
	const std::string text = std::format("E: {}", name.empty() ? std::string(action) : name);
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float size = get_font_size() * 0.85f;
	const float margin = size * 0.4f;
	const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(size, screen.x, 0.0f, text.c_str());
	// what is behind the camera is named at the lower end
	ImVec2 position((screen.x - extent.x) / 2.0f, screen.y * 0.75f);
	if (const std::optional<ImVec2> projected = project(place)) position = ImVec2(projected->x - extent.x / 2.0f, projected->y - extent.y);
	position.x = std::clamp(position.x, margin, std::max(screen.x - extent.x - margin, margin));
	position.y = std::clamp(position.y, margin, screen.y * 0.85f);
	ImDrawList* const list = ImGui::GetForegroundDrawList();
	list->AddRectFilled(ImVec2(position.x - margin, position.y - margin), ImVec2(position.x + extent.x + margin, position.y + extent.y + margin), shade_color, margin);
	list->AddText(ImGui::GetFont(), size, position, text_color, text.c_str());
}

uint64_t GameView::find_icon(const std::string& name)
{
	if (name.empty()) return 0;
	const auto icon = icons.find(name);
	if (icon != icons.end()) return icon->second;
	// nothing can be loaded while the frame is drawn
	wanted_icons.insert(name);
	return 0;
}

void GameView::load_icons()
{
	for (const std::string& name : wanted_icons)
	{
		uint64_t& icon = icons[name];
		model::Texture texture{.name = model::TextureCache::to_file_name(name + ".dds"), .pixels = nullptr};
		texture.pixels = scene.get_textures().load(texture.name);
		if (texture.pixels) icon = renderer.add_picture(texture);
		else spdlog::warn("The game has no picture {}", name);
	}
	wanted_icons.clear();
}

void GameView::draw_tooltip(const rpg::ItemStack& stack) const
{
	const world::ItemPrototype* const prototype = game->get_item_data().find(stack.prototype);
	if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) return;
	ImGui::BeginTooltip();
	set_font_size(get_font_size() * 0.7f);
	ImGui::TextUnformatted(prototype && !prototype->title.empty() ? prototype->title.c_str() : stack.prototype.c_str());
	if (prototype)
	{
		if (prototype->max_damage > 0) ImGui::Text("Damage %d-%d", prototype->min_damage, prototype->max_damage);
		if (prototype->max_magic_damage > 0) ImGui::Text("Magic damage %d-%d", prototype->min_magic_damage, prototype->max_magic_damage);
		if (prototype->melee_armor + prototype->ranged_armor + prototype->magic_armor > 0) ImGui::Text("Armor %d, against arrows %d, against magic %d", prototype->melee_armor, prototype->ranged_armor, prototype->magic_armor);
		if (!prototype->slots.empty()) ImGui::Text("From level %d", prototype->min_level);
		for (const world::ItemEffect& effect : prototype->effects) ImGui::TextUnformatted(effect.description.c_str());
		ImGui::Text("Worth %d gold", prototype->gold);
		if (!prototype->description.empty())
		{
			ImGui::PushTextWrapPos(get_font_size() * 22.0f);
			ImGui::TextUnformatted(prototype->description.c_str());
			ImGui::PopTextWrapPos();
		}
	}
	ImGui::EndTooltip();
}

bool GameView::draw_picture(const rpg::ItemStack& stack, float size)
{
	const world::ItemPrototype* const prototype = game->get_item_data().find(stack.prototype);
	const uint64_t icon = prototype ? find_icon(prototype->icon) : 0;
	const ImVec2 start = ImGui::GetCursorScreenPos();
	const bool is_clicked = ImGui::InvisibleButton("picture", ImVec2(size, size));
	const ImVec2 end(start.x + size, start.y + size);
	ImDrawList* const list = ImGui::GetWindowDrawList();
	list->AddRectFilled(start, end, IM_COL32(45, 40, 34, 255), size * 0.08f);
	if (icon != 0) list->AddImage(ImTextureID(icon), start, end);
	// the beginning of the name has to do
	else list->AddText(ImGui::GetFont(), size * 0.22f, ImVec2(start.x + size * 0.06f, start.y + size * 0.06f), text_color, prototype && !prototype->title.empty() ? prototype->title.c_str() : stack.prototype.c_str(), nullptr, size * 0.88f);
	list->AddRect(start, end, ImGui::IsItemHovered() ? IM_COL32(255, 200, 100, 255) : IM_COL32(110, 95, 75, 255), size * 0.08f);
	if (stack.amount > 1)
	{
		const std::string amount = std::to_string(stack.amount);
		const float font_size = size * 0.3f;
		const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(font_size, size, 0.0f, amount.c_str());
		const ImVec2 position(end.x - extent.x - size * 0.06f, end.y - extent.y - size * 0.03f);
		list->AddText(ImGui::GetFont(), font_size, ImVec2(position.x + 1.0f, position.y + 1.0f), IM_COL32(0, 0, 0, 255), amount.c_str());
		list->AddText(ImGui::GetFont(), font_size, position, text_color, amount.c_str());
	}
	return is_clicked;
}

std::optional<std::size_t> GameView::draw_items(const char* name, const std::vector<rpg::ItemStack>& stacks)
{
	ImGui::PushID(name);
	const float size = get_font_size() * 2.6f;
	const float gap = ImGui::GetStyle().ItemSpacing.x;
	const std::size_t columns = std::size_t(std::max((ImGui::GetContentRegionAvail().x + gap) / (size + gap), 1.0f));
	std::optional<std::size_t> clicked;
	for (std::size_t i = 0; i < stacks.size(); i++)
	{
		if (i % columns != 0) ImGui::SameLine();
		ImGui::PushID(int(i));
		if (draw_picture(stacks[i], size)) clicked = i;
		draw_tooltip(stacks[i]);
		ImGui::PopID();
	}
	ImGui::PopID();
	return clicked;
}

bool GameView::draw_item(const rpg::ItemStack& stack, const std::string& prefix)
{
	const world::ItemPrototype* const prototype = game->get_item_data().find(stack.prototype);
	const std::string title = prototype && !prototype->title.empty() ? prototype->title : stack.prototype;
	const float size = get_font_size() * 1.5f;
	const bool is_picture_clicked = draw_picture({.prototype = stack.prototype, .name = {}, .amount = 1}, size);
	draw_tooltip(stack);
	ImGui::SameLine();
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (size - ImGui::GetTextLineHeight()) / 2.0f);
	const bool is_name_clicked = ImGui::Selectable(std::format("{}{}{}", prefix, title, stack.amount > 1 ? std::format(" ({})", stack.amount) : "").c_str());
	draw_tooltip(stack);
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (size - ImGui::GetTextLineHeight()) / 2.0f - ImGui::GetStyle().ItemSpacing.y);
	return is_picture_clicked || is_name_clicked;
}

void GameView::draw_inventory()
{
	using Kind = game::PlayerInput::Command::Kind;
	const rpg::Hero& hero = game->get_hero(own_player);
	const world::ItemData& data = game->get_item_data();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(screen.x * 0.02f, screen.y * 0.12f));
	ImGui::SetNextWindowSize(ImVec2(screen.x * 0.38f, screen.y * 0.76f));
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
	ImGui::Begin("Inventory", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	set_font_size(get_font_size() * 0.75f);
	const ImVec4 title_color(1.0f, 0.8f, 0.4f, 1.0f);
	ImGui::TextColored(title_color, "Level %d", hero.level);
	ImGui::Text("Experience %lld of %lld", static_cast<long long>(hero.experience), static_cast<long long>(rpg::get_needed_experience(hero.level + 1)));
	ImGui::Text("Health %d, mana %d, gold %d", rpg::get_max_health(hero), rpg::get_max_mana(hero), hero.gold);
	const rpg::Range damage = rpg::get_damage(hero, data);
	const rpg::Armor armor = rpg::get_armor(hero, data);
	ImGui::Text("Damage %d-%d, armor %d", damage.min, damage.max, armor.melee);
	const std::array<std::pair<const char*, int>, 5> stats{{{"Vitality", hero.stats.vitality}, {"Strength", hero.stats.strength}, {"Dexterity", hero.stats.dexterity}, {"Intelligence", hero.stats.intelligence}, {"Spirit", hero.stats.spirit}}};
	const rpg::Stats current = rpg::get_stats(hero);
	const std::array<int, 5> current_stats{current.vitality, current.strength, current.dexterity, current.intelligence, current.spirit};
	if (hero.stat_points > 0) ImGui::TextColored(title_color, "%d points for your stats", hero.stat_points);
	for (std::size_t i = 0; i < stats.size(); i++)
	{
		if (current_stats[i] == stats[i].second) ImGui::Text("%s %d", stats[i].first, stats[i].second);
		else ImGui::Text("%s %d (%d now)", stats[i].first, stats[i].second, current_stats[i]);
		if (hero.stat_points <= 0) continue;
		ImGui::SameLine();
		ImGui::PushID(int(i));
		if (ImGui::SmallButton("+")) input.command = {.kind = Kind::RaiseStat, .number = uint32_t(i), .slot = {}};
		ImGui::PopID();
	}
	ImGui::Separator();
	ImGui::TextColored(title_color, "Worn (click to take off)");
	std::vector<std::string> slots;
	std::vector<rpg::ItemStack> worn;
	for (const auto& [slot, stack] : hero.inventory.get_worn())
	{
		slots.push_back(slot);
		worn.push_back(stack);
	}
	if (const std::optional<std::size_t> clicked = draw_items("worn", worn)) input.command = {.kind = Kind::TakeOff, .number = 0, .slot = slots[*clicked]};
	ImGui::Separator();
	ImGui::TextColored(title_color, "Bag (click to wear or use)");
	if (const std::optional<std::size_t> clicked = draw_items("bag", hero.inventory.get_bag())) input.command = {.kind = Kind::Wear, .number = uint32_t(*clicked), .slot = {}};
	ImGui::End();
	ImGui::PopStyleVar();
}

void GameView::draw_container()
{
	using Kind = game::PlayerInput::Command::Kind;
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(screen.x * 0.62f, screen.y * 0.3f));
	ImGui::SetNextWindowSize(ImVec2(screen.x * 0.35f, 0.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
	ImGui::Begin("Container", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	set_font_size(get_font_size() * 0.8f);
	const std::vector<rpg::ItemStack>& contents = *game->get_open_container();
	if (const std::optional<std::size_t> clicked = draw_items("contents", contents)) input.command = {.kind = Kind::Take, .number = uint32_t(*clicked), .slot = {}};
	if (ImGui::Button("Take all (R)")) input.command = {.kind = Kind::TakeAll, .number = 0, .slot = {}};
	ImGui::SameLine();
	if (ImGui::Button("Close (Esc)")) input.command = {.kind = Kind::CloseContainer, .number = 0, .slot = {}};
	ImGui::End();
	ImGui::PopStyleVar();
}
void GameView::draw_trade()
{
	using Kind = game::PlayerInput::Command::Kind;
	const game::Game::Trade trade = *game->get_trade();
	const rpg::Hero& hero = game->get_hero(own_player);
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const ImVec4 title_color(1.0f, 0.8f, 0.4f, 1.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
	const auto draw_side = [&](const char* id, float x, const std::string& title, const std::vector<rpg::ItemStack>& stacks, Kind kind)
	{
		ImGui::SetNextWindowPos(ImVec2(screen.x * x, screen.y * 0.1f));
		ImGui::SetNextWindowSize(ImVec2(screen.x * 0.44f, screen.y * 0.75f));
		ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
		set_font_size(get_font_size() * 0.75f);
		ImGui::TextColored(title_color, "%s", title.c_str());
		ImGui::BeginChild("goods", ImVec2(0.0f, 0.0f));
		set_font_size(get_font_size() * 0.75f);
		for (std::size_t i = 0; i < stacks.size(); i++)
		{
			const int price = kind == Kind::Buy ? game->get_buying_price(stacks[i]) : game->get_selling_price(stacks[i]);
			const bool is_possible = price > 0 && price <= (kind == Kind::Buy ? hero.gold : trade.gold);
			ImGui::PushID(int(i));
			ImGui::BeginDisabled(!is_possible);
			if (draw_item(stacks[i], price > 0 ? std::format("{:>6}  ", price) : "     -  ")) input.command = {.kind = kind, .number = uint32_t(i), .slot = {}};
			ImGui::EndDisabled();
			ImGui::PopID();
		}
		ImGui::EndChild();
		ImGui::End();
	};
	draw_side("Trader", 0.04f, std::format("{} has {} gold (click to buy)", trade.title, trade.gold), *trade.goods, Kind::Buy);
	draw_side("Own", 0.52f, std::format("You have {} gold (click to sell)", hero.gold), hero.inventory.get_bag(), Kind::Sell);
	ImGui::PopStyleVar();
	draw_text("Esc: end the trade", 0.95f, true, 0.8f);
}
} // namespace app
