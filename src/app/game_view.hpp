#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include <imgui.h>

#include "app/character_scene.hpp"
#include "app/dialog_gestures.hpp"
#include "app/character_view.hpp"
#include "app/effect_scene.hpp"
#include "app/game_sounds.hpp"
#include "app/join_view.hpp"
#include "app/fly_camera.hpp"
#include "app/level_scene.hpp"
#include "app/menu_screen.hpp"
#include "app/video_player.hpp"
#include "app/viewer.hpp"
#include "coop/shared_game.hpp"
#include "game/game.hpp"
#include "net/pacer.hpp"
#include "model/character_library.hpp"
#include "world/hero_looks.hpp"

namespace app
{
// Shows the game, seen from behind the player's character, and tells it what the player wants.
class GameView : public Viewer
{
public:
	struct Start
	{
		// of a new game
		world::Episode episode = world::Episode::EgoDraconis;
		// a part of the level's name; the beginning of the story if it is empty
		std::string level_name;
		// instead of the usual place
		std::optional<std::array<float, 3>> position;
		// yaw and pitch of the camera in degrees
		std::optional<std::array<float, 2>> direction;
		std::string lighting_name;
		// instead of all of this; may be of the other episode
		std::optional<game::LevelRequest> place;
		// goes on with this game instead of a new one; may be empty
		std::filesystem::path save;
		std::filesystem::path video_directory;
		bool has_sound = true;
		// the game of others, instead of an own one
		std::shared_ptr<JoinedGame> joined;
		// others can join from the beginning; for automated checks only those on this machine
		bool is_open = false;
		bool is_only_here = false;
	};

	// the scene has to outlive it
	GameView(const formats::GameFiles& files, LevelScene& scene, render::Renderer& renderer, MenuContext& context, const Start& start);

	void update(const vkte::EventHandler& event_handler, float seconds) override;
	render::View get_view(vk::Extent2D resolution) const override;
	void draw_debug_ui() override;
	void draw_overlay() override;
	bool captures_mouse() const override { return is_mouse_captured && !chat && !context.cheats.is_open() && !has_choices() && window == Window::None && !creation && !game->get_open_container(own_player) && !game->get_open_shrine(own_player) && !game->get_trade(own_player) && !game->get_workshop(own_player) && !shows_menu && !video.is_playing() && !is_loading(); }
	bool is_over() const override { return wants_to_leave || (game && game->is_story_over()); }
	// if it isn't what the player wanted; empty otherwise
	const std::string& get_leaving_reason() const { return leaving_reason; }
	// where the players are and what goes on, in one line for a crash report
	std::string describe() const;
	// the game as it is, even if it can't be saved properly at the moment; empty if there is none
	std::vector<std::byte> write_for_report();
	// keeps what can be kept before the program ends; returns whether that was possible
	bool save_before_end();

private:
	// what is seen of a list of items
	struct ItemList
	{
		// the last one has everything
		std::size_t tab = 5;
		std::size_t first_row = 0;
	};

	const formats::GameFiles& files;
	LevelScene& scene;
	render::Renderer& renderer;
	model::CharacterLibrary library;
	CharacterScene characters;
	DialogGestures gestures;
	EffectScene effects;
	// those that stay with somebody, by their numbers
	std::vector<std::pair<uint64_t, game::Effect>> carried_effects;
	// of the level and the effects
	std::vector<render::ParticleBatch> particles;
	std::vector<render::Lamp> lamps;
	render::Tint tint;
	// how red the picture still is, from 0 to 1
	float pain = 0.0f;
	// as a part of the whole
	std::optional<float> last_health;
	// a hero as it is shown, which is between the last two ticks
	struct ShownPlayer
	{
		std::optional<CharacterView> view;
		uint64_t outfit_version = 0;
		bool holds_weapons = false;
		std::string weapon_ending;
		sim::PlayerState last_state;
		glm::vec3 position{0.0f};
		float yaw = 0.0f;
	};
	std::vector<ShownPlayer> players;
	std::string lighting_name;
	// what the story wanted last
	std::string story_lighting;
	std::optional<uint64_t> lamp_version;
	std::unique_ptr<game::Game> game;
	// null if nobody else can play along
	std::unique_ptr<coop::SharedGame> shared;
	// where others can reach this machine
	std::vector<std::string> own_addresses;
	// of somebody who plays in the game of others: the saved game that the hero comes from
	std::optional<game::SaveData> guest_save;
	std::string leaving_reason;
	net::Pacer pacer{sim::seconds_per_tick};
	// since the last input that was sent to the host
	float input_seconds = 0.0f;
	// the others may still watch the video
	bool has_seen_video = false;
	// it takes a moment until the game knows
	bool has_chosen_look = false;
	// all go on where they are, so there is no reason to look elsewhere
	bool keeps_camera = false;
	struct SharedLine
	{
		std::string text;
		float seconds = 0.0f;
	};
	std::vector<SharedLine> shared_lines;
	// while something is typed for the others
	std::optional<std::array<char, net::max_chat_size + 1>> chat;
	// only has the own hero, in the level of the game
	std::unique_ptr<sim::Simulation> predictor;
	const sim::Simulation* predicted_simulation = nullptr;
	// how far the own hero is ahead of the game
	glm::vec3 lead{0.0f};
	float yaw_lead = 0.0f;
	MenuContext& context;
	GameSounds sounds;
	MenuScreen menu;
	bool shows_menu = false;
	// what was chosen in it, for the next update
	MenuScreen::Action menu_action;
	bool wants_to_leave = false;
	CheatWindow::Requests cheat_requests;
	bool has_cheated = false;
	std::filesystem::path video_directory;
	VideoPlayer video;
	// of the skill that the mouse points at, by its name; it begins again and again
	VideoPlayer skill_video;
	// what the player can choose before a new game begins, and has chosen
	struct Creation
	{
		// for men and women
		std::array<world::HeroLooks, 2> looks;
		// only in Flames of Vengeance; after the last one comes a class of one's own
		std::vector<world::HeroPreset> presets;
		bool is_female = false;
		std::size_t head = 0;
		std::size_t hair = 0;
		std::size_t hair_color = 0;
		std::size_t voice = 0;
		std::size_t preset = 0;
	};
	std::optional<Creation> creation;
	// of a guest with a new hero, while the game goes on
	bool chooses_own_look = false;
	// in the window for skills
	bool shows_dragon_skills = false;
	// in the inventory
	bool shows_dragon_items = false;
	// of the reward that is shown, by their numbers
	std::vector<uint32_t> chosen_rewards;
	std::string hovered_skill;
	// what the mouse carries to a slot of the bar, as in rpg::Hero::slots, and where it was
	std::string dragged;
	ImVec2 drag_start;
	// the slot for which something is being chosen
	std::optional<uint32_t> picked_slot;
	std::size_t picker_tab = 0;
	std::size_t picker_row = 0;
	std::string shown_skill;
	bool has_skill_video = false;
	// one frame says so before a level is loaded
	bool has_announced_loading = false;
	// of the camera at the beginning
	std::optional<float> first_pitch;
	// for a new game
	std::optional<game::LevelRequest> first_level;
	world::Episode episode = world::Episode::EgoDraconis;
	float dead_seconds = 0.0f;
	// the one of whoever sits at this machine
	std::size_t own_player = 0;
	// the same as in its ShownPlayer
	glm::vec3 shown_position{0.0f};
	float shown_yaw = 0.0f;
	// that isn't simulated yet
	float remaining_seconds = 0.0f;
	// for the next tick
	game::PlayerInput input;
	bool walks = false;
	bool is_mouse_captured = true;
	// one at a time; the player can go from each to the others
	enum class Window
	{
		None,
		Inventory,
		Skills,
		Map,
		Quests
	};
	Window window = Window::None;
	struct MapView
	{
		// in lower case; empty before the first one
		std::string level;
		// as a part of its size
		glm::vec2 middle{0.5f};
		// so large is one pixel of it on the stage
		float zoom = 1.0f;
		bool is_dragged = false;
	};
	MapView map_view;
	std::size_t first_shrine = 0;
	// names of its pictures that were loaded
	std::set<std::string> map_parts;
	// these are given back before the next frame
	std::vector<uint64_t> old_pictures;
	ItemList bag_view;
	ItemList container_view;
	ItemList trader_view;
	// what is chosen in the lists of a workshop, and their first visible lines
	std::array<std::size_t, 2> workshop_rows{};
	std::array<std::size_t, 2> workshop_first{};
	struct Book
	{
		std::string title;
		std::vector<std::string> pages;
		// a letter on a single sheet
		bool is_scroll = false;
		// the first side that is shown
		std::size_t side = 0;
	};
	// that is read now; only with the inventory
	std::optional<Book> book;
	std::string last_hovered;
	std::string selected_quest;
	std::size_t first_quest = 0;
	// of the players' characters, as they often change between a few
	std::unordered_map<const model::CharacterModel*, uint32_t> player_models;
	// by the name of the texture; 0 if it can't be loaded
	std::unordered_map<std::string, uint64_t> icons;
	// that have been asked for
	std::set<std::string> wanted_icons;
	std::optional<game::Target> target;
	// the enemy that is meant, and where the player aims
	std::optional<std::size_t> focus;
	// whom the player has hit last, and how long that still matters
	std::optional<std::size_t> last_enemy;
	float last_enemy_seconds = 0.0f;
	// they rise above whoever was hit
	struct HitNumber
	{
		game::Game::Hit hit;
		float seconds = 0.0f;
		float shift = 0.0f;
	};
	std::vector<HitNumber> hit_numbers;
	glm::vec3 last_aim{0.0f};
	uint64_t visibility_version = 0;
	// around the character
	float camera_yaw = 0.0f;
	float camera_pitch = -0.15f;
	float wanted_distance = 4.5f;
	float camera_distance = 4.5f;
	FlyCamera camera;
	// across the picture in degrees; the usual one if there is none
	std::optional<float> field_of_view;
	// the player's character would be in the way of the camera
	bool hides_player = false;
	// of the scene, with the characters
	std::span<const render::ModelInstance> instances;

	void begin_game();
	// these are in shared_view.cpp
	void open_to_others(bool only_here);
	void close_to_others();
	void update_shared(float seconds);
	void load_snapshot(game::Snapshot snapshot);
	// after everybody has got the same state, in which the hero may have another number
	void go_on_from_snapshot();
	void tick_shared(float seconds);
	// Lets the own hero move at once instead of after the way to the host and back. Returns how it moves then, or nothing if it can't be known.
	std::optional<sim::PlayerState> predict(float seconds);
	// writes the hero into the saved game that it comes from, as an automatic one
	void save_guest();
	MenuScreen::Together describe_together() const;
	void draw_shared();
	void draw_chat();
	// asks if this player comes along to another level
	void draw_departure();
	// who answers now while the others watch; none if it is up to this player
	std::optional<std::string> find_chooser() const;
	void draw_other_players();
	// one tick
	void advance(std::span<const game::PlayerInput> inputs);
	void forget_input();
	void end_video();
	// into this file, with a picture of what can be seen
	void save_game(const std::filesystem::path& path, const char* notice);
	// goes on as before if it can't be read
	void load_game(const std::filesystem::path& path);
	void open_menu(MenuScreen::Page page);
	void act(const MenuScreen::Action& action);
	// Whether a video is shown now. Begins the one that the story wants.
	bool play_video(float seconds);
	bool is_loading() const { return !game->get_simulation() || game->get_level_request(); }
	// after a character has changed its clothes
	void dress_player(std::size_t player);
	void remember_players();
	// for the next picture
	void update_players(float seconds);
	// loads the level that the game asks for
	void change_level();
	bool has_choices() const;
	void read_input(const vkte::EventHandler& event_handler);
	void place_camera(float seconds);
	// returns whether the story or a dialog has one
	bool place_story_camera();
	// These are in windows.cpp. The character is shown in the inventory by a camera in front of it.
	bool place_inventory_camera();
	void draw_dialog();
	void draw_message();
	void draw_reward(const game::Reward& reward);
	void draw_quests();
	void draw_inventory();
	void draw_container();
	void draw_trade();
	void draw_hero_bars();
	void open_book(const rpg::ItemStack& stack);
	void draw_book();
	struct Grid
	{
		// on the screen
		ImVec2 start;
		// without the scale of the window
		ImVec2 cell;
		std::size_t columns = 1;
		std::size_t rows = 1;
		bool has_lines = true;
	};
	// among the stacks
	struct Selection
	{
		std::optional<std::size_t> hovered;
		std::optional<std::size_t> clicked;
	};
	// Those that aren't possible are dark and can't be clicked.
	Selection draw_items(ImDrawList& list, ItemList& view, const std::vector<rpg::ItemStack>& stacks, const Grid& grid, float scale, const std::function<bool(const rpg::ItemStack&)>& is_possible);
	void draw_tabs(ImDrawList& list, ItemList& view, ImVec2 start, float scale);
	void draw_stack(ImDrawList& list, const rpg::ItemStack& stack, ImVec2 start, float size, bool is_bright);
	// next to the mouse
	void draw_item_description(const rpg::ItemStack& stack, const std::string& note);
	// these return whether they were clicked
	bool draw_plate_button(ImDrawList& list, const std::string& text, ImVec2 start, float scale);
	bool draw_close_button(ImDrawList& list, ImVec2 middle, float radius);
	// once per frame, for the sound; empty if the mouse points at nothing
	void note_hover(std::string id);
	// 0 if there is none, or not yet
	uint64_t find_icon(const std::string& name);
	void load_icons();
	void begin_creation();
	// gives the hero what is chosen now
	void choose_look();
	void draw_creation();
	// a line in a workshop, with the picture of an item or a skill
	struct WorkshopRow
	{
		std::string title;
		std::optional<rpg::ItemStack> stack;
		std::string skill;
		bool is_possible = true;
	};
	void draw_workshop_list(const std::vector<WorkshopRow>& rows, std::size_t& selected, std::size_t& first, float x, float width);
	void draw_workshop();
	// what a modifier of an item does, for the player; empty if it does nothing here
	static std::string describe(const world::ItemPrototype::Modifier& modifier);
	// doors, platforms and the weapons of towers
	void move_items();
	void update_effects(float seconds);
	// those of the level, of the story and of effects
	void collect_lamps();
	// The picture gets red when the hero is hurt; the story colors it as well.
	void update_tint(float seconds);
	void open_window(Window next);
	// what the cheats want, before the next frame
	void perform(const CheatWindow::Requests& requests);
	void draw_window_tabs();
	void draw_game_overlay();
	void draw_map();
	void draw_shrine();
	void draw_map_picture(ImDrawList& list, const world::Map& map, ImVec2 origin, float size, ImVec2 start, ImVec2 end);
	void draw_marker(ImDrawList& list, const std::string& kind, ImVec2 middle, float size, ImU32 color = IM_COL32_WHITE);
	void forget_map_pictures();
	void draw_target();
	// these are in skill_window.cpp
	void draw_skills();
	void play_skill_video(float seconds);
	// with a window, players can change what is in it
	void draw_skill_bar(ImDrawList& list, bool is_open);
	void draw_slot_item(ImDrawList& list, const std::string& prototype, ImVec2 middle, float radius);
	// what a slot can have instead of what it has
	void draw_slot_picker();
	// The arrows of the original for lowering and raising something, at both sides of a place. Returns -1 or 1 if one was clicked.
	int draw_arrows(ImDrawList& list, ImVec2 middle, float distance, float scale, bool can_lower, bool can_raise);
	void draw_skill_icon(ImDrawList& list, const std::string& name, ImVec2 middle, float radius, bool is_bright);
	void draw_skill_description(const world::Skill& skill, ImVec2 start, float width, float scale);
	// the health of the player and of the enemies, and what flies around
	void draw_fight();
	// the name, the level and the health of the enemy that the player aims at or has hit last
	void draw_enemy_frame();
	void update_hits(float seconds);
	void draw_hits();
	// nullopt if it isn't in front of the camera
	std::optional<ImVec2> project(glm::vec3 place) const;
	static std::vector<std::string> get_player_animation_files(bool is_female, const std::string& weapon);
};
} // namespace app
