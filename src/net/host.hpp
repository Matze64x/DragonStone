#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "net/connection.hpp"
#include "net/message.hpp"

namespace net
{
// The one that the others connect to; it is player 0. It decides what happens in each tick: it collects the inputs of everybody and sends them out together.
class Host
{
public:
	// Somebody wants to play. That one waits for the next world, which should have the hero.
	struct Joined
	{
		uint32_t player;
		Bytes hero;
		uint64_t key = 0;
	};
	// Somebody whose place still exists has started the program again, and waits for the next world.
	struct Rejoined
	{
		uint32_t player;
	};
	struct Left
	{
		uint32_t player;
		std::string name;
		// didn't come back in time
		bool was_lost = false;
	};
	// Somebody's connection is gone. The place is kept for a while.
	struct Lost
	{
		uint32_t player;
	};
	struct Returned
	{
		uint32_t player;
	};
	// Somebody's game isn't the same anymore. A new world repairs that; until then, it isn't reported again.
	struct Differed
	{
		uint32_t player;
		uint64_t tick_count;
	};
	using Event = std::variant<Joined, Rejoined, Left, Lost, Returned, Differed, Chat>;

	// see Listener
	Host(uint16_t port, Rules rules, std::string name, bool only_here = false);
	~Host();
	Host(const Host&) = delete;
	Host& operator=(const Host&) = delete;

	// has to be called often, also while nothing happens
	void update();
	std::vector<Event> take_events() { return std::exchange(events, {}); }
	uint16_t get_port() const { return listener.get_port(); }
	// by player; empty where there is nobody
	std::array<std::string, max_player_count> get_names() const;
	// optionally for good: nobody from the same address can join again
	void remove(uint32_t player, const std::string& reason, bool stays_out = false);

	// Everybody goes on from there. Ticks may only be sent once all have loaded it.
	void send_world(Bytes data);
	// The checksum is that of the own world before its first tick. Whoever has another one can't play.
	bool are_all_loaded(uint64_t checksum);
	// without those who have lost the connection, who can do it later
	std::vector<std::string> get_loading_names() const;

	// The next one of a player, in order; none if it hasn't arrived.
	std::optional<Bytes> take_input(uint32_t player);
	std::size_t get_waiting_input_count(uint32_t player) const;
	// what happens in the next tick, in all games
	void send_tick(Bytes data);
	// of the own world after so many ticks, to compare it with those of the others
	void add_checksum(uint64_t tick_count, uint64_t checksum);
	// how many ticks the slowest one is behind, and who that is
	struct Lag
	{
		uint64_t ticks = 0;
		uint32_t player = 0;
		std::string name;
		// without a connection
		bool is_away = false;
	};
	// optionally only of those with a connection, as the others get everything later
	Lag get_lag(bool includes_away = true) const;
	// it is an event here as well
	void send_chat(uint32_t player, const std::string& text);

private:
	using Clock = std::chrono::steady_clock;

	struct Peer
	{
		Connection connection;
		// none until it has said who it is
		std::optional<uint32_t> player;
		std::string name;
		uint64_t token = 0;
		uint64_t key = 0;
		// has got a world; before that, there is nothing to do but to wait
		bool is_playing = false;
		std::optional<uint64_t> loaded_checksum;
		uint64_t tick_count = 0;
		bool has_differed = false;
		std::deque<Bytes> inputs;
		// how long nothing came from it, in seconds
		float silence = 0.0f;
		// it only has to get the last message
		bool is_leaving = false;
		// removed at the end of the update
		bool is_gone = false;
		// how long the connection has been lost, in seconds
		std::optional<float> away_seconds;
	};

	Listener listener;
	Rules rules;
	std::string name;
	std::vector<Peer> peers;
	std::set<std::string> unwanted_addresses;
	uint32_t world_number = 0;
	// the message with the last one
	std::vector<std::byte> world;
	uint64_t sent_ticks = 0;
	// the messages of the last ones, as far as somebody may still need them
	std::deque<std::vector<std::byte>> history;
	// by the number of ticks, those that not everybody has confirmed yet
	std::map<uint64_t, uint64_t> checksums;
	std::vector<Event> events;
	Clock::time_point last_update = Clock::now();
	float seconds_until_ping = 0.0f;

	const Peer* find_peer(uint32_t player) const;
	void send(Peer& peer, const Message& message);
	void send_to_all(const Message& message);
	void send_lobby();
	void refuse(Peer& peer, const std::string& reason);
	void drop(Peer& peer);
	void leave(Peer& peer);
	void handle(Peer& peer, Message message);
	void welcome(Peer& peer, Hello hello);
	// into the place that it had before it was started again; returns whether there is one
	bool take_back(Peer& peer, const Hello& hello);
	void resume(Peer& peer, const Resume& wanted);
	void wait_for(Peer& peer, float seconds);
	void check(Peer& peer, const Progress& progress);
};
} // namespace net
