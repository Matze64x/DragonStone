#include "net/host.hpp"

#include <algorithm>
#include <random>
#include <stdexcept>
#include <utility>

namespace net
{
namespace
{
constexpr float ping_interval = 1.0f;
// loading takes a while, during which nothing is sent
constexpr float max_loading_silence = 120.0f;
constexpr float max_silence = 20.0f;
// until the others go on alone
constexpr float max_away = 60.0f;
// for the last message, or until somebody says who it is
constexpr float max_visit = 5.0f;
constexpr std::size_t max_peer_count = 8;
// about two seconds; whoever sends more loses the rest
constexpr std::size_t max_waiting_inputs = 120;
// if this machine itself did something else, it isn't the others' fault
constexpr float max_update_seconds = 0.25f;
} // namespace

Host::Host(uint16_t port, Rules new_rules, std::string new_name, bool only_here) : listener(port, only_here), rules(std::move(new_rules)), name(clean_text(std::move(new_name), max_name_size))
{
	rules.version = clean_text(std::move(rules.version), max_name_size);
}

Host::~Host()
{
	for (Peer& peer : peers)
	{
		if (peer.player) send(peer, Refusal{.reason = "The host has left"});
		peer.connection.finish();
	}
	const Clock::time_point end = Clock::now() + max_goodbye;
	for (Peer& peer : peers) peer.connection.wait_for_end(end);
}

const Host::Peer* Host::find_peer(uint32_t player) const
{
	const auto peer = std::ranges::find(peers, std::optional(player), &Peer::player);
	return peer == peers.end() ? nullptr : &*peer;
}

void Host::send(Peer& peer, const Message& message)
{
	peer.connection.send(write_message(message));
}

void Host::send_to_all(const Message& message)
{
	const std::vector<std::byte> data = write_message(message);
	for (Peer& peer : peers)
	{
		if (peer.player) peer.connection.send(data);
	}
}

void Host::update()
{
	const Clock::time_point now = Clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - last_update).count(), max_update_seconds);
	last_update = now;
	while (std::optional<Connection> connection = listener.accept())
	{
		if (peers.size() < max_peer_count) peers.push_back(Peer{.connection = std::move(*connection)});
	}
	for (std::size_t i = 0; i < peers.size(); i++)
	{
		Peer& peer = peers[i];
		peer.connection.update();
		peer.silence += seconds;
		while (!peer.is_leaving && !peer.is_gone)
		{
			const std::optional<std::vector<std::byte>> data = peer.connection.take_message();
			if (!data) break;
			peer.silence = 0.0f;
			try
			{
				handle(peer, read_message(*data));
			}
			catch (const std::runtime_error&)
			{
				// whoever sends something else isn't the game
				drop(peer);
			}
		}
		// nobody reads them anymore
		while (peer.is_leaving && peer.connection.take_message()) {}
		const float limit = peer.is_leaving || !peer.player ? max_visit : peer.is_playing && !peer.loaded_checksum ? max_loading_silence : max_silence;
		if (peer.is_gone || (peer.connection.is_open() && peer.silence <= limit)) continue;
		if (peer.is_playing && peer.player) wait_for(peer, seconds);
		else drop(peer);
	}
	std::erase_if(peers, [](const Peer& peer) { return peer.is_gone; });
	seconds_until_ping -= seconds;
	if (seconds_until_ping <= 0.0f)
	{
		seconds_until_ping = ping_interval;
		send_to_all(Ping());
	}
}

void Host::wait_for(Peer& peer, float seconds)
{
	if (!peer.away_seconds)
	{
		peer.connection.close();
		peer.inputs.clear();
		peer.away_seconds = 0.0f;
		events.push_back(Lost{.player = *peer.player});
	}
	*peer.away_seconds += seconds;
	if (*peer.away_seconds > max_away) drop(peer);
}

void Host::leave(Peer& peer)
{
	peer.is_leaving = true;
	const std::optional<uint32_t> player = std::exchange(peer.player, std::nullopt);
	if (!player) return;
	events.push_back(Left{.player = *player, .name = peer.name, .was_lost = peer.away_seconds.has_value()});
	send_lobby();
}

// It stays in the list until the end of the update.
void Host::drop(Peer& peer)
{
	peer.connection.close();
	peer.is_gone = true;
	leave(peer);
}

void Host::refuse(Peer& peer, const std::string& reason)
{
	send(peer, Refusal{.reason = reason});
	peer.connection.update();
	peer.silence = 0.0f;
	leave(peer);
}

void Host::handle(Peer& peer, Message message)
{
	if (Hello* const hello = std::get_if<Hello>(&message))
	{
		if (peer.player) throw std::runtime_error("Somebody said hello twice");
		welcome(peer, std::move(*hello));
		return;
	}
	if (const Resume* const wanted = std::get_if<Resume>(&message))
	{
		if (peer.player) throw std::runtime_error("Somebody has come back twice");
		resume(peer, *wanted);
		return;
	}
	if (!peer.player) throw std::runtime_error("Somebody didn't say hello");
	if (std::holds_alternative<Leave>(message)) drop(peer);
	else if (const Chat* const chat = std::get_if<Chat>(&message))
	{
		if (!chat->text.empty()) send_chat(*peer.player, chat->text);
	}
	else if (const Loaded* const loaded = std::get_if<Loaded>(&message))
	{
		if (!peer.is_playing || loaded->world > world_number) throw std::runtime_error("Somebody has loaded something else");
		// another one may already be on its way
		if (loaded->world == world_number) peer.loaded_checksum = loaded->checksum;
	}
	else if (Input* const input = std::get_if<Input>(&message))
	{
		if (peer.loaded_checksum && peer.inputs.size() < max_waiting_inputs) peer.inputs.push_back(std::move(input->data));
	}
	else if (const Progress* const progress = std::get_if<Progress>(&message)) check(peer, *progress);
	else if (!std::holds_alternative<Ping>(message)) throw std::runtime_error("This is not for the host");
}

void Host::welcome(Peer& peer, Hello hello)
{
	if (unwanted_addresses.contains(peer.connection.get_address())) return refuse(peer, "The host has removed you from this game");
	if (hello.protocol != protocol_version || hello.rules.version != rules.version) return refuse(peer, "The host has another version of the program. Both need the same one.");
	if (hello.rules.files != rules.files) return refuse(peer, "The host has other game files. Both need the same edition of the game.");
	if (take_back(peer, hello)) return;
	uint32_t player = 1;
	while (player < max_player_count && find_peer(player)) player++;
	if (player == max_player_count) return refuse(peer, "There is no room for another player");
	std::random_device random;
	peer.player = player;
	peer.name = hello.name.empty() ? "Player " + std::to_string(player + 1) : std::move(hello.name);
	peer.token = uint64_t(random()) << 32 | random();
	peer.key = hello.key;
	events.push_back(Joined{.player = player, .hero = std::move(hello.hero), .key = hello.key});
	send_lobby();
}

bool Host::take_back(Peer& peer, const Hello& hello)
{
	const auto old = std::ranges::find_if(peers, [&](const Peer& other) { return other.player && other.key == hello.key; });
	if (hello.key == 0 || old == peers.end()) return false;
	// that program doesn't exist anymore, even if nobody has noticed it yet
	const bool was_playing = old->is_playing;
	peer.player = std::exchange(old->player, std::nullopt);
	old->connection.close();
	old->is_leaving = old->is_gone = true;
	std::random_device random;
	peer.name = hello.name.empty() ? "Player " + std::to_string(*peer.player + 1) : hello.name;
	peer.token = uint64_t(random()) << 32 | random();
	peer.key = hello.key;
	// whoever hasn't got a world yet is still expected anyway
	if (was_playing) events.push_back(Rejoined{.player = *peer.player});
	send_lobby();
	return true;
}

void Host::resume(Peer& peer, const Resume& wanted)
{
	const auto seat = std::ranges::find_if(peers, [&](const Peer& other) { return other.player && other.token == wanted.token; });
	if (wanted.protocol != protocol_version || seat == peers.end() || !seat->is_playing) return refuse(peer, "The others have gone on without you");
	// the old one may only seem to work
	seat->connection = std::move(peer.connection);
	seat->silence = 0.0f;
	seat->inputs.clear();
	peer.is_gone = true;
	if (std::exchange(seat->away_seconds, std::nullopt)) events.push_back(Returned{.player = *seat->player});
	send(*seat, Resumed());
	send_lobby();
	uint64_t missing = 0;
	if (wanted.world == world_number)
	{
		if (wanted.tick_count > sent_ticks || sent_ticks - wanted.tick_count > history.size()) return refuse(*seat, "The others have gone on without you");
		missing = sent_ticks - wanted.tick_count;
	}
	else
	{
		seat->connection.send(world);
		missing = history.size();
	}
	for (std::size_t i = history.size() - std::size_t(missing); i < history.size(); i++) seat->connection.send(history[i]);
}

void Host::check(Peer& peer, const Progress& progress)
{
	if (progress.world != world_number) return;
	if (progress.tick_count > sent_ticks || progress.tick_count < peer.tick_count) throw std::runtime_error("Somebody is somewhere else");
	peer.tick_count = progress.tick_count;
	if (!progress.checksum || peer.has_differed) return;
	const auto own = checksums.find(progress.tick_count);
	if (own == checksums.end() || own->second == *progress.checksum) return;
	peer.has_differed = true;
	events.push_back(Differed{.player = *peer.player, .tick_count = progress.tick_count});
}

void Host::send_lobby()
{
	Lobby lobby{.names = get_names()};
	for (Peer& peer : peers)
	{
		if (!peer.player) continue;
		lobby.player = *peer.player;
		lobby.token = peer.token;
		send(peer, lobby);
	}
}

std::array<std::string, max_player_count> Host::get_names() const
{
	std::array<std::string, max_player_count> names;
	names[0] = name.empty() ? "Player 1" : name;
	for (const Peer& peer : peers)
	{
		if (peer.player) names[*peer.player] = peer.name;
	}
	return names;
}

void Host::remove(uint32_t player, const std::string& reason, bool stays_out)
{
	const auto peer = std::ranges::find(peers, std::optional(player), &Peer::player);
	if (peer == peers.end()) return;
	if (stays_out && !peer->connection.get_address().empty()) unwanted_addresses.insert(peer->connection.get_address());
	refuse(*peer, reason);
}

void Host::send_world(Bytes data)
{
	world = write_message(World{.number = ++world_number, .data = std::move(data)});
	sent_ticks = 0;
	history.clear();
	checksums.clear();
	for (Peer& peer : peers)
	{
		if (!peer.player) continue;
		peer.is_playing = true;
		peer.loaded_checksum.reset();
		peer.tick_count = 0;
		peer.has_differed = false;
		peer.inputs.clear();
		// whoever is away gets it afterwards
		if (!peer.away_seconds) peer.connection.send(world);
	}
}

bool Host::are_all_loaded(uint64_t checksum)
{
	for (Peer& peer : peers)
	{
		if (peer.player && peer.loaded_checksum && *peer.loaded_checksum != checksum && sent_ticks == 0) refuse(peer, "Your game isn't the same as the host's, although it should be. This is a bug.");
	}
	return get_loading_names().empty();
}

std::vector<std::string> Host::get_loading_names() const
{
	std::vector<std::string> names;
	for (const Peer& peer : peers)
	{
		if (peer.player && peer.is_playing && !peer.loaded_checksum && !peer.away_seconds) names.push_back(peer.name);
	}
	return names;
}

std::optional<Bytes> Host::take_input(uint32_t player)
{
	const auto peer = std::ranges::find(peers, std::optional(player), &Peer::player);
	if (peer == peers.end() || peer->inputs.empty()) return std::nullopt;
	Bytes input = std::move(peer->inputs.front());
	peer->inputs.pop_front();
	return input;
}

std::size_t Host::get_waiting_input_count(uint32_t player) const
{
	const Peer* const peer = find_peer(player);
	return peer ? peer->inputs.size() : 0;
}

void Host::send_tick(Bytes data)
{
	sent_ticks++;
	history.push_back(write_message(Tick{.data = std::move(data)}));
	uint64_t needed = 0;
	for (Peer& peer : peers)
	{
		if (!peer.player || !peer.is_playing) continue;
		if (!peer.away_seconds) peer.connection.send(history.back());
		// whoever comes back has at least those that it has told about
		needed = std::max(needed, sent_ticks - peer.tick_count);
	}
	while (history.size() > needed) history.pop_front();
}

void Host::add_checksum(uint64_t tick_count, uint64_t checksum)
{
	checksums.emplace(tick_count, checksum);
	// what everybody has passed isn't needed anymore
	uint64_t last = tick_count;
	for (const Peer& peer : peers)
	{
		if (peer.player && peer.is_playing) last = std::min(last, peer.tick_count);
	}
	checksums.erase(checksums.begin(), checksums.lower_bound(last));
}

Host::Lag Host::get_lag(bool includes_away) const
{
	Lag lag;
	for (const Peer& peer : peers)
	{
		if (peer.away_seconds && !includes_away) continue;
		if (peer.player && peer.is_playing && sent_ticks - peer.tick_count > lag.ticks) lag = {.ticks = sent_ticks - peer.tick_count, .player = *peer.player, .name = peer.name, .is_away = peer.away_seconds.has_value()};
	}
	return lag;
}

void Host::send_chat(uint32_t player, const std::string& text)
{
	const Chat chat{.player = player, .text = clean_text(text, max_chat_size)};
	send_to_all(chat);
	events.push_back(chat);
}
} // namespace net
