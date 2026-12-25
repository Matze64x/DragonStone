#include "coop/shared_game.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>

#include "formats/error.hpp"
#include "game/visitors.hpp"
#include "sim/simulation.hpp"

namespace coop
{
namespace
{
constexpr uint64_t ticks_between_checksums = sim::ticks_per_second;
constexpr uint64_t ticks_between_reports = sim::ticks_per_second / 10;
// how far the others can be behind until the host waits for them
constexpr uint64_t max_lag_ticks = 3 * sim::ticks_per_second;
// so many are always on their way
constexpr uint64_t usual_lag_ticks = sim::ticks_per_second / 4;
// Of a player. Beyond that, two are put together, or its hero would do everything later and later.
constexpr std::size_t max_waiting_inputs = 3;
// if nothing arrives, a hero goes on like that for a moment
constexpr int max_missing_ticks = sim::ticks_per_second / 4;

// what is done for as long as a key is held down
game::PlayerInput keep_held(const game::PlayerInput& input)
{
	game::PlayerInput held{.movement = input.movement};
	held.movement.jumps = false;
	return held;
}

// both in one tick; only possible if they don't have a command each
game::PlayerInput merge(const game::PlayerInput& first, game::PlayerInput second)
{
	second.movement.jumps |= first.movement.jumps;
	second.movement.attacks |= first.movement.attacks;
	second.interacts |= first.interacts;
	second.skips |= first.skips;
	if (!second.choice) second.choice = first.choice;
	if (!second.skill) second.skill = first.skill;
	if (!second.look) second.look = first.look;
	if (!second.command) second.command = first.command;
	return second;
}
} // namespace

SharedGame::SharedGame(net::Rules rules, const std::string& name, uint16_t port, bool only_here)
{
	host.emplace(port, std::move(rules), name, only_here);
	hero_names = {host->get_names()[0]};
	// nothing has to be loaded before somebody comes
	are_all_loaded = true;
}

SharedGame::SharedGame(net::Rules rules, const std::string& name, const std::string& address, const rpg::Hero& hero, uint64_t key)
{
	client.emplace(address, std::move(rules), name, game::write_hero(hero), key);
}

std::string SharedGame::get_name(uint32_t player) const
{
	const std::array<std::string, net::max_player_count> names = host ? host->get_names() : client->get_lobby().names;
	return player >= names.size() || names[player].empty() ? std::format("Player {}", player + 1) : names[player];
}

std::vector<std::pair<uint32_t, std::string>> SharedGame::get_guests() const
{
	std::vector<std::pair<uint32_t, std::string>> guests;
	if (!host) return guests;
	const std::array<std::string, net::max_player_count> names = host->get_names();
	for (std::size_t i = 1; i < names.size(); i++)
	{
		if (!names[i].empty()) guests.emplace_back(uint32_t(i), names[i]);
	}
	return guests;
}

void SharedGame::remove_guest(uint32_t player, const std::string& name)
{
	if (std::ranges::contains(get_guests(), std::pair(player, name))) host->remove(player, "The host has removed you from this game", true);
}

void SharedGame::add_line(const net::Chat& line)
{
	// those of the host already have its name, as the game itself also speaks for it
	lines.push_back(line.player == 0 ? line.text : get_name(line.player) + ": " + line.text);
}

void SharedGame::handle(const net::Host::Event& event)
{
	if (const net::Host::Joined* const joined = std::get_if<net::Host::Joined>(&event))
	{
		try
		{
			newcomers.emplace_back(joined->player, game::read_hero(joined->hero));
			keys[joined->player] = joined->key;
			// it has seen more than the one that was saved
			if (const auto lost = lost_heroes.find(joined->key); joined->key != 0 && lost != lost_heroes.end())
			{
				newcomers.back().second = std::move(lost->second);
				lost_heroes.erase(lost);
			}
			host->send_chat(0, get_name(joined->player) + " joins the game");
		}
		catch (const formats::FormatError&)
		{
			host->remove(joined->player, "Your hero can't be read");
		}
	}
	else if (const net::Host::Rejoined* const rejoined = std::get_if<net::Host::Rejoined>(&event))
	{
		for (Seat& seat : seats)
		{
			if (seat.player != rejoined->player) continue;
			seat.inputs.clear();
			seat.is_coming_back = wants_to_share = true;
		}
		host->send_chat(0, get_name(rejoined->player) + " is back");
	}
	else if (const net::Host::Left* const left = std::get_if<net::Host::Left>(&event))
	{
		if (std::erase_if(newcomers, [&](const auto& newcomer) { return newcomer.first == left->player; }) == 0)
		{
			for (Seat& seat : seats)
			{
				if (seat.player != left->player || seat.is_gone) continue;
				seat.is_gone = wants_to_share = true;
				seat.was_lost = left->was_lost;
			}
		}
		host->send_chat(0, left->name + " has left the game");
	}
	else if (const net::Host::Lost* const lost = std::get_if<net::Host::Lost>(&event))
	{
		for (Seat& seat : seats)
		{
			if (seat.player == lost->player) seat.inputs.clear();
		}
		host->send_chat(0, get_name(lost->player) + " has lost the connection");
	}
	else if (const net::Host::Returned* const returned = std::get_if<net::Host::Returned>(&event)) host->send_chat(0, get_name(returned->player) + " is back");
	else if (std::holds_alternative<net::Host::Differed>(event))
	{
		difference_count++;
		wants_to_share = true;
	}
	else if (const net::Chat* const line = std::get_if<net::Chat>(&event)) add_line(*line);
}

void SharedGame::update(game::Game* game)
{
	if (client)
	{
		client->update();
		for (const net::Chat& line : client->take_chats()) add_line(line);
		const std::optional<net::Bytes> world = client->take_world();
		if (!world) return;
		try
		{
			snapshot = game::read_snapshot(*world);
		}
		catch (const formats::FormatError&)
		{
			client->close("The host has sent a game that can't be read");
			return;
		}
		pending_inputs.clear();
		take_place(*snapshot, client->get_lobby().player);
		return;
	}
	host->update();
	for (const net::Host::Event& event : host->take_events()) handle(event);
	if (loaded_checksum && !are_all_loaded) are_all_loaded = host->are_all_loaded(*loaded_checksum);
	if (!game || is_loading || !are_all_loaded || (!wants_to_share && newcomers.empty())) return;
	uint32_t gone = 0;
	for (std::size_t i = 0; i < seats.size(); i++) gone |= uint32_t(seats[i].is_gone || seats[i].is_coming_back) << i;
	if (!game->can_share(gone)) return;
	for (auto& [player, hero] : newcomers) game->add_player(hero);
	std::vector<uint32_t> players;
	for (const Seat& seat : seats) players.push_back(seat.player);
	for (const auto& [player, hero] : newcomers) players.push_back(player);
	share(*game, game->take_snapshot(players));
}

void SharedGame::restart(game::Game& game, game::SaveData save)
{
	game::Snapshot shared{.save = std::move(save), .seed = game.get_seed(), .seats = {}};
	for (std::size_t i = 0; i < seats.size(); i++) shared.seats.push_back({.player = seats[i].player, .hero = i == 0 ? shared.save.heroes.at(0) : game.get_hero(i)});
	for (std::size_t i = 1; i < shared.seats.size(); i++) game::settle_items(shared.seats.front().hero, shared.seats[i].hero);
	for (const auto& [player, hero] : newcomers) shared.seats.push_back({.player = player, .hero = hero});
	share(game, std::move(shared));
}

void SharedGame::share(game::Game& game, game::Snapshot shared)
{
	const auto is_gone = [&](const game::Snapshot::Seat& seat) { return std::ranges::any_of(seats, [&](const Seat& other) { return other.is_gone && other.player == seat.player; }); };
	for (game::Snapshot::Seat& seat : shared.seats)
	{
		if (!is_gone(seat)) continue;
		game::hand_over(seat.hero, shared.seats.front().hero);
		const auto old = std::ranges::find(seats, seat.player, &Seat::player);
		if (const uint64_t key = keys[seat.player]; key != 0 && old->was_lost) lost_heroes[key] = seat.hero;
	}
	std::erase_if(shared.seats, is_gone);
	newcomers.clear();
	seats.clear();
	for (const game::Snapshot::Seat& seat : shared.seats) seats.push_back(Seat{.player = seat.player});
	wants_to_share = waits_for_everybody = false;
	are_all_loaded = false;
	loaded_checksum.reset();
	net::Bytes data = game::write_snapshot(shared);
	// exactly what the others get
	game::Snapshot own = game::read_snapshot(data);
	take_place(own, 0);
	host->send_world(std::move(data));
	game.load(std::move(own));
}

void SharedGame::take_place(const game::Snapshot& taken, uint32_t player)
{
	share_count++;
	is_loading = true;
	tick_count = 0;
	hero_names.clear();
	own_hero = 0;
	for (std::size_t i = 0; i < taken.seats.size(); i++)
	{
		if (taken.seats[i].player == player) own_hero = i;
		hero_names.push_back(get_name(taken.seats[i].player));
	}
}

void SharedGame::set_entered(const game::Game& game)
{
	if (std::exchange(is_loading, false))
	{
		const uint64_t checksum = game.get_checksum();
		if (client) client->send_loaded(checksum);
		else loaded_checksum = checksum;
	}
	else if (client) client->send_progress(tick_count, std::nullopt);
	else waits_for_everybody = true;
}

bool SharedGame::is_blocked() const
{
	const net::Host::Lag lag = host->get_lag(false);
	return is_loading || !are_all_loaded || lag.ticks > (waits_for_everybody ? usual_lag_ticks : max_lag_ticks);
}

game::PlayerInput SharedGame::take_input(Seat& seat)
{
	// nobody should wait for the answers of somebody who has left
	if (seat.is_gone || seat.is_coming_back) return {.skips = true, .choice = 0, .command = game::PlayerInput::Command{.kind = game::PlayerInput::Command::Kind::Agree}};
	try
	{
		while (const std::optional<net::Bytes> data = host->take_input(seat.player)) seat.inputs.push_back(game::read_input(*data));
	}
	catch (const formats::FormatError&)
	{
		host->remove(seat.player, "Your machine has sent something unknown");
	}
	if (seat.inputs.empty())
	{
		seat.missing_ticks++;
		return seat.missing_ticks <= max_missing_ticks ? keep_held(seat.last_input) : game::PlayerInput();
	}
	seat.missing_ticks = 0;
	game::PlayerInput input = std::move(seat.inputs.front().second);
	seat.last_number = seat.inputs.front().first;
	seat.inputs.pop_front();
	while (seat.inputs.size() > max_waiting_inputs && !(input.command && seat.inputs.front().second.command))
	{
		input = merge(input, std::move(seat.inputs.front().second));
		seat.last_number = seat.inputs.front().first;
		seat.inputs.pop_front();
	}
	seat.last_input = input;
	return input;
}

std::optional<std::vector<game::PlayerInput>> SharedGame::take_tick(const game::PlayerInput& own_input)
{
	game::Tick tick;
	if (host)
	{
		if (is_blocked()) return std::nullopt;
		waits_for_everybody = false;
		for (Seat& seat : seats)
		{
			game::PlayerInput input = seat.player == 0 ? own_input : take_input(seat);
			tick.seats.push_back({.input = std::move(input), .last_number = seat.last_number});
		}
		net::Bytes data = game::write_tick(tick);
		// what others get is only the same after it was written
		tick = game::read_tick(data);
		host->send_tick(std::move(data));
	}
	else
	{
		if (is_loading) return std::nullopt;
		const std::optional<net::Bytes> data = client->take_tick();
		if (!data) return std::nullopt;
		try
		{
			tick = game::read_tick(*data);
		}
		catch (const formats::FormatError&)
		{
			client->close("The host has sent something unknown");
			return std::nullopt;
		}
		if (own_hero < tick.seats.size())
		{
			while (!pending_inputs.empty() && pending_inputs.front().first <= tick.seats[own_hero].last_number) pending_inputs.pop_front();
		}
	}
	tick_count++;
	std::vector<game::PlayerInput> inputs;
	for (game::Tick::Seat& seat : tick.seats) inputs.push_back(std::move(seat.input));
	return inputs;
}

void SharedGame::send_input(const game::PlayerInput& input)
{
	// nobody would get it
	if (!client || is_loading || client->get_lost_seconds()) return;
	sent_count++;
	client->send_input(game::write_input(sent_count, input));
	pending_inputs.emplace_back(sent_count, input);
	// some have been lost with a connection
	constexpr std::size_t max_pending = sim::ticks_per_second;
	if (pending_inputs.size() > max_pending) pending_inputs.pop_front();
}

void SharedGame::report(const game::Game& game)
{
	const bool has_checksum = tick_count % ticks_between_checksums == 0;
	if (host && has_checksum) host->add_checksum(tick_count, game.get_checksum());
	if (client && tick_count % ticks_between_reports == 0) client->send_progress(tick_count, has_checksum ? std::optional(game.get_checksum()) : std::nullopt);
}

std::vector<std::string> SharedGame::get_newcomer_names() const
{
	std::vector<std::string> names;
	for (const auto& [player, hero] : newcomers) names.push_back(get_name(player));
	return names;
}

std::string SharedGame::get_waiting_text() const
{
	if (client)
	{
		if (client->get_lost_seconds()) return "The connection is lost. Trying to get it back...";
		if (client->get_state() == net::Client::State::Connecting) return "Connecting...";
		return client->get_state() == net::Client::State::Waiting ? "You join as soon as nobody fights or talks" : "";
	}
	if (is_loading || !is_blocked()) return "";
	std::string names;
	for (const std::string& name : host->get_loading_names()) names += (names.empty() ? "" : ", ") + name;
	if (names.empty()) names = host->get_lag(false).name;
	return "Waiting for " + (names.empty() ? std::string("the others") : names);
}

void SharedGame::send_chat(const std::string& text)
{
	if (client) client->send_chat(text);
	else if (const std::string clean = net::clean_text(text, net::max_chat_size); !clean.empty()) host->send_chat(0, get_name(0) + ": " + clean);
}
} // namespace coop
