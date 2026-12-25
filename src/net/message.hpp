#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace net
{
// raise it whenever the messages change
constexpr uint32_t protocol_version = 2;
constexpr std::size_t max_player_count = 4;
constexpr std::size_t max_name_size = 24;
constexpr std::size_t max_chat_size = 200;
constexpr std::size_t max_hero_size = std::size_t(1) << 20;
constexpr std::size_t max_input_size = 1024;

using Bytes = std::vector<std::byte>;

// What has to be the same for all, as each machine runs the whole game.
struct Rules
{
	// of the program
	std::string version;
	// tells the game's files apart
	uint64_t files = 0;
	bool operator==(const Rules&) const = default;
};

// What the messages are, in both directions. What worlds, heroes and inputs consist of is up to whoever uses this. What comes from others is
// checked when it is read, but whether it makes sense in the game has to be checked there.

// the first one of a client
struct Hello
{
	uint32_t protocol = protocol_version;
	Rules rules;
	std::string name;
	Bytes hero;
	// Of the player's computer, always the same one. Who shows it gets the old place back; 0 for none.
	uint64_t key = 0;
	bool operator==(const Hello&) const = default;
};

// the client can't play; the connection ends
struct Refusal
{
	std::string reason;
	bool operator==(const Refusal&) const = default;
};

// who is there, whenever it changes
struct Lobby
{
	// by player; empty where there is nobody
	std::array<std::string, max_player_count> names;
	// who gets this
	uint32_t player = 0;
	// who comes back after losing the connection shows it
	uint64_t token = 0;
	bool operator==(const Lobby&) const = default;
};

struct Chat
{
	// clients don't have to fill it in
	uint32_t player = 0;
	std::string text;
	bool operator==(const Chat&) const = default;
};

// The whole state of the game. Everybody goes on from there, the host as well. That is how somebody joins, and how games that have become different are the same again.
struct World
{
	// counts them
	uint32_t number = 0;
	Bytes data;
	bool operator==(const World&) const = default;
};

// a client has got that far with a world; the checksum is that before its first tick
struct Loaded
{
	uint32_t world = 0;
	uint64_t checksum = 0;
	bool operator==(const Loaded&) const = default;
};

// what a client does
struct Input
{
	Bytes data;
	bool operator==(const Input&) const = default;
};

// what everybody does in the next tick
struct Tick
{
	Bytes data;
	bool operator==(const Tick&) const = default;
};

// how far a client is, now and then
struct Progress
{
	uint32_t world = 0;
	// since the beginning of that world
	uint64_t tick_count = 0;
	std::optional<uint64_t> checksum;
	bool operator==(const Progress&) const = default;
};

// that the other side is still there
struct Ping
{
	bool operator==(const Ping&) const = default;
};

// the first one of a client that has lost the connection
struct Resume
{
	uint32_t protocol = protocol_version;
	uint64_t token = 0;
	// what has arrived
	uint32_t world = 0;
	uint64_t tick_count = 0;
	bool operator==(const Resume&) const = default;
};

// the answer, before what is missing
struct Resumed
{
	bool operator==(const Resumed&) const = default;
};

// a client doesn't come back
struct Leave
{
	bool operator==(const Leave&) const = default;
};

using Message = std::variant<Hello, Refusal, Lobby, Chat, World, Loaded, Input, Tick, Progress, Ping, Resume, Resumed, Leave>;

std::vector<std::byte> write_message(const Message& message);
// throws a std::runtime_error if it isn't a message
Message read_message(std::span<const std::byte> data);

// without what can't be shown, and not too long
std::string clean_text(std::string text, std::size_t max_size);
} // namespace net
