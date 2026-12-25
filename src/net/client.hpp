#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net/connection.hpp"
#include "net/message.hpp"

namespace net
{
// Plays in the game of a Host. It only does what the host tells, tick by tick. If the connection is lost during the game, it tries to get it
// back, and nothing is missing then but what this player wanted to do meanwhile.
class Client
{
public:
	enum class State : uint8_t
	{
		Connecting,
		// until the first world comes
		Waiting,
		Game,
		Closed
	};

	// the key is Hello::key
	Client(std::string_view address, Rules rules, std::string name, Bytes hero, uint64_t key = 0);
	~Client();
	Client(const Client&) = delete;
	Client& operator=(const Client&) = delete;

	// has to be called often, also while nothing happens
	void update();
	State get_state() const { return state; }
	// for good
	void close(std::string reason);
	// why it is closed
	const std::string& get_error() const { return error; }
	// how long the connection has been lost while it still tries to get it back
	std::optional<float> get_lost_seconds() const { return lost_seconds; }
	// as if the network had failed, for tests
	void lose_connection();

	// who is there, and which one this is
	const Lobby& get_lobby() const { return lobby; }
	void send_chat(const std::string& text) { send(Chat{.text = clean_text(text, max_chat_size)}); }
	std::vector<Chat> take_chats() { return std::exchange(chats, {}); }

	// Once, when there is a new one. Has to be loaded before anything else; the ticks that come afterwards belong to it.
	std::optional<Bytes> take_world() { return std::exchange(world, std::nullopt); }
	void send_loaded(uint64_t checksum);
	void send_input(Bytes data);
	void send_progress(uint64_t tick_count, std::optional<uint64_t> checksum);
	// those that have arrived but haven't been taken
	std::size_t get_waiting_tick_count() const { return ticks.size(); }
	std::optional<Bytes> take_tick();

private:
	using Clock = std::chrono::steady_clock;

	std::string address;
	// while it connects
	std::optional<Connector> connector;
	std::optional<Connection> connection;
	Hello hello;
	State state = State::Connecting;
	std::string error;
	Lobby lobby;
	std::vector<Chat> chats;
	std::optional<Bytes> world;
	uint32_t world_number = 0;
	std::optional<uint64_t> loaded_checksum;
	std::deque<Bytes> ticks;
	// of this world
	uint64_t received_ticks = 0;
	// the last one
	Progress progress;
	std::optional<float> lost_seconds;
	float seconds_until_attempt = 0.0f;
	Clock::time_point last_update = Clock::now();
	float seconds_until_ping = 0.0f;
	float silence = 0.0f;

	void send(const Message& message);
	// returns whether there is a connection
	bool connect(float seconds);
	void handle(Message message);
};
} // namespace net
