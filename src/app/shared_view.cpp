// what is different in GameView when others play along
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>

#include <imgui.h>
#include <spdlog/spdlog.h>

#include "app/game_view.hpp"
#include "app/save_list.hpp"
#include "app/stage.hpp"
#include "game/visitors.hpp"
#include "net/connection.hpp"
#include "profile/profile.hpp"

namespace app
{
namespace
{
constexpr ImU32 text_color = IM_COL32(235, 220, 190, 255);
constexpr ImU32 shade_color = IM_COL32(0, 0, 0, 200);

void draw_shaded(ImDrawList& list, ImFont& font, float size, ImVec2 place, ImU32 color, const std::string& text, Alignment alignment)
{
	draw_line(list, font, size, ImVec2(place.x + 1.5f, place.y + 1.5f), shade_color, text, alignment);
	draw_line(list, font, size, place, color, text, alignment);
}
} // namespace

void GameView::open_to_others(bool only_here)
{
	if (shared) return;
	if (game->is_intro()) return game->show_notice("Others can join as soon as you have left Farglow, where the story begins.");
	try
	{
		shared = std::make_unique<coop::SharedGame>(make_rules(files), context.settings.player_name, net::default_port, only_here);
		own_addresses = net::find_own_addresses();
		game->get_cheats() = {};
		context.cheats.set_open(false);
		game->show_notice("Others can join now.");
	}
	catch (const std::runtime_error& e)
	{
		spdlog::warn("{}", e.what());
		game->show_notice(e.what());
	}
}

void GameView::close_to_others()
{
	if (!shared || !shared->is_host()) return;
	constexpr uint32_t all_others = ~1u;
	if (!game->can_share(all_others)) return game->show_notice("Not while somebody fights or talks.");
	shared.reset();
	// the heroes of the others leave with them
	game::Snapshot alone = game->take_snapshot(std::array<uint32_t, 1>{0});
	// with what they carried of the story
	alone.seats.front().hero = alone.save.heroes.front();
	game->load(std::move(alone));
	go_on_from_snapshot();
}

void GameView::go_on_from_snapshot()
{
	own_player = shared ? shared->get_own_hero() : 0;
	for (ShownPlayer& player : players) player.outfit_version = ~uint64_t(0);
	video.stop();
	has_seen_video = false;
	has_chosen_look = false;
	creation.reset();
	input = {};
	lead = {};
	yaw_lead = 0.0f;
	remaining_seconds = input_seconds = dead_seconds = 0.0f;
	keeps_camera = !players.empty();
	window = Window::None;
	if (chooses_own_look) begin_creation();
}

void GameView::update_shared(float seconds)
{
	std::erase_if(shared_lines, [&](SharedLine& line) { return (line.seconds -= seconds) <= 0.0f; });
	if (!shared) return;
	const uint64_t share_count = shared->get_share_count();
	const uint64_t difference_count = shared->get_difference_count();
	shared->update(game.get());
	if (shared->get_difference_count() != difference_count) spdlog::warn("The game of another player isn't the same anymore, at tick {}", game->get_tick_count());
	if (std::optional<game::Snapshot> snapshot = shared->take_snapshot()) load_snapshot(std::move(*snapshot));
	if (shared->get_share_count() != share_count) go_on_from_snapshot();
	for (std::string& line : shared->take_lines())
	{
		constexpr float line_seconds = 8.0f;
		constexpr std::size_t max_lines = 6;
		shared_lines.push_back({.text = std::move(line), .seconds = line_seconds});
		if (shared_lines.size() > max_lines) shared_lines.erase(shared_lines.begin());
	}
	if (!shared->is_closed() || wants_to_leave) return;
	save_guest();
	leaving_reason = shared->get_error();
	wants_to_leave = true;
}

void GameView::load_snapshot(game::Snapshot snapshot)
{
	if (snapshot.save.episode != game->get_episode())
	{
		episode = snapshot.save.episode;
		first_level.reset();
		begin_game();
	}
	game->load(std::move(snapshot));
}

void GameView::save_guest()
{
	if (!guest_save || !context.saves.is_usable() || own_player >= game->get_player_count()) return;
	rpg::Hero hero = game->get_hero(own_player);
	if (hero.health <= 0.0f) hero.health = float(rpg::get_max_health(hero));
	guest_save->heroes.at(0) = game::return_home(std::move(hero), guest_save->heroes.at(0), game->get_item_data());
	try
	{
		context.saves.write(context.saves.find_automatic_path(), game::write_save(*guest_save));
	}
	catch (const std::exception& e)
	{
		spdlog::error("{}", e.what());
	}
}

void GameView::advance(std::span<const game::PlayerInput> inputs)
{
	if (game->get_simulation())
	{
		remember_players();
		characters.remember(*game->get_simulation()->get_characters());
	}
	{
		const profile::Scope scope("tick: all");
		game->tick(inputs);
	}
	if (!shared) return;
	shared->report(*game);
	if (inputs.empty() || !inputs.front().ends_video) return;
	video.stop();
	has_seen_video = false;
}

void GameView::forget_input()
{
	// what is held goes on
	input = game::PlayerInput{.movement = {.direction = input.movement.direction, .walks = walks, .climb = input.movement.climb}};
}

void GameView::tick_shared(float seconds)
{
	if (shared->is_host()) remaining_seconds += seconds;
	else
	{
		for (input_seconds += seconds; input_seconds >= sim::seconds_per_tick; input_seconds -= sim::seconds_per_tick)
		{
			shared->send_input(input);
			forget_input();
		}
		remaining_seconds += pacer.advance(seconds, std::min(remaining_seconds, sim::seconds_per_tick), shared->get_waiting_tick_count(), 1);
	}
	while (remaining_seconds >= sim::seconds_per_tick && !game->get_level_request())
	{
		const std::optional<std::vector<game::PlayerInput>> inputs = shared->take_tick(input);
		if (!inputs)
		{
			// everything stays as it is for a moment
			if (!shared->is_host()) pacer.starve();
			remaining_seconds = sim::seconds_per_tick;
			break;
		}
		advance(*inputs);
		if (shared->is_host()) forget_input();
		remaining_seconds -= sim::seconds_per_tick;
	}
}

std::optional<sim::PlayerState> GameView::predict(float seconds)
{
	// how fast a wrong guess is corrected
	constexpr float correction_speed = 25.0f;
	// further than that, it isn't a matter of the connection
	constexpr float max_lead = 4.0f;
	const sim::Simulation& simulation = *game->get_simulation();
	const sim::PlayerState& now = simulation.get_player(own_player);
	const ShownPlayer& shown = players[own_player];
	const auto& pending = shared->get_pending_inputs();
	// blows, rolls and flights are left to the game
	const bool can_move = now.animation.empty() && !now.is_dead && !now.is_dragon && !now.is_swimming && !game->get_dialog() && !game->is_cutscene() && !game->get_camera_shot() && !game->get_message(own_player) && !shared->get_lost_seconds();
	glm::vec3 wanted_lead(0.0f);
	float wanted_yaw_lead = 0.0f;
	std::optional<sim::PlayerState> result;
	if (can_move && !pending.empty())
	{
		if (!predictor || predicted_simulation != &simulation)
		{
			predictor = game->make_predictor();
			predicted_simulation = &simulation;
		}
		predictor->set_state(0, now);
		sim::PlayerState before = now;
		for (const auto& [number, sent] : pending)
		{
			before = predictor->get_player(0);
			sim::PlayerInput movement = sent.movement;
			movement.attacks = false;
			predictor->set_input(0, movement);
			predictor->tick();
		}
		result = predictor->get_player(0);
		// a roll looks different
		if (!result->animation.empty()) result.reset();
		else
		{
			const float part = std::clamp(input_seconds / sim::seconds_per_tick, 0.0f, 1.0f);
			wanted_lead = glm::mix(before.position, result->position, part) - shown.position;
			wanted_yaw_lead = std::remainder(before.yaw + std::remainder(result->yaw - before.yaw, 2.0f * std::acos(-1.0f)) * part - shown.yaw, 2.0f * std::acos(-1.0f));
			if (glm::length(wanted_lead) > max_lead)
			{
				wanted_lead = {};
				result.reset();
			}
		}
	}
	const float change = 1.0f - std::exp(-correction_speed * seconds);
	lead += (wanted_lead - lead) * change;
	yaw_lead += std::remainder(wanted_yaw_lead - yaw_lead, 2.0f * std::acos(-1.0f)) * change;
	return result;
}

MenuScreen::Together GameView::describe_together() const
{
	MenuScreen::Together together{.is_open = shared != nullptr, .is_guest = shared && !shared->is_host(), .lines = {}};
	if (!shared) return together;
	std::string names;
	for (const std::string& name : shared->get_hero_names()) names += (names.empty() ? "" : ", ") + name;
	together.lines.push_back("Playing: " + names);
	for (const std::string& name : shared->get_newcomer_names()) together.lines.push_back(name + " joins as soon as nobody fights or talks");
	if (together.is_guest) return together;
	together.guests = shared->get_guests();
	together.lines.push_back("Others can join at one of these addresses:");
	for (const std::string& address : own_addresses) together.lines.push_back("    " + address);
	return together;
}

std::optional<std::string> GameView::find_chooser() const
{
	if (!shared) return std::nullopt;
	std::size_t chooser = own_player;
	if (const std::optional<game::Message>& message = game->get_message(own_player)) chooser = message->player;
	else if (game->get_dialog()) chooser = game->get_talker();
	if (chooser == own_player) return std::nullopt;
	const std::vector<std::string>& names = shared->get_hero_names();
	return chooser < names.size() ? names[chooser] : std::string("Somebody");
}

void GameView::draw_shared()
{
	if (!shared && shared_lines.empty()) return;
	const Stage stage(ImGui::GetIO().DisplaySize);
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const float scale = ImGui::GetIO().DisplaySize.y / Stage::height;
	float y = 300.0f * scale;
	for (const SharedLine& line : shared_lines)
	{
		// the menu has its own texts there
		if (shows_menu) break;
		const int alpha = int(std::clamp(line.seconds, 0.0f, 1.0f) * 255.0f);
		draw_shaded(list, *context.ui.text, 28.0f * scale, ImVec2(40.0f * scale, y), IM_COL32(235, 220, 190, alpha), line.text, Alignment::Left);
		y += 36.0f * scale;
	}
	if (!shared) return;
	draw_chat();
	draw_departure();
	std::string waiting = shared->get_waiting_text();
	const bool is_guest = !shared->is_host();
	if (waiting.empty() && is_guest && game->is_everybody_dead()) waiting = "Everybody has fallen. The host loads a saved game.";
	if (waiting.empty() && is_guest && game->get_creation()) waiting = "The host changes how the hero looks.";
	if (waiting.empty() && has_seen_video) waiting = "Waiting until the host has seen the video.";
	if (!waiting.empty()) draw_shaded(list, *context.ui.title, 38.0f * scale, stage.at(Stage::width / 2.0f, 420.0f), text_color, waiting, Alignment::Middle);
}

void GameView::draw_departure()
{
	const std::optional<game::Game::Departure>& departure = game->get_departure();
	if (!departure || own_player >= departure->has_agreed.size()) return;
	const std::vector<std::string>& names = shared->get_hero_names();
	const auto get_name = [&](std::size_t player) { return player < names.size() ? names[player] : std::string("Somebody"); };
	const std::string place = describe_place(departure->place.level_directory);
	const std::string stays = std::format("[{}] Stay here", context.keys.get_name(KeyAction::Decline));
	std::string text;
	std::string answers;
	if (!departure->has_agreed[own_player])
	{
		text = std::format("{} wants to go to {}", get_name(departure->player), place);
		answers = std::format("[{}] Come along     {}", context.keys.get_name(KeyAction::Agree), stays);
	}
	else
	{
		std::string others;
		for (std::size_t i = 0; i < departure->has_agreed.size(); i++)
		{
			if (!departure->has_agreed[i]) others += (others.empty() ? "" : ", ") + get_name(i);
		}
		text = std::format("To {}: waiting for {}", place, others);
		answers = stays;
	}
	const Stage stage(ImGui::GetIO().DisplaySize);
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const float scale = stage.scale;
	const float width = std::max(context.ui.title->CalcTextSizeA(34.0f * scale, 100000.0f, 0.0f, text.c_str()).x, 420.0f * scale) + 60.0f * scale;
	const ImVec2 middle = stage.at(Stage::width / 2.0f, 200.0f);
	list.AddRectFilled(ImVec2(middle.x - width / 2.0f, middle.y - 34.0f * scale), ImVec2(middle.x + width / 2.0f, middle.y + 74.0f * scale), IM_COL32(0, 0, 0, 170), 6.0f * scale);
	draw_shaded(list, *context.ui.title, 34.0f * scale, middle, text_color, text, Alignment::Middle);
	draw_shaded(list, *context.ui.text, 28.0f * scale, ImVec2(middle.x, middle.y + 42.0f * scale), text_color, std::format("{}     {} s", answers, int(std::ceil(game->get_departure_seconds()))), Alignment::Middle);
}

void GameView::draw_chat()
{
	if (!chat) return;
	const float scale = ImGui::GetIO().DisplaySize.y / Stage::height;
	const float size = 30.0f * scale;
	ImGui::SetNextWindowPos(ImVec2(40.0f * scale, 540.0f * scale));
	ImGui::SetNextWindowSize(ImVec2(700.0f * scale, size + 18.0f * scale));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * scale, 8.0f * scale));
	ImGui::Begin("chat", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PushFont(context.ui.text);
	ImGui::SetWindowFontScale(size / context.ui.text->FontSize);
	ImGui::SetNextItemWidth(700.0f * scale);
	if (!ImGui::IsAnyItemActive()) ImGui::SetKeyboardFocusHere();
	const bool is_done = ImGui::InputText("##chat", chat->data(), chat->size(), ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::PopFont();
	ImGui::End();
	ImGui::PopStyleVar(4);
	if (!is_done) return;
	shared->send_chat(chat->data());
	chat.reset();
}

void GameView::draw_other_players()
{
	if (game->get_dialog() || game->is_cutscene() || game->get_camera_shot()) return;
	constexpr float max_name_distance = 60.0f;
	constexpr ImU32 back_color = IM_COL32(0, 0, 0, 170);
	constexpr ImU32 health_color = IM_COL32(60, 150, 60, 255);
	constexpr ImU32 weak_color = IM_COL32(190, 60, 40, 255);
	const float scale = ImGui::GetIO().DisplaySize.y / Stage::height;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const std::vector<std::string> names = shared ? shared->get_hero_names() : std::vector<std::string>();
	const auto get_name = [&](std::size_t player) { return player < names.size() ? names[player] : std::format("Player {}", player + 1); };
	const auto draw_health = [&](ImVec2 start, float width, float height, std::size_t player)
	{
		const rpg::Hero& hero = game->get_hero(player);
		const float part = std::clamp(hero.health / std::max(float(rpg::get_max_health(hero)), 1.0f), 0.0f, 1.0f);
		list.AddRectFilled(ImVec2(start.x - 2.0f * scale, start.y - 2.0f * scale), ImVec2(start.x + width + 2.0f * scale, start.y + height + 2.0f * scale), back_color);
		list.AddRectFilled(start, ImVec2(start.x + width * part, start.y + height), part < 0.3f ? weak_color : health_color);
	};
	// in the corner, wherever they are
	float y = 60.0f * scale;
	for (std::size_t i = 0; i < players.size() && i < game->get_player_count(); i++)
	{
		if (i == own_player) continue;
		const bool is_dead = game->is_dead(i);
		draw_shaded(list, *context.ui.title, 28.0f * scale, ImVec2(40.0f * scale, y), text_color, get_name(i) + (is_dead ? " needs help" : ""), Alignment::Left);
		draw_health(ImVec2(40.0f * scale, y + 20.0f * scale), 230.0f * scale, 10.0f * scale, i);
		y += 62.0f * scale;
		const float height = game->is_dragon(i) ? 5.0f : 2.1f;
		if (glm::distance(players[i].position, shown_position) > max_name_distance) continue;
		if (const std::optional<ImVec2> place = project(players[i].position + glm::vec3(0.0f, 0.0f, is_dead ? 0.9f : height))) draw_shaded(list, *context.ui.title, 26.0f * scale, *place, text_color, get_name(i), Alignment::Middle);
	}
	if (const std::optional<float> progress = game->get_help_progress(own_player))
	{
		const ImVec2 start((ImGui::GetIO().DisplaySize.x - 300.0f * scale) / 2.0f, 760.0f * scale);
		list.AddRectFilled(start, ImVec2(start.x + 300.0f * scale, start.y + 14.0f * scale), back_color);
		list.AddRectFilled(start, ImVec2(start.x + 300.0f * scale * std::clamp(*progress, 0.0f, 1.0f), start.y + 14.0f * scale), IM_COL32(230, 190, 90, 255));
	}
}
} // namespace app
