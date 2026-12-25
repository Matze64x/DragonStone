#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "game/game.hpp"
#include "game/packets.hpp"
#include "net/client.hpp"
#include "net/host.hpp"

namespace coop
{
// Lets several machines play one game. Each of them runs the whole Game. The host tells what everybody does in each tick, so that all games stay the same, which is checked every second. If one isn't
// the same anymore, or if somebody comes or goes, all of them go on from a snapshot of the host's game as soon as nothing happens that can't be in it, such as a fight.
//
// In every frame, call update(). Whenever the game has entered a level that it asked for, call set_entered(). Before a tick, get the inputs of everybody with take_tick(), and call report() after it.
class SharedGame
{
public:
	// Hosts a game; only_here is for trying it out on one machine. Throws a std::runtime_error if the port can't be used.
	SharedGame(net::Rules rules, const std::string& name, uint16_t port, bool only_here = false);
	// Joins one with a hero. Whoever comes again with the same key gets the place back that is still there, or at least the hero that was lost with the connection.
	SharedGame(net::Rules rules, const std::string& name, const std::string& address, const rpg::Hero& hero, uint64_t key = 0);

	bool is_host() const { return host.has_value(); }
	uint16_t get_port() const { return host ? host->get_port() : uint16_t(0); }
	bool is_connecting() const { return client && client->get_state() == net::Client::State::Connecting; }
	// that it is over for this machine, and why
	bool is_closed() const { return client && client->get_state() == net::Client::State::Closed; }
	const std::string& get_error() const { return client ? client->get_error() : no_error; }
	// how long this client has been without a connection, if it is; it tries to get it back
	std::optional<float> get_lost_seconds() const { return client ? client->get_lost_seconds() : std::nullopt; }
	void lose_connection() { client->lose_connection(); }

	// The game is null while a client has none.
	void update(game::Game* game);
	// For a client: a new state that its game has to load, or the first one, for which it has to be made.
	std::optional<game::Snapshot> take_snapshot() { return std::exchange(snapshot, std::nullopt); }
	// For the host: all go on from a saved game, with the heroes that the others have now.
	void restart(game::Game& game, game::SaveData save);
	void set_entered(const game::Game& game);
	// Which hero belongs to this machine. Only changes with a snapshot.
	std::size_t get_own_hero() const { return own_hero; }
	// by hero
	const std::vector<std::string>& get_hero_names() const { return hero_names; }

	// What everybody does in the next tick; nothing if there can't be one yet. Only the host uses its own input here.
	std::optional<std::vector<game::PlayerInput>> take_tick(const game::PlayerInput& own_input);
	// for clients: how many ticks have arrived but haven't been taken
	std::size_t get_waiting_tick_count() const { return client ? client->get_waiting_tick_count() : 0; }
	// for clients
	void send_input(const game::PlayerInput& input);
	// what a client has sent and hasn't come back in a tick yet, so that its own hero can already move
	const std::deque<std::pair<uint32_t, game::PlayerInput>>& get_pending_inputs() const { return pending_inputs; }
	void report(const game::Game& game);

	// why nothing happens at the moment; empty if it does
	std::string get_waiting_text() const;
	// whom the others wait for until they can join
	std::vector<std::string> get_newcomer_names() const;
	void send_chat(const std::string& text);
	// For the host: everybody else, also those who still wait, with their numbers.
	std::vector<std::pair<uint32_t, std::string>> get_guests() const;
	// For the host: that one can't come back while this game is open. Does nothing if somebody else has the number by now.
	void remove_guest(uint32_t player, const std::string& name);
	// what people and the game said since the last time
	std::vector<std::string> take_lines() { return std::exchange(lines, {}); }
	// how often everybody went on from a snapshot, and how often that was because of a difference
	uint64_t get_share_count() const { return share_count; }
	uint64_t get_difference_count() const { return difference_count; }

private:
	// for the host: a hero in the game
	struct Seat
	{
		uint32_t player = 0;
		// has left; the hero stays until the next snapshot
		bool is_gone = false;
		// without saying goodbye
		bool was_lost = false;
		// has started the program again and waits for the next snapshot
		bool is_coming_back = false;
		std::deque<std::pair<uint32_t, game::PlayerInput>> inputs;
		game::PlayerInput last_input;
		uint32_t last_number = 0;
		// for how many ticks nothing has arrived
		int missing_ticks = 0;
	};

	std::optional<net::Host> host;
	std::optional<net::Client> client;
	std::string no_error;
	std::vector<std::string> lines;
	std::vector<std::string> hero_names;
	std::size_t own_hero = 0;
	// since the last snapshot
	uint64_t tick_count = 0;
	// it has been taken, but its level hasn't been entered yet
	bool is_loading = false;
	uint64_t share_count = 0;
	uint64_t difference_count = 0;

	// of the host
	std::vector<Seat> seats{Seat{}};
	std::vector<std::pair<uint32_t, rpg::Hero>> newcomers;
	// by player, see net::Hello
	std::map<uint32_t, uint64_t> keys;
	// of those whose connection was lost for good, by their keys
	std::map<uint64_t, rpg::Hero> lost_heroes;
	bool wants_to_share = false;
	std::optional<uint64_t> loaded_checksum;
	bool are_all_loaded = false;
	// until all of them are in the new level
	bool waits_for_everybody = false;

	// of a client
	std::optional<game::Snapshot> snapshot;
	std::deque<std::pair<uint32_t, game::PlayerInput>> pending_inputs;
	uint32_t sent_count = 0;

	std::string get_name(uint32_t player) const;
	void add_line(const net::Chat& line);
	void handle(const net::Host::Event& event);
	bool is_blocked() const;
	game::PlayerInput take_input(Seat& seat);
	void share(game::Game& game, game::Snapshot shared);
	void take_place(const game::Snapshot& taken, uint32_t player);
};
} // namespace coop
