#include "app/game_view.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>
#include <spdlog/spdlog.h>

#include "app/stage.hpp"
#include "formats/text.hpp"
#include "model/texture_cache.hpp"
#include "profile/profile.hpp"
#include "world/buildings.hpp"

namespace app
{
namespace
{

// the files of a hero, of both kinds
struct Body
{
	const char* character;
	// with the ending of the weapon
	const char* base_animations;
	std::array<const char*, 3> animations;
	const char* dragon;
	const char* dragon_animations;
};
constexpr Body male_body{"Win32/Characters/Templates/PlayerHumanMale.cat", "Win32/Characters/HumanMale/Player_M_Base_", {"Win32/Characters/HumanMale/Player_M_Base.kfm", "Win32/Characters/HumanMale/Human_M_Die.kfm", "Win32/Characters/HumanMale/Human_M_Swim.kfm"}, "Win32/Characters/Templates/Player_DragonMale.cat", "Win32/Characters/DragonMale/Player_Male_Dragon.kfm"};
constexpr Body female_body{"Win32/Characters/Templates/PlayerHumanFemale.cat", "Win32/Characters/HumanFemale/Player_F_Base_", {"Win32/Characters/HumanFemale/Player_F_Base.kfm", "Win32/Characters/HumanFemale/Human_F_Die.kfm", "Win32/Characters/HumanFemale/Human_F_Swim.kfm"}, "Win32/Characters/Templates/Player_DragonFemale.cat", "Win32/Characters/DragonFemale/Player_Female_Dragon.kfm"};

const Body& get_body(bool is_female)
{
	return is_female ? female_body : male_body;
}
constexpr const char* player_speaker = "Player";
// what the camera looks at, above the feet
constexpr float eye_height = 1.55f;
// a slow machine shows fewer pictures, but then the game runs slower as well instead of trying to catch up forever
constexpr float max_seconds_per_frame = 0.1f;
constexpr ImU32 text_color = IM_COL32(255, 240, 210, 255);
constexpr ImU32 shade_color = IM_COL32(0, 0, 0, 150);

// The texts have names such as [JUMP] for keys.
std::string insert_keys(const KeyBindings& bindings, std::string text)
{
	constexpr std::array<std::pair<std::string_view, KeyAction>, 12> keys{{{"[PLAYER_FORWARD]", KeyAction::Forward}, {"[PLAYER_BACKWARDS]", KeyAction::Backward}, {"[PLAYER_STRAFE_LEFT]", KeyAction::Left}, {"[PLAYER_STRAFE_RIGHT]", KeyAction::Right}, {"[JUMP]", KeyAction::Jump}, {"[INTERACT_ITEM]", KeyAction::Interact},
		{"[QUESTLOG_TOGGLE]", KeyAction::Quests}, {"[INVENTORY_TOGGLE]", KeyAction::Inventory}, {"[SKILLTREE_TOGGLE]", KeyAction::Skills}, {"[ATTACK]", KeyAction::Attack}, {"[PC_HUD_BOTTOM_0]", KeyAction::Skill1}, {"[PC_HUD_BOTTOM_7]", KeyAction::Skill8}}};
	for (const auto& [name, action] : keys)
	{
		const std::string key = bindings.get_name(action);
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

GameView::GameView(const formats::GameFiles& files, LevelScene& scene, render::Renderer& renderer, MenuContext& context, const Start& start) : files(files), scene(scene), renderer(renderer), library(files, scene.get_catalog(), scene.get_textures()), characters(library, renderer), gestures(files, library), effects(files, scene.get_catalog(), scene.get_textures(), renderer), lighting_name(start.lighting_name), context(context), sounds(files, context.sounds), menu(context), video_directory(start.video_directory), video(renderer, start.has_sound), skill_video(renderer, start.has_sound), episode(start.episode)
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
	if (start.place)
	{
		first_level = start.place;
		has_cheated = true;
	}
	if (start.direction) first_pitch = glm::radians((*start.direction)[1]);
	if (start.joined) episode = start.joined->snapshot.save.episode;
	begin_game();
	if (start.joined)
	{
		shared = std::move(start.joined->shared);
		guest_save = std::move(start.joined->own_save);
		guest_save->episode = guest_save->is_only_hero ? episode : guest_save->episode;
		chooses_own_look = start.joined->is_new_hero;
		load_snapshot(std::move(start.joined->snapshot));
		go_on_from_snapshot();
	}
	else if (!start.save.empty()) load_game(start.save);
	if (start.is_open) open_to_others(start.is_only_here);
}

void GameView::begin_game()
{
	// the new hero may wear something else in the same level
	for (ShownPlayer& player : players) player.outfit_version = ~uint64_t(0);
	sounds.clear();
	const profile::Scope scope("start: new game");
	game = std::make_unique<game::Game>(files, game::Game::Setup{.episode = episode, .seed = std::random_device()(), .get_animation_times = [this](const std::string& model_file) { return characters.get_animation_times(model_file); }, .get_player_animation_times = [this](bool is_female, const std::string& weapon) { return std::make_shared<const sim::AnimationTimes>(sim::read_animation_times(library.load_set(get_player_animation_files(is_female, weapon))->get_animations())); }, .has_interface = true, .cache_directory = context.saves.is_usable() ? context.settings_path.parent_path() / "cache" : std::filesystem::path()});
	game->start(first_level);
}

std::string GameView::describe() const
{
	if (!game) return "begins";
	std::string text = game->get_episode() == world::Episode::EgoDraconis ? "Ego Draconis" : "Flames of Vengeance";
	const sim::Simulation* const simulation = game->get_simulation();
	if (simulation && own_player < simulation->get_player_count())
	{
		const sim::PlayerState& state = simulation->get_player(own_player);
		text += std::format(", {} at {:.1f},{:.1f},{:.1f}", scene.get_level().name, state.position.x, state.position.y, state.position.z);
		if (state.is_dragon) text += " as a dragon";
	}
	if (const std::optional<game::LevelRequest>& request = game->get_level_request()) text += ", goes to " + request->level_directory;
	if (game->get_dialog()) text += ", in the dialog " + game->get_dialog()->get_dialog().name;
	if (game->is_cutscene()) text += ", in a scene";
	if (shared) text += std::format(", {} of {} players", shared->is_host() ? "host" : "guest", game->get_player_count());
	if (has_cheated) text += ", with cheats";
	return text + std::format(", tick {}", game->get_tick_count());
}

std::vector<std::byte> GameView::write_for_report()
{
	if (!game || !game->get_simulation() || game->get_level_request()) return {};
	try
	{
		return game::write_save(game->save());
	}
	catch (const std::exception& e)
	{
		spdlog::warn("The game can't be added to the report: {}", e.what());
		return {};
	}
}

bool GameView::save_before_end()
{
	if (!context.saves.is_usable() || !game || !game->get_simulation()) return false;
	if (guest_save)
	{
		save_guest();
		return true;
	}
	if (!game->can_save()) return false;
	try
	{
		context.saves.write(context.saves.find_automatic_path(), game::write_save(game->save()));
		return true;
	}
	catch (const std::exception& e)
	{
		spdlog::error("{}", e.what());
		return false;
	}
}

void GameView::save_game(const std::filesystem::path& path, const char* notice)
{
	if (!context.saves.is_usable()) return;
	if (guest_save)
	{
		save_guest();
		game->show_notice("Your hero is saved. The host saves the game.");
		return;
	}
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
	if (guest_save) return game->show_notice("Only the host can load a game.");
	try
	{
		game::SaveData data = game::read_save(read_file(path));
		if (data.is_only_hero)
		{
			// it begins its own story now
			if (shared) return game->show_notice("This is only a hero, without a story.");
			episode = data.episode;
			first_level.reset();
			begin_game();
			game->set_hero(std::move(data.heroes.front()));
			return;
		}
		if (shared && data.episode != game->get_episode()) return game->show_notice("That is another story. The others would have to join again.");
		if (data.episode != game->get_episode())
		{
			episode = data.episode;
			first_level.reset();
			begin_game();
		}
		if (shared)
		{
			shared->restart(*game, std::move(data));
			go_on_from_snapshot();
		}
		else game->load(std::move(data));
		// a usual game again
		game->get_cheats() = {};
		has_cheated = false;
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
		case Kind::Leave:
			save_guest();
			wants_to_leave = true;
			break;
		case Kind::Open: open_to_others(false); break;
		case Kind::Close: close_to_others(); break;
		case Kind::Remove:
			if (shared) shared->remove_guest(action.guest.first, action.guest.second);
			break;
		// these are only in the main menu
		case Kind::None:
		case Kind::Begin:
		case Kind::Quit:
		case Kind::Join:
		case Kind::InstallUpdate: break;
	}
}

void GameView::perform(const CheatWindow::Requests& requests)
{
	if (requests.lighting && *requests.lighting < scene.get_lighting_names().size()) scene.load_lighting(*requests.lighting);
	if (!requests.travel) return;
	has_cheated = true;
	if (requests.travel->episode != game->get_episode())
	{
		// another story begins, but with the same hero
		rpg::Hero hero = game->get_hero(own_player);
		const game::Cheats cheats = game->get_cheats();
		episode = requests.travel->episode;
		first_level = requests.travel->place;
		begin_game();
		game->set_hero(std::move(hero));
		game->get_cheats() = cheats;
	}
	else game->travel(requests.travel->place);
	video.stop();
	shows_menu = false;
	window = Window::None;
	dead_seconds = 0.0f;
}

void GameView::end_video()
{
	// the host ends it for everybody
	if (shared) has_seen_video = true;
	else game->end_video();
}

bool GameView::play_video(float seconds)
{
	if (video.is_playing())
	{
		if (context.keys.was_pressed(KeyAction::Menu) || context.keys.was_pressed(KeyAction::Continue)) video.stop();
		else video.update(seconds);
		if (!video.is_playing()) end_video();
		return true;
	}
	const std::string* const wanted = game->get_video();
	if (!wanted) return has_seen_video = false;
	if (has_seen_video) return true;
	std::string name = formats::normalize_path(*wanted);
	// some names begin with the directory
	if (name.starts_with("video/")) name.erase(0, 6);
	if (std::error_code error; !std::filesystem::exists(video_directory / name, error) || !video.begin(video_directory / name)) end_video();
	return true;
}

std::vector<std::string> GameView::get_player_animation_files(bool is_female, const std::string& weapon)
{
	std::string name = weapon;
	std::ranges::transform(name, name.begin(), [](unsigned char letter) { return char(std::toupper(letter)); });
	const Body& body = get_body(is_female);
	return {std::format("{}{}.kfm", body.base_animations, name), body.animations[0], body.animations[1], body.animations[2]};
}

void GameView::dress_player(std::size_t player)
{
	ShownPlayer& shown = players[player];
	shown.holds_weapons = game->get_simulation() && game->get_simulation()->is_fighting(player);
	const std::string weapon = game->get_weapon_name(player);
	shown.weapon_ending = "_" + weapon;
	const bool is_female = game->get_hero(player).is_female;
	const Body& body = get_body(is_female);
	const std::shared_ptr<const model::CharacterModel> source = game->is_dragon(player) ? library.load(body.dragon, {body.dragon_animations}, game->get_outfit(player, false)) : library.load(body.character, get_player_animation_files(is_female, weapon), game->get_outfit(player, shown.holds_weapons));
	const auto [renderer_model, is_new] = player_models.try_emplace(source.get());
	if (is_new) renderer_model->second = renderer.add_model(source->model);
	shown.view.emplace(source, renderer_model->second);
	shown.outfit_version = game->get_outfit_version(player);
}

void GameView::remember_players()
{
	players.resize(game->get_player_count());
	for (std::size_t i = 0; i < players.size(); i++) players[i].last_state = game->get_simulation()->get_player(i);
}

void GameView::update_players(float seconds)
{
	const float part = remaining_seconds / sim::seconds_per_tick;
	const game::DialogPlayer* const dialog = game->get_dialog();
	for (std::size_t i = 0; i < players.size(); i++)
	{
		ShownPlayer& shown = players[i];
		if (!shown.view || shown.outfit_version != game->get_outfit_version(i) || shown.holds_weapons != game->get_simulation()->is_fighting(i)) dress_player(i);
		sim::PlayerState state = game->get_simulation()->get_player(i);
		// further than that in a tick, it was moved by the story
		constexpr float max_step = 2.0f;
		const sim::PlayerState& last = shown.last_state;
		shown.position = glm::distance(last.position, state.position) < max_step ? glm::mix(last.position, state.position, part) : state.position;
		shown.yaw = last.yaw + std::remainder(state.yaw - last.yaw, 2.0f * std::acos(-1.0f)) * part;
		if (shared && !shared->is_host() && i == own_player)
		{
			if (std::optional<sim::PlayerState> ahead = predict(seconds)) state = std::move(*ahead);
			shown.position += lead;
			shown.yaw += yaw_lead;
		}
		const float speed = glm::length(glm::vec2(state.velocity));
		const auto get_part = [&](glm::vec2 direction) { return speed > 0.1f ? glm::dot(glm::vec2(state.velocity), direction) / speed : 0.0f; };
		// only one of them talks, the others listen
		const bool talks = dialog && i == game->get_talker();
		CharacterView::Motion motion{.speed = speed, .is_on_ground = state.is_on_ground, .swims = state.is_swimming, .is_dragon = state.is_dragon, .forwards = get_part(glm::vec2(std::sin(state.yaw), std::cos(state.yaw))), .sideways = get_part(glm::vec2(std::cos(state.yaw), -std::sin(state.yaw))), .air_seconds = state.air_seconds, .vertical_speed = state.velocity.z, .animation = talks ? dialog->find_animation(player_speaker) : state.animation, .animation_start = talks ? 0 : state.animation_tick, .ending = shown.holds_weapons && !dialog ? shown.weapon_ending : std::string(), .is_dead = state.is_dead};
		if (talks) gestures.get_player_talk().add_to(*shown.view, motion);
		shown.view->update(motion, seconds);
	}
	shown_position = players[own_player].position;
	shown_yaw = players[own_player].yaw;
}

void GameView::change_level()
{
	const profile::Scope scope("load: all");
	const std::string directory = game->get_level_request()->level_directory;
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	// some doors lead to another place in the same level
	const bool is_new = players.empty() || !players.front().view || formats::to_lower(directory) != formats::to_lower(scene.get_level().name);
	// it refers to the collision of the last level
	predictor.reset();
	characters.clear();
	if (is_new)
	{
		scene.read(game->get_episode(), directory);
		story_lighting.clear();
		lamp_version.reset();
		players.clear();
		player_models.clear();
		effects.clear();
	}
	else effects.stop_all();
	hit_numbers.clear();
	last_enemy.reset();
	carried_effects.clear();
	{
		const profile::Scope part("load: characters");
		characters.prepare(scene.get_level().characters, false);
	}
	{
		const profile::Scope part("load: game");
		game->enter(scene.get_level());
	}
	// the ways through the level are still prepared meanwhile
	const sim::Characters& all = *game->get_simulation()->get_characters();
	std::vector<world::Character> sources;
	for (std::size_t i = 0; i < all.get_count(); i++) sources.push_back(all.get_source(i));
	{
		const profile::Scope part("load: characters");
		characters.prepare(sources, true);
	}
	if (is_new)
	{
		const profile::Scope part("load: show");
		scene.show(lighting_name);
		players.resize(game->get_player_count());
		for (std::size_t i = 0; i < players.size(); i++) dress_player(i);
	}
	{
		const profile::Scope part("load: show characters");
		characters.remember(all);
	}
	{
		const profile::Scope part("load: sounds");
		sounds.enter(*game, scene.get_level());
	}
	spdlog::info("Loaded {} in {:.1f} s", directory, std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count());
	remember_players();
	const sim::PlayerState& own_state = players[own_player].last_state;
	shown_position = own_state.position;
	shown_yaw = own_state.yaw;
	remaining_seconds = 0.0f;
	if (!std::exchange(keeps_camera, false) || is_new)
	{
		camera_yaw = own_state.yaw;
		camera_pitch = std::exchange(first_pitch, std::nullopt).value_or(-0.15f);
		camera_distance = wanted_distance;
	}
	if (shared) shared->set_entered(*game);
	if (is_new) save_guest();
	scene.adapt_exposure(shown_position, {});
	// what isn't there has to vanish
	visibility_version = game->get_visibility_version() - 1;
}

bool GameView::has_choices() const
{
	if (find_chooser()) return false;
	// several rewards are chosen with the mouse
	if (const std::optional<game::Message>& message = game->get_message(own_player)) return !message->reward || message->reward->left <= 1;
	return game->get_dialog() && !game->get_dialog()->get_choices().empty();
}

void GameView::read_input(const vkte::EventHandler& event_handler)
{
	constexpr float radians_per_pixel = 0.0028f;
	constexpr float min_pitch = -1.3f;
	constexpr float max_pitch = 0.9f;
	const KeyBindings& keys = context.keys;
	if (chat)
	{
		if (keys.was_pressed(KeyAction::Menu)) chat.reset();
		input.movement = {.walks = walks};
		return;
	}
	if (shared && keys.was_pressed(KeyAction::Chat))
	{
		chat.emplace();
		return;
	}
	// closes what is open first
	if (keys.was_pressed(KeyAction::Menu))
	{
		if (context.cheats.is_open()) context.cheats.set_open(false);
		else if (picked_slot) picked_slot.reset();
		else if (game->get_workshop(own_player)) input.command = {.kind = game::PlayerInput::Command::Kind::CloseWorkshop, .number = 0, .slot = {}};
		else if (game->get_trade(own_player)) input.command = {.kind = game::PlayerInput::Command::Kind::CloseTrade, .number = 0, .slot = {}};
		else if (game->get_open_container(own_player)) input.command = {.kind = game::PlayerInput::Command::Kind::CloseContainer, .number = 0, .slot = {}};
		else if (book) book.reset();
		else if (game->get_open_shrine(own_player)) input.command = {.kind = game::PlayerInput::Command::Kind::CloseShrine, .number = 0, .slot = {}};
		else if (window != Window::None) open_window(Window::None);
		else return open_menu(MenuScreen::Page::Pause);
	}
	if (keys.was_pressed(KeyAction::QuickSave)) save_game(context.saves.get_quick_path(), "Saved");
	if (keys.was_pressed(KeyAction::Health)) input.command = {.kind = game::PlayerInput::Command::Kind::RestoreHealth, .number = 0, .slot = {}};
	if (keys.was_pressed(KeyAction::Mana)) input.command = {.kind = game::PlayerInput::Command::Kind::RestoreMana, .number = 0, .slot = {}};
	const bool is_free = !game->get_dialog() && !game->get_message(own_player) && !game->get_trade(own_player) && !game->get_workshop(own_player) && !game->is_cutscene();
	for (const auto& [key, wanted] : {std::pair(KeyAction::Inventory, Window::Inventory), std::pair(KeyAction::Skills, Window::Skills), std::pair(KeyAction::Map, Window::Map), std::pair(KeyAction::Quests, Window::Quests)})
	{
		if (!keys.was_pressed(key) || !is_free) continue;
		if (wanted == Window::Skills) shows_dragon_skills = game->is_dragon(own_player);
		if (wanted == Window::Inventory) shows_dragon_items = game->is_dragon(own_player);
		open_window(window == wanted ? Window::None : wanted);
	}
	if (!is_free) window = Window::None;
	if (window != Window::Skills && window != Window::Inventory)
	{
		picked_slot.reset();
		dragged.clear();
	}
	if (window != Window::Inventory) book.reset();
	if (keys.was_pressed(KeyAction::Dragon)) input.command = {.kind = game::PlayerInput::Command::Kind::ChangeForm, .number = 0, .slot = {}};
	if (game->get_departure() && keys.was_pressed(KeyAction::Agree)) input.command = {.kind = game::PlayerInput::Command::Kind::Agree, .number = 0, .slot = {}};
	if (game->get_departure() && keys.was_pressed(KeyAction::Decline)) input.command = {.kind = game::PlayerInput::Command::Kind::Decline, .number = 0, .slot = {}};
	if (keys.was_pressed(KeyAction::SwitchWeapons)) input.command = {.kind = game::PlayerInput::Command::Kind::SwitchWeapons, .number = 0, .slot = {}};
	if (keys.was_pressed(KeyAction::Creature)) input.command = {.kind = game::PlayerInput::Command::Kind::CallCreature, .number = 0, .slot = {}};
	if (keys.was_pressed(KeyAction::TakeAll) && game->get_open_container(own_player)) input.command = {.kind = game::PlayerInput::Command::Kind::TakeAll, .number = 0, .slot = {}};
	if (keys.was_pressed(KeyAction::Walk)) walks = !walks;
	if (captures_mouse())
	{
		const vkte::MouseVector motion = event_handler.get_mouse_motion();
		const float speed = radians_per_pixel * context.settings.mouse_speed;
		camera_yaw += motion.x * speed;
		camera_pitch = std::clamp(camera_pitch - motion.y * speed * (context.settings.inverts_mouse ? -1.0f : 1.0f), min_pitch, max_pitch);
	}
	wanted_distance = std::clamp(wanted_distance - event_handler.get_mouse_wheel_motion().y * 0.5f, 1.5f, 9.0f);
	const auto get_direction = [&](KeyAction forwards, KeyAction backwards) { return float(keys.is_down(forwards)) - float(keys.is_down(backwards)); };
	const float right = get_direction(KeyAction::Right, KeyAction::Left);
	const float forward = get_direction(KeyAction::Forward, KeyAction::Backward);
	input.movement.direction = glm::vec2(std::cos(camera_yaw), -std::sin(camera_yaw)) * right + glm::vec2(std::sin(camera_yaw), std::cos(camera_yaw)) * forward;
	input.movement.walks = walks;
	input.movement.climb = get_direction(KeyAction::Jump, KeyAction::Descend);
	if (captures_mouse())
	{
		input.movement.attacks = input.movement.attacks || keys.is_down(KeyAction::Attack);
		// what is in the middle of the picture, as seen from the shoulder
		const float far_away = game->is_dragon(own_player) ? 200.0f : 60.0f;
		const float shoulder_height = game->is_dragon(own_player) ? 2.2f : 1.35f;
		const glm::vec3 view(std::cos(camera_pitch) * std::sin(camera_yaw), std::cos(camera_pitch) * std::cos(camera_yaw), std::sin(camera_pitch));
		const glm::vec3 start = camera.position + view * camera_distance;
		const float distance = game->get_collision()->cast_ray(start, view, far_away).value_or(far_away);
		input.movement.aim = start + view * distance - (shown_position + glm::vec3(0.0f, 0.0f, shoulder_height));
		last_aim = input.movement.aim;
	}
	// these last until the next tick
	input.movement.jumps = input.movement.jumps || keys.was_pressed(KeyAction::Jump);
	input.interacts = input.interacts || keys.was_pressed(KeyAction::Interact);
	input.skips = input.skips || keys.was_pressed(KeyAction::Continue) || event_handler.was_key_pressed(vkte::Key::MouseLeft);
	for (std::size_t i = 0; i < skill_key_count; i++)
	{
		if (!keys.was_pressed(KeyAction(std::size_t(KeyAction::Skill1) + i))) continue;
		// in these windows, it puts something there
		if (has_choices()) input.choice = uint32_t(i);
		else if (window != Window::Skills && window != Window::Inventory) input.skill = uint32_t(i);
	}
}

void GameView::update(const vkte::EventHandler& event_handler, float seconds)
{
	// first, one sees what happens
	constexpr float end_delay = 2.0f;
	update_shared(seconds);
	act(std::exchange(menu_action, {}));
	perform(std::exchange(cheat_requests, {}));
	// everybody would have to cheat in the same tick
	if (shared) context.cheats.set_open(false);
	else if (context.keys.was_pressed(KeyAction::Cheats))
	{
		context.cheats.set_open(!context.cheats.is_open());
		if (context.cheats.is_open()) window = Window::None;
	}
	has_cheated = has_cheated || context.cheats.is_open();
	if (context.keys.was_pressed(KeyAction::Fullscreen))
	{
		context.settings.is_fullscreen = !context.settings.is_fullscreen;
		set_fullscreen(context.settings.is_fullscreen);
		context.save_settings();
	}
	if (context.keys.was_pressed(KeyAction::QuickLoad))
	{
		if (const std::vector<std::filesystem::path> all = context.saves.find_all(); !all.empty()) load_game(all.front());
	}
	const bool shows_video = !wants_to_leave && play_video(seconds);
	context.sounds.set_paused(shows_video);
	if (shared && shows_video && !wants_to_leave && !game->get_level_request())
	{
		input = {.ends_video = has_seen_video && shared->is_host()};
		tick_shared(std::min(seconds, max_seconds_per_frame));
	}
	if (wants_to_leave || shows_video) return;
	if (is_loading())
	{
		const bool is_same_level = !players.empty() && formats::to_lower(game->get_level_request()->level_directory) == formats::to_lower(scene.get_level().name);
		if (!std::exchange(has_announced_loading, true) && !(shared && is_same_level)) return;
		change_level();
		has_announced_loading = false;
		// the time that it took doesn't count
		seconds = 0.0f;
	}
	if (game->get_creation() && !creation && !has_chosen_look && own_player == 0) begin_creation();
	// a game has been loaded instead
	if (!game->get_creation() && !chooses_own_look)
	{
		creation.reset();
		has_chosen_look = false;
	}
	if (shows_menu)
	{
		menu.update();
		input.movement = {.walks = walks};
	}
	else if (!creation) read_input(event_handler);
	play_skill_video(seconds);
	seconds = std::min(seconds, max_seconds_per_frame);
	dead_seconds = game->is_everybody_dead() ? dead_seconds + seconds : 0.0f;
	if (dead_seconds > end_delay && !shows_menu && !guest_save) open_menu(MenuScreen::Page::End);
	if (shared) tick_shared(seconds);
	else if (!shows_menu && !creation) remaining_seconds += seconds;
	while (!shared && remaining_seconds >= sim::seconds_per_tick && !game->get_level_request() && !game->get_video() && !game->get_creation())
	{
		advance(std::span(&input, 1));
		forget_input();
		remaining_seconds -= sim::seconds_per_tick;
	}
	for (const std::string& problem : game->take_problems()) spdlog::warn("{}", problem);
	// the picture stays as it is until the next frame
	if (game->get_level_request() || players.size() != game->get_player_count()) return;
	if (!guest_save && context.saves.is_usable() && game->take_autosave_request() && !has_cheated) save_game(context.saves.find_automatic_path(), "Saved automatically");
	if (visibility_version != game->get_visibility_version())
	{
		scene.filter([this](const std::string& name) { return game->is_scenery_visible(name); }, [this](const world::Item& item) { return game->is_item_visible(item) ? std::optional(game->get_item_transform(item)) : std::nullopt; });
		visibility_version = game->get_visibility_version();
	}
	const float part = remaining_seconds / sim::seconds_per_tick;
	gestures.update(*game);
	update_players(seconds);

	const bool is_dialog_camera = place_story_camera() || ((window == Window::Inventory || creation) && place_inventory_camera());
	if (!is_dialog_camera) place_camera(seconds);
	sounds.update(*game, is_dialog_camera ? camera.position : shown_position + glm::vec3(0.0f, 0.0f, eye_height), glm::vec3(std::cos(camera.yaw), -std::sin(camera.yaw), 0.0f));
	scene.get_environment().seconds += seconds;
	if (story_lighting != game->get_lighting())
	{
		story_lighting = game->get_lighting();
		const std::vector<std::string>& names = scene.get_lighting_names();
		const auto found = std::ranges::find_if(names, [&](const std::string& name) { return formats::to_lower(name) == formats::to_lower(story_lighting); });
		const std::size_t index = std::size_t(found - names.begin());
		// whoever starts the program with a light wants to see that one
		if (lighting_name.empty() && found != names.end() && index != scene.get_current_lighting()) scene.load_lighting(index);
		lamp_version.reset();
	}
	if (lamp_version != game->get_lamp_version())
	{
		lamp_version = game->get_lamp_version();
		scene.switch_lamps([this](const std::string& name) { return game->is_lamp_on(name); });
	}
	if (const float shaking = game->get_shaking(); shaking > 0.0f)
	{
		constexpr float strength = 0.012f;
		const float time = float(game->get_tick_count()) * sim::seconds_per_tick;
		camera.yaw += std::sin(time * 61.0f) * shaking * strength;
		camera.pitch += std::sin(time * 47.0f) * shaking * strength;
	}
	scene.adapt_exposure(is_dialog_camera ? camera.position : shown_position, seconds);
	load_icons();
	target = game->get_trade(own_player) || game->get_workshop(own_player) || game->get_message(own_player) || game->get_open_container(own_player) || game->get_open_shrine(own_player) ? std::nullopt : game->find_target(own_player);
	const auto get_index = [&](game::Target::Kind kind) { return target && target->kind == kind ? std::optional(target->index) : std::nullopt; };
	std::vector<render::ModelInstance>& all = [&]() -> std::vector<render::ModelInstance>&
	{
		const profile::Scope scope("update: instances");
		return scene.collect_instances(camera.position, get_index(game::Target::Kind::Item));
	}();
	// one would look into the body
	constexpr float min_distance = 0.8f;
	if (is_dialog_camera ? !hides_player : camera_distance > min_distance) all.push_back(players[own_player].view->get_instance(shown_position, shown_yaw));
	for (std::size_t i = 0; i < players.size(); i++)
	{
		// nobody stands in the way while a new hero is looked at
		if (i != own_player && !creation) all.push_back(players[i].view->get_instance(players[i].position, players[i].yaw));
	}
	move_items();
	{
		const profile::Scope scope("update: particles");
		scene.update_particles(camera.position, shows_menu && !shared ? 0.0f : seconds);
	}
	{
		const profile::Scope scope("update: characters");
		characters.update(*game->get_simulation()->get_characters(), part, seconds, camera.position, game->is_dragon(own_player) && !game->get_dialog() && !game->get_camera_shot() && !game->is_cutscene(), gestures.get_talks());
	}
	focus = shows_menu ? std::nullopt : game->find_focus(own_player, last_aim);
	characters.add_instances(all, focus ? focus : get_index(game::Target::Kind::Character));
	std::vector<GameSounds::Player> heard;
	for (ShownPlayer& player : players) heard.push_back({.cues = player.view->take_cues(), .position = player.position});
	sounds.update_characters(*game, characters, heard, own_player);
	{
		const profile::Scope scope("update: effects");
		update_effects(shows_menu && !shared ? 0.0f : seconds);
	}
	effects.add_instances(all);
	particles.assign(scene.get_particles().begin(), scene.get_particles().end());
	effects.add_batches(particles);
	const profile::Scope scope("update: copy instances");
	instances = all;
}

void GameView::move_items()
{
	const std::vector<world::Item>& items = scene.get_level().items;
	const sim::Characters& all = *game->get_simulation()->get_characters();
	for (std::size_t i = 0; i < items.size(); i++)
	{
		const std::optional<std::size_t>& model = scene.get_level().item_models[i];
		if (!model) continue;
		if (scene.get_level().model_animations.contains(*model))
		{
			if (const std::optional<game::Game::ItemMotion> motion = game->find_motion(i)) scene.animate_item(i, motion->name, motion->seconds);
		}
		if (game->has_moving_items()) scene.move_item(i, game->get_item_transform(items[i]));
		if (items[i].type != world::building_type || !items[i].id.starts_with(world::building_start)) continue;
		const std::optional<std::size_t> building = all.find_index(items[i].id);
		if (!building || all.get_source(*building).building->turn_speed <= 0.0f) continue;
		const glm::vec3 rest = all.get_source(*building).direction;
		// angles of the game grow to the right
		scene.turn_weapon(i, std::atan2(rest.x, rest.y) - all.get_state(*building).yaw, all.get_state(*building).pitch);
	}
}

void GameView::update_effects(float seconds)
{
	const auto to_beam = [](glm::vec3 start, glm::vec3 end)
	{
		// the model is this long, along the first axis
		constexpr float usual_length = 15.0f;
		const glm::vec3 way = end - start;
		const float turn = std::atan2(way.y, way.x);
		const float pitch = std::atan2(way.z, glm::length(glm::vec2(way)));
		const glm::mat4 place = glm::rotate(glm::rotate(glm::translate(glm::mat4(1.0f), start), turn, glm::vec3(0.0f, 0.0f, 1.0f)), -pitch, glm::vec3(0.0f, 1.0f, 0.0f));
		return glm::scale(place, glm::vec3(glm::length(way) / usual_length, 1.0f, 1.0f));
	};
	const auto to_transform = [](glm::vec3 position, float yaw) { return glm::rotate(glm::translate(glm::mat4(1.0f), position), -yaw, glm::vec3(0.0f, 0.0f, 1.0f)); };
	// The effects for characters were made for somebody who looks backwards.
	const auto to_character = [&](glm::vec3 position, float yaw) { return to_transform(position, yaw + std::acos(-1.0f)); };
	const auto find_transform = [&](const game::Effect& effect) -> std::optional<glm::mat4>
	{
		// between two ticks, as everybody else
		if (const std::optional<std::size_t> player = effect.carrier == game::Effect::Carrier::Character ? game::Game::find_player(effect.object) : std::nullopt; player && *player < players.size())
		{
			return to_character(players[*player].position + glm::vec3(0.0f, 0.0f, effect.height), players[*player].yaw);
		}
		const std::optional<game::Game::EffectPlace> place = game->find_place(effect);
		if (!place) return std::nullopt;
		return effect.carrier == game::Effect::Carrier::Character ? to_character(place->position, place->yaw) : to_transform(place->position, place->yaw);
	};
	std::vector<GameSounds::ShownEffect> shown;
	// also with what is heard of it
	const auto show = [&](std::string key, const std::string& name, const glm::mat4& transform)
	{
		effects.show(key, name, transform);
		shown.push_back({.key = std::move(key), .name = name, .position = glm::vec3(transform[3])});
	};
	effects.set_original(context.cheats.shows_original_effects());
	for (game::Effect& effect : game->take_effects())
	{
		if (effect.end)
		{
			constexpr float beam_seconds = 0.7f;
			effects.begin(effect.name, to_beam(effect.position, *effect.end), beam_seconds);
			continue;
		}
		const std::optional<glm::mat4> transform = find_transform(effect);
		if (effect.ground && transform)
		{
			effects.burst(effect.name, *transform, *effect.ground);
			continue;
		}
		if (transform) sounds.begin_effect(effect.name, glm::vec3((*transform)[3]));
		const uint64_t number = transform ? effects.begin(effect.name, *transform) : 0;
		if (number != 0 && effect.carrier == game::Effect::Carrier::Character) carried_effects.emplace_back(number, std::move(effect));
	}
	std::erase_if(carried_effects, [&](const auto& carried)
	{
		const std::optional<glm::mat4> transform = find_transform(carried.second);
		return !transform || !effects.move(carried.first, *transform);
	});
	for (const game::LastingEffect& lasting : game->get_lasting_effects())
	{
		if (const std::optional<glm::mat4> transform = find_transform(lasting.effect)) show(std::format("story {} {} {}", int(lasting.effect.carrier), lasting.effect.object, lasting.effect.name), lasting.effect.name, *transform);
	}
	const sim::Characters& all = *game->get_simulation()->get_characters();
	const float ahead = remaining_seconds - sim::seconds_per_tick;
	for (const sim::Projectile& projectile : all.get_projectiles())
	{
		const float yaw = std::atan2(projectile.velocity.x, projectile.velocity.y);
		const float pitch = std::atan2(projectile.velocity.z, glm::length(glm::vec2(projectile.velocity)));
		show(std::format("projectile {}", projectile.number), projectile.impact.flight_look, glm::rotate(to_transform(projectile.position + projectile.velocity * ahead, yaw), pitch, glm::vec3(1.0f, 0.0f, 0.0f)));
	}
	for (const game::Game::Loot& loot : game->list_loot(own_player))
	{
		constexpr float max_distance = 50.0f;
		constexpr float floating_height = 0.5f;
		// not between the character and its picture in the inventory
		if (window != Window::Inventory && glm::distance(loot.position, shown_position) < max_distance) effects.show("loot " + loot.id, "Win32/Items/IT_Loot/IT_Loot_Bag_A.item", to_transform(loot.position + glm::vec3(0.0f, 0.0f, floating_height), 0.0f));
	}
	for (const game::Game::Waypoint& waypoint : game->list_waypoints())
	{
		constexpr float max_distance = 600.0f;
		if (glm::distance(waypoint.position, shown_position) > max_distance) continue;
		const float yaw = std::atan2(waypoint.direction.x, waypoint.direction.y);
		const float pitch = std::asin(std::clamp(waypoint.direction.z, -1.0f, 1.0f));
		// The arrows stand upright. They lean forwards, but not so far that they can't be seen from behind anymore.
		constexpr float lean = 0.9f;
		effects.show(std::format("waypoint {:.0f} {:.0f} {:.0f}", waypoint.position.x, waypoint.position.y, waypoint.position.z), std::format("Win32/Scenery/Scenery/P_Gameplay/{}.item", waypoint.scenery), glm::rotate(to_transform(waypoint.position, yaw), pitch - lean, glm::vec3(1.0f, 0.0f, 0.0f)));
	}
	for (const sim::Zone& zone : all.get_zones()) show(std::format("zone {}", zone.number), "Firewall", to_transform(zone.position, 0.0f));
	for (std::size_t i = 0; i < all.get_count(); i++)
	{
		const sim::CharacterState& state = all.get_state(i);
		for (const std::string& look : state.is_dead || !state.is_on_stage ? std::vector<std::string>() : all.get_looks(i)) show(std::format("condition {} {}", i, look), look + "_Active", to_character(state.position, state.yaw));
	}
	for (std::size_t i = 0; i < players.size(); i++)
	{
		const std::vector<rpg::ActiveEffect>& active = game->get_hero(i).effects;
		const glm::mat4 place = to_character(players[i].position, players[i].yaw);
		if (std::ranges::contains(active, "healing", &rpg::ActiveEffect::type)) show(std::format("healing {}", i), "Healing_Active", place);
		if (std::ranges::contains(active, "hiding", &rpg::ActiveEffect::type)) show(std::format("hiding {}", i), "Invisibility_Active", place);
		for (const std::string& look : game->get_burn_looks(i)) show(std::format("burn {} {}", i, look), look + "_Active", place);
	}
	sounds.update_effects(shown);
	effects.update(camera.position, seconds);
	collect_lamps();
	update_tint(seconds);
	update_hits(seconds);
}

void GameView::collect_lamps()
{
	lamps.assign(scene.get_lamps().begin(), scene.get_lamps().end());
	for (const game::Game::Light& light : game->list_lights()) lamps.push_back({.position = light.position, .color = light.color, .inner_radius = light.inner_radius, .outer_radius = light.outer_radius});
	effects.add_lamps(lamps, 1.0f / scene.get_environment().exposure);
	scene.get_environment().lamps = lamps;
}

void GameView::update_tint(float seconds)
{
	// how fast a flash is over
	constexpr float fade_speed = 2.2f;
	constexpr float strength_of_blow = 3.0f;
	constexpr float low_health = 0.25f;
	constexpr float pulse = 5.0f;
	const rpg::Hero& hero = game->get_hero(own_player);
	const float health = std::clamp(hero.health / std::max(float(rpg::get_max_health(hero)), 1.0f), 0.0f, 1.0f);
	pain = std::clamp(pain - seconds * fade_speed, 0.0f, 1.0f);
	// a change of the level or the form isn't a blow
	if (last_health && *last_health > health && *last_health - health < 0.9f) pain = std::min(pain + (*last_health - health) * strength_of_blow, 1.0f);
	last_health = health;
	const bool is_weak = health > 0.0f && health < low_health;
	const float weakness = is_weak ? (1.0f - health / low_health) * (0.35f + 0.1f * std::sin(scene.get_environment().seconds * pulse)) : 0.0f;
	const float redness = std::max(pain, weakness);
	tint = {.middle = glm::mix(glm::vec3(1.0f), glm::vec3(1.0f, 0.85f, 0.85f), pain), .edge = glm::mix(glm::vec3(1.0f), glm::vec3(0.9f, 0.12f, 0.08f), redness)};
	if (const std::optional<game::ScreenTint>& story_tint = game->get_tint())
	{
		tint.middle *= story_tint->middle;
		tint.edge *= story_tint->edge;
	}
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
	const auto place = [&](const world::Dialog::Camera& wanted)
	{
		camera.position = wanted.position;
		camera.yaw = wanted.yaw;
		camera.pitch = wanted.pitch;
		field_of_view = wanted.field_of_view;
		if (wanted.speaker.empty()) return true;
		const std::optional<game::Game::Speaker> speaker = game->find_speaker(wanted.speaker);
		if (!speaker) return false;
		// it turns with whoever talks
		const float turn = speaker->yaw - wanted.speaker_yaw;
		const glm::vec3 offset = wanted.position;
		camera.position = speaker->position + glm::vec3(offset.x * std::cos(turn) + offset.y * std::sin(turn), offset.y * std::cos(turn) - offset.x * std::sin(turn), offset.z);
		camera.yaw = speaker->yaw + wanted.yaw;
		// whoever stands in front of the camera is left out
		constexpr float body_radius = 0.6f;
		const glm::vec2 way = glm::vec2(speaker->position - camera.position);
		const glm::vec2 player = glm::vec2(shown_position - camera.position);
		const float part = glm::dot(player, way) / std::max(glm::dot(way, way), 0.01f);
		const bool is_speaker = glm::distance(speaker->position, shown_position) < 0.1f;
		hides_player = !is_speaker && part > -0.3f && part < 1.0f && glm::distance(player, way * part) < body_radius;
		return true;
	};
	const auto [next, part] = dialog->find_next_camera();
	if (!next || !place(*next)) return place(*source);
	const glm::vec3 next_position = camera.position;
	const float next_yaw = camera.yaw;
	const float next_pitch = camera.pitch;
	const float next_field_of_view = *field_of_view;
	if (!place(*source)) return false;
	camera.position = glm::mix(camera.position, next_position, part);
	camera.yaw += std::remainder(next_yaw - camera.yaw, 2.0f * std::numbers::pi_v<float>) * part;
	camera.pitch = std::lerp(camera.pitch, next_pitch, part);
	field_of_view = std::lerp(*field_of_view, next_field_of_view, part);
	return true;
}

void GameView::place_camera(float seconds)
{
	constexpr float camera_radius = 0.2f;
	constexpr float return_speed = 6.0f;
	camera.yaw = camera_yaw;
	camera.pitch = camera_pitch;
	constexpr float dragon_eye_height = 3.5f;
	const bool is_dragon = game->is_dragon(own_player);
	// a dragon needs more room in the picture
	const float distance = is_dragon ? wanted_distance * 3.5f : wanted_distance;
	const glm::vec3 eye = shown_position + glm::vec3(0.0f, 0.0f, is_dragon ? dragon_eye_height : eye_height);
	const glm::vec3 backwards = -glm::vec3(std::cos(camera_pitch) * std::sin(camera_yaw), std::cos(camera_pitch) * std::cos(camera_yaw), std::sin(camera_pitch));
	// comes closer at once if something is in the way, and goes back slowly
	const float free_distance = game->get_collision()->cast_sphere(eye, camera_radius, backwards, distance).value_or(distance);
	camera_distance = std::min(free_distance, camera_distance + (is_dragon ? return_speed * 3.0f : return_speed) * seconds);
	camera.position = eye + backwards * camera_distance;
	// it stays above the water, which can't be seen from below
	constexpr float water_margin = 0.25f;
	const std::optional<float> surface = game->get_collision()->find_water_height(camera.position - glm::vec3(0.0f, 0.0f, water_margin));
	if (surface && *surface < eye.z) camera.position.z = std::max(camera.position.z, *surface + water_margin);
}

render::View GameView::get_view(vk::Extent2D resolution) const
{
	if (own_player >= players.size() || !players[own_player].view) return {};
	render::Environment environment = scene.get_environment();
	environment.exposure *= context.settings.brightness;
	return {.camera = {.view_projection = camera.get_view_projection(float(resolution.width) / float(resolution.height), field_of_view), .position = camera.position}, .environment = environment, .instances = instances, .particles = particles, .tint = tint};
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
	{
		const CheatWindow::MouseGuard guard = context.cheats.guard_mouse();
		draw_game_overlay();
	}
	if (!is_loading()) draw_shared();
	if (shared || is_loading() || video.is_playing()) return;
	CheatWindow::Requests requests = context.cheats.draw(context.ui, context.keys.get_name(KeyAction::Cheats), game.get(), scene.get_lighting_names(), scene.get_current_lighting());
	if (requests.travel || requests.lighting) cheat_requests = std::move(requests);
}

void GameView::draw_game_overlay()
{
	if (video.is_playing() || game->get_video()) return video.draw();
	if (is_loading()) return draw_loading_screen(context.ui);
	// behind what is written
	if (const float darkness = game->get_darkness(); darkness > 0.0f) ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, int(darkness * 255.0f)));
	if (shows_menu)
	{
		menu_action = menu.draw(game->can_save() || guest_save, describe_together());
		return;
	}
	if (creation) return draw_creation();
	if (game->get_trade(own_player)) return draw_trade();
	if (game->get_workshop(own_player)) return draw_workshop();
	if (const game::DialogPlayer* const dialog = game->get_dialog())
	{
		const float darkness = dialog->get_darkness();
		if (darkness > 0.0f) ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, int(255.0f * darkness)));
	}
	draw_dialog();
	draw_message();
	if (window != Window::None)
	{
		// nothing behind the list for a slot can be clicked
		ImVec2& mouse = ImGui::GetIO().MousePos;
		const ImVec2 real_mouse = mouse;
		const bool was_picking = picked_slot.has_value();
		if (was_picking) mouse = ImVec2(-10000.0f, -10000.0f);
		switch (window)
		{
			case Window::None: break;
			case Window::Inventory: book ? draw_book() : draw_inventory(); break;
			case Window::Skills: draw_skills(); break;
			case Window::Map: draw_map(); break;
			case Window::Quests: draw_quests(); break;
		}
		if ((window == Window::Skills || window == Window::Inventory) && !book) draw_skill_bar(window == Window::Skills ? *ImGui::GetForegroundDrawList() : *ImGui::GetBackgroundDrawList(), true);
		draw_window_tabs();
		mouse = real_mouse;
		// the click that opened it isn't one beside it
		if (was_picking) draw_slot_picker();
		return;
	}
	draw_fight();
	if (game->get_open_container(own_player)) draw_container();
	if (game->get_open_shrine(own_player)) return draw_shrine();
	draw_text(insert_keys(context.keys, game->get_hint()), 0.05f, false, 0.8f);
	const std::optional<game::Message>& message = game->get_message(own_player);
	// it would only repeat what the window shows
	if (!message || !message->reward) draw_text(insert_keys(context.keys, game->get_notice(own_player)), 0.6f, true, 0.8f);
	if (const std::optional<float> countdown = game->get_countdown()) draw_text(std::format("{}:{:02}", int(std::ceil(*countdown)) / 60, int(std::ceil(*countdown)) % 60), 0.17f, false, 1.4f);
	if (game->get_dialog() || game->get_message(own_player)) return;
	std::string remark;
	for (const std::unique_ptr<game::DialogPlayer>& player : game->get_remarks())
	{
		const world::Dialog::Line& line = player->get_line();
		if (!line.text.empty()) remark += std::format("{}{}: {}", remark.empty() ? "" : "\n", line.speaker, line.text);
	}
	// above the health
	draw_text(remark, 0.84f, true, 0.9f);
	draw_target();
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
		const float max_distance = game->is_dragon(own_player) ? 150.0f : 35.0f;
		if (state.is_dead || !state.is_on_stage || !state.is_awake || !all.are_enemies(sim::CharacterId(own_player), sim::Characters::to_id(i)) || (focus != i && !state.is_fighting && state.health >= state.max_health) || glm::distance(state.position, shown_position) > max_distance) continue;
		const std::optional<ImVec2> place = project(state.position + glm::vec3(0.0f, 0.0f, source.height + 0.2f));
		if (!place) continue;
		const ImVec2 size(unit * 3.2f, unit * 0.22f);
		draw_bar(ImVec2(place->x - size.x / 2.0f, place->y), size, state.health / state.max_health, health_color);
		// what is shot now flies to this one
		constexpr ImU32 focus_color = IM_COL32(255, 205, 90, 255);
		constexpr float frame = 3.0f;
		if (focus == i) list->AddRect(ImVec2(place->x - size.x / 2.0f - frame, place->y - frame), ImVec2(place->x + size.x / 2.0f + frame, place->y + size.y + frame), focus_color, 0.0f, 0, 2.0f);
	}
	draw_enemy_frame();
	draw_hits();
	// what has to be protected
	// below the subtitles
	float escort_y = screen.y * 0.15f;
	for (const std::size_t escort : game->list_escorts())
	{
		const sim::CharacterState& state = all.get_state(escort);
		if (state.is_dead || !state.is_on_stage) continue;
		constexpr ImU32 escort_color = IM_COL32(215, 150, 45, 255);
		const ImVec2 size(unit * 14.0f, unit * 0.45f);
		const std::string& title = all.get_source(escort).title;
		const std::string name = title.empty() ? "Zeppelin" : title;
		const float font_size = unit * 0.7f;
		const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(font_size, screen.x, 0.0f, name.c_str());
		list->AddText(ImGui::GetFont(), font_size, ImVec2((screen.x - extent.x) / 2.0f, escort_y - extent.y - 3.0f), text_color, name.c_str());
		draw_bar(ImVec2((screen.x - size.x) / 2.0f, escort_y), size, state.health / state.max_health, escort_color);
		escort_y += unit * 1.8f;
	}
	draw_hero_bars();
	if (players.size() > 1) draw_other_players();
	draw_skill_bar(*ImGui::GetBackgroundDrawList(), false);
	if (players[own_player].weapon_ending == "_bow" && players[own_player].holds_weapons) list->AddCircle(ImVec2(screen.x / 2.0f, screen.y / 2.0f), unit * 0.25f, text_color, 0, 2.0f);
	// a red shade for a moment after a blow
	constexpr float shade_ticks = 20.0f;
	const float age = float(game->get_tick_count() - game->get_last_hit_tick(own_player));
	if (game->get_last_hit_tick(own_player) > 0 && age < shade_ticks) list->AddRectFilled(ImVec2(0.0f, 0.0f), screen, IM_COL32(160, 0, 0, int(35.0f * (1.0f - age / shade_ticks))));
}

void GameView::draw_enemy_frame()
{
	// of the original's stage; the name is between the first two bars of the frame, the health below
	constexpr float width = 442.0f;
	constexpr float middle_start = 113.0f;
	constexpr float middle_y = 20.0f;
	constexpr ImU32 back_color = IM_COL32(12, 12, 14, 200);
	constexpr ImU32 health_color = IM_COL32(185, 30, 25, 255);
	const sim::Characters& all = *game->get_simulation()->get_characters();
	const std::optional<std::size_t> enemy = focus ? focus : last_enemy_seconds > 0.0f ? last_enemy : std::nullopt;
	if (!enemy || *enemy >= all.get_count()) return;
	const sim::CharacterState& state = all.get_state(*enemy);
	const world::Character& source = all.get_source(*enemy);
	if (state.is_dead || !state.is_on_stage) return;
	const GameUi& ui = context.ui;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / Stage::height;
	const float left = (screen.x - width * scale) / 2.0f;
	const auto at = [&](float x, float y) { return ImVec2(left + x * scale, y * scale); };
	list.AddRectFilled(at(26.0f, 34.0f), at(width - 26.0f, 104.0f), back_color);
	list.AddRectFilled(at(30.0f, 75.0f), at(30.0f + (width - 60.0f) * std::clamp(state.health / std::max(state.max_health, 1.0f), 0.0f, 1.0f), 100.0f), health_color);
	if (const GameUi::Picture& middle = ui.find("hud_I47"); middle.id != 0) list.AddImage(ImTextureID(middle.id), at(middle_start, middle_y), at(width - middle_start, middle_y + middle.height));
	GameUi::draw(list, ui.find("hud_I4A"), at(0.0f, 0.0f), scale);
	const GameUi::Picture& right = ui.find("hud_I4C");
	GameUi::draw(list, right, at(width - right.width, 0.0f), scale);
	constexpr float name_y = 53.0f;
	constexpr float text_size = 27.0f;
	// that at which it fights with this player
	const int shown_level = all.are_enemies(sim::CharacterId(own_player), sim::Characters::to_id(*enemy)) ? std::max(source.combat.level, game->get_hero(own_player).level) : source.combat.level;
	const std::string level = source.building ? std::string() : std::to_string(shown_level);
	draw_line(list, *ui.title, text_size * scale, at(42.0f, name_y), text_color, source.title.empty() ? "Enemy" : source.title, Alignment::Left, (level.empty() ? 356.0f : 300.0f) * scale);
	if (!level.empty()) draw_line(list, *ui.title, text_size * scale, at(width - 42.0f, name_y), text_color, level, Alignment::Right);
}

void GameView::update_hits(float seconds)
{
	constexpr float number_seconds = 1.1f;
	constexpr float enemy_seconds = 5.0f;
	last_enemy_seconds -= seconds;
	for (HitNumber& number : hit_numbers) number.seconds += seconds;
	std::erase_if(hit_numbers, [&](const HitNumber& number) { return number.seconds > number_seconds; });
	for (const game::Game::Hit& hit : game->take_hits())
	{
		if (!hit.is_player)
		{
			last_enemy = hit.character;
			last_enemy_seconds = enemy_seconds;
		}
		// several at once don't lie over each other
		const float shift = float(hit_numbers.size() % 3) - 1.0f;
		hit_numbers.push_back({.hit = hit, .shift = shift});
	}
}

void GameView::draw_hits()
{
	constexpr float rise = 70.0f;
	constexpr float full_seconds = 0.6f;
	constexpr float number_seconds = 1.1f;
	constexpr float shift_width = 44.0f;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const float scale = ImGui::GetIO().DisplaySize.y / Stage::height;
	for (const HitNumber& number : hit_numbers)
	{
		const std::optional<ImVec2> place = project(number.hit.position);
		if (!place) continue;
		const int alpha = int(255.0f * std::clamp((number_seconds - number.seconds) / (number_seconds - full_seconds), 0.0f, 1.0f));
		const ImU32 color = number.hit.is_player ? IM_COL32(230, 50, 35, alpha) : number.hit.is_critical ? IM_COL32(255, 190, 50, alpha) : IM_COL32(255, 250, 235, alpha);
		const float size = (number.hit.is_critical ? 60.0f : 44.0f) * scale;
		const ImVec2 middle(place->x + number.shift * shift_width * scale, place->y - (38.0f + rise * number.seconds / number_seconds) * scale);
		const std::string text = std::format("{}{}", std::max(int(std::round(number.hit.damage)), 1), number.hit.is_critical ? "!" : "");
		draw_line(list, *context.ui.title, size, ImVec2(middle.x + 1.5f, middle.y + 1.5f), IM_COL32(0, 0, 0, alpha), text, Alignment::Middle);
		draw_line(list, *context.ui.title, size, middle, color, text, Alignment::Middle);
	}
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
	else if (target->kind == game::Target::Kind::DroppedBag)
	{
		const auto& bags = game->get_dropped_bags();
		if (target->index >= bags.size()) return;
		name = "Bag";
		action = "Open";
		place = std::next(bags.begin(), std::ptrdiff_t(target->index))->second.position + glm::vec3(0.0f, 0.0f, 0.9f);
	}
	else if (target->kind == game::Target::Kind::Player)
	{
		action = "Help up";
		place = game->get_simulation()->get_player(target->index).position + glm::vec3(0.0f, 0.0f, 0.8f);
	}
	else
	{
		const world::Item& item = scene.get_level().items[target->index];
		name = item.title;
		place = glm::vec3(game->get_item_transform(item)[3]) + glm::vec3(0.0f, 0.0f, item.type == "Door" ? 1.6f : 0.9f);
		// it begins far below when one stands at the top
		if (item.type == "Ladder") place.z = std::max(place.z, shown_position.z + 0.9f);
	}
	// the name with what the key does below it, as in the original
	const float scale = ImGui::GetIO().DisplaySize.y / Stage::height;
	const float name_size = 27.0f * scale;
	const float action_size = 23.0f * scale;
	const float margin = 10.0f * scale;
	const std::string action_text = std::format("[{}] {}", context.keys.get_name(KeyAction::Interact), action);
	ImFont& name_font = *context.ui.title;
	ImFont& action_font = *context.ui.text;
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const ImVec2 action_extent = action_font.CalcTextSizeA(action_size, screen.x, 0.0f, action_text.c_str());
	const ImVec2 name_extent = name.empty() ? ImVec2(0.0f, 0.0f) : name_font.CalcTextSizeA(name_size, screen.x, 0.0f, name.c_str());
	const ImVec2 extent(std::max(name_extent.x, action_extent.x), name_extent.y + action_extent.y);
	// what is behind the camera is named at the lower end
	ImVec2 position((screen.x - extent.x) / 2.0f, screen.y * 0.75f);
	if (const std::optional<ImVec2> projected = project(place)) position = ImVec2(projected->x - extent.x / 2.0f, projected->y - extent.y);
	position.x = std::clamp(position.x, margin * 2.0f, std::max(screen.x - extent.x - margin * 2.0f, margin * 2.0f));
	position.y = std::clamp(position.y, margin, screen.y * 0.82f);
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const ImVec2 start(position.x - margin * 2.0f, position.y - margin * 0.6f);
	const ImVec2 end(position.x + extent.x + margin * 2.0f, position.y + extent.y + margin * 0.6f);
	constexpr ImU32 edge_color = IM_COL32(122, 112, 88, 230);
	list.AddRectFilled(start, end, IM_COL32(12, 12, 14, 205));
	list.AddRect(start, end, edge_color, 0.0f, 0, std::max(2.0f * scale, 1.0f));
	const float middle = position.x + extent.x / 2.0f;
	if (!name.empty()) draw_line(list, name_font, name_size, ImVec2(middle, position.y + name_extent.y / 2.0f), text_color, name, Alignment::Middle);
	draw_line(list, action_font, action_size, ImVec2(middle, position.y + name_extent.y + action_extent.y / 2.0f), IM_COL32(205, 180, 120, 255), action_text, Alignment::Middle);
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
	// a map has many, which come one after the other
	constexpr int max_count = 8;
	if (!old_pictures.empty()) renderer.remove_pictures(std::exchange(old_pictures, {}));
	for (int i = 0; i < max_count && !wanted_icons.empty(); i++)
	{
		const std::string name = std::move(wanted_icons.extract(wanted_icons.begin()).value());
		uint64_t& icon = icons[name];
		model::Texture texture{.name = model::TextureCache::to_file_name(name + ".dds"), .pixels = nullptr};
		texture.pixels = scene.get_textures().load(texture.name);
		if (texture.pixels) icon = renderer.add_picture(texture);
		else spdlog::warn("The game has no picture {}", name);
	}
	// whatever is still needed is wanted again
	wanted_icons.clear();
}
} // namespace app
