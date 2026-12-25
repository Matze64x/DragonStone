#include "net/client.hpp"

#include <algorithm>
#include <stdexcept>

namespace net
{
namespace
{
constexpr float ping_interval = 1.0f;
// before the first tick, the host also loads the game
constexpr float max_loading_silence = 120.0f;
// The host tells every second that it is there, except while it loads a level.
constexpr float max_silence = 25.0f;
constexpr float max_update_seconds = 0.25f;
constexpr float seconds_between_attempts = 1.0f;
// a little longer than the host keeps the place
constexpr float max_lost_seconds = 65.0f;
} // namespace

Client::Client(std::string_view address, Rules rules, std::string name, Bytes hero, uint64_t key) : address(address), connector(std::in_place, address), hello{.rules = std::move(rules), .name = clean_text(std::move(name), max_name_size), .hero = std::move(hero), .key = key} {}

Client::~Client()
{
	close("");
}

void Client::send(const Message& message)
{
	if (connection) connection->send(write_message(message));
}

void Client::close(std::string reason)
{
	if (state == State::Closed) return;
	state = State::Closed;
	error = std::move(reason);
	lost_seconds.reset();
	connector.reset();
	if (!connection) return;
	send(Leave());
	connection->finish();
	connection->wait_for_end(std::chrono::steady_clock::now() + max_goodbye);
}

void Client::lose_connection()
{
	connection.reset();
	if (state != State::Game) return close("The host is gone");
	if (!lost_seconds) lost_seconds = 0.0f;
	seconds_until_attempt = 0.0f;
}

bool Client::connect(float seconds)
{
	if (connection) return true;
	if (lost_seconds)
	{
		*lost_seconds += seconds;
		if (*lost_seconds > max_lost_seconds)
		{
			close("The connection to the host is lost");
			return false;
		}
		seconds_until_attempt -= seconds;
		if (!connector && seconds_until_attempt <= 0.0f) connector.emplace(address);
	}
	if (!connector || !connector->is_done()) return false;
	connection = connector->take();
	const std::string problem = connector->get_error();
	connector.reset();
	silence = 0.0f;
	if (!connection)
	{
		if (lost_seconds) seconds_until_attempt = seconds_between_attempts;
		else close(problem);
		return false;
	}
	if (lost_seconds) send(Resume{.token = lobby.token, .world = world_number, .tick_count = received_ticks});
	else send(hello);
	return true;
}

void Client::update()
{
	const Clock::time_point now = Clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - last_update).count(), max_update_seconds);
	last_update = now;
	if (state == State::Closed || !connect(seconds)) return;
	seconds_until_ping -= seconds;
	if (seconds_until_ping <= 0.0f && !lost_seconds)
	{
		seconds_until_ping = ping_interval;
		send(Ping());
	}
	connection->update();
	silence += seconds;
	while (state != State::Closed)
	{
		const std::optional<std::vector<std::byte>> data = connection->take_message();
		if (!data) break;
		silence = 0.0f;
		try
		{
			handle(read_message(*data));
		}
		catch (const std::runtime_error&)
		{
			close("The host has sent something unknown");
		}
	}
	if (state == State::Closed) return;
	const float limit = received_ticks == 0 ? max_loading_silence : max_silence;
	if (!connection->is_open() || silence > limit) lose_connection();
}

void Client::send_loaded(uint64_t checksum)
{
	// a newer one has already come
	if (world) return;
	loaded_checksum = checksum;
	if (!lost_seconds) send(Loaded{.world = world_number, .checksum = checksum});
}

void Client::send_input(Bytes data)
{
	if (!lost_seconds) send(Input{.data = std::move(data)});
}

void Client::send_progress(uint64_t tick_count, std::optional<uint64_t> checksum)
{
	if (world) return;
	progress = {.world = world_number, .tick_count = tick_count, .checksum = checksum};
	if (!lost_seconds) send(progress);
}

void Client::handle(Message message)
{
	if (const Refusal* const refusal = std::get_if<Refusal>(&message)) close(refusal->reason);
	else if (Lobby* const new_lobby = std::get_if<Lobby>(&message))
	{
		lobby = std::move(*new_lobby);
		if (state == State::Connecting) state = State::Waiting;
	}
	else if (Chat* const chat = std::get_if<Chat>(&message)) chats.push_back(std::move(*chat));
	else if (World* const new_world = std::get_if<World>(&message))
	{
		if (state == State::Connecting) throw std::runtime_error("The host didn't say hello");
		state = State::Game;
		world = std::move(new_world->data);
		world_number = new_world->number;
		loaded_checksum.reset();
		// they are over
		ticks.clear();
		received_ticks = 0;
		progress = {.world = world_number};
	}
	else if (Tick* const tick = std::get_if<Tick>(&message))
	{
		if (state != State::Game) throw std::runtime_error("There is no game yet");
		ticks.push_back(std::move(tick->data));
		received_ticks++;
	}
	else if (std::holds_alternative<Resumed>(message))
	{
		if (!lost_seconds) throw std::runtime_error("Nothing was lost");
		lost_seconds.reset();
		// if there is a new world by now, the host ignores these
		if (loaded_checksum) send(Loaded{.world = world_number, .checksum = *loaded_checksum});
		send(progress);
	}
	else if (!std::holds_alternative<Ping>(message)) throw std::runtime_error("This is not for a client");
}

std::optional<Bytes> Client::take_tick()
{
	// the world comes first
	if (world || ticks.empty()) return std::nullopt;
	Bytes tick = std::move(ticks.front());
	ticks.pop_front();
	return tick;
}
} // namespace net
