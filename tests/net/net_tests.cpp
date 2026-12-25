#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "net/client.hpp"
#include "net/host.hpp"
#include "net/pacer.hpp"

namespace
{
const net::Rules rules{.version = "1.2.3", .files = 77};

net::Bytes to_bytes(std::string_view text)
{
	net::Bytes bytes;
	for (const char c : text) bytes.push_back(std::byte(c));
	return bytes;
}

struct Session
{
	// Windows would ask whether others may connect to the tests
	net::Host host{0, rules, "Anna", true};
	std::vector<std::unique_ptr<net::Client>> clients;
	std::vector<net::Host::Event> events;

	void add_client(const std::string& name, const net::Rules& own_rules = rules, uint64_t key = 0) { clients.push_back(std::make_unique<net::Client>("127.0.0.1:" + std::to_string(host.get_port()), own_rules, name, to_bytes("hero of " + name), key)); }
	// returns whether it became true
	bool wait_for(const std::function<bool()>& condition)
	{
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (std::chrono::steady_clock::now() < end)
		{
			host.update();
			for (net::Host::Event& event : host.take_events()) events.push_back(std::move(event));
			for (const std::unique_ptr<net::Client>& client : clients) client->update();
			if (condition()) return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return false;
	}
	bool are_all(net::Client::State state)
	{
		return wait_for([&] { return std::ranges::all_of(clients, [&](const auto& client) { return client->get_state() == state; }); });
	}
	// all load it
	bool begin(const std::string& world, uint64_t checksum)
	{
		host.send_world(to_bytes(world));
		for (const std::unique_ptr<net::Client>& client : clients)
		{
			std::optional<net::Bytes> data;
			if (!wait_for([&] { return (data = client->take_world()).has_value(); }) || *data != to_bytes(world)) return false;
			client->send_loaded(checksum);
		}
		return wait_for([&] { return host.are_all_loaded(checksum); });
	}
	template<class Event>
	std::ptrdiff_t count() const { return std::ranges::count_if(events, [](const net::Host::Event& event) { return std::holds_alternative<Event>(event); }); }
};
} // namespace

TEST_CASE("messages can be read again, and damaged ones are rejected")
{
	const std::vector<net::Message> messages{
		net::Hello{.rules = rules, .name = "Anna", .hero = to_bytes("hero"), .key = 5}, net::Refusal{.reason = "full"}, net::Lobby{.names = {"Anna", "", "Ben"}, .player = 3, .token = 0xfedcba9876543210}, net::Chat{.player = 2, .text = "hello"},
		net::World{.number = 3, .data = to_bytes("world")}, net::Loaded{.world = 3, .checksum = 0x123456789abcdef0}, net::Input{.data = to_bytes("walk")}, net::Tick{.data = to_bytes("both walk")},
		net::Progress{.world = 3, .tick_count = 400, .checksum = 77}, net::Progress{.world = 3, .tick_count = 400, .checksum = std::nullopt}, net::Ping(), net::Resume{.token = 99, .world = 3, .tick_count = 1200}, net::Resumed(), net::Leave()
	};
	for (const net::Message& message : messages)
	{
		const std::vector<std::byte> data = net::write_message(message);
		CHECK(net::read_message(data) == message);
		for (std::size_t size = 0; size < data.size(); size++) CHECK_THROWS_AS(net::read_message(std::span(data).first(size)), std::runtime_error);
		std::vector<std::byte> longer = data;
		longer.push_back(std::byte(0));
		CHECK_THROWS_AS(net::read_message(longer), std::runtime_error);
		// anything may arrive, but nothing else may happen
		for (std::size_t i = 0; i < data.size(); i++)
		{
			std::vector<std::byte> damaged = data;
			damaged[i] ^= std::byte(0xff);
			try
			{
				net::read_message(damaged);
			}
			catch (const std::runtime_error&) {}
		}
	}
	CHECK_THROWS_AS(net::read_message(std::vector<std::byte>{std::byte(200)}), std::runtime_error);
	CHECK_THROWS_AS(net::read_message(net::write_message(net::Input{.data = net::Bytes(net::max_input_size + 1)})), std::runtime_error);
}

TEST_CASE("texts from others are cleaned")
{
	CHECK(net::clean_text("a\nb\x7f\x01", 10) == "ab");
	CHECK(net::clean_text("abcdef", 3) == "abc");
	// not half a character
	CHECK(net::clean_text("ab\xc3\xa4", 3) == "ab");
}

TEST_CASE("addresses can have a port")
{
	const auto check = [](std::string_view text, std::string_view host, uint16_t port)
	{
		const std::optional<net::Address> address = net::parse_address(text);
		REQUIRE(address);
		CHECK(address->host == host);
		CHECK(address->port == port);
	};
	check(" 100.101.2.3 ", "100.101.2.3", net::default_port);
	check("anna-pc:1234", "anna-pc", 1234);
	check("[fd7a::1]:99", "fd7a::1", 99);
	for (const std::string_view wrong : {"", "a b", "host:", "host:0", "host:70000", "[::1"}) CHECK_FALSE(net::parse_address(wrong));
}

TEST_CASE("people join with their heroes, and only so many")
{
	Session session;
	session.add_client("Ben");
	REQUIRE(session.are_all(net::Client::State::Waiting));
	session.add_client("");
	session.add_client("Cleo");
	REQUIRE(session.are_all(net::Client::State::Waiting));
	REQUIRE(session.count<net::Host::Joined>() == 3);
	CHECK(std::get<net::Host::Joined>(session.events[0]).hero == to_bytes("hero of Ben"));
	CHECK(session.clients[0]->get_lobby().player == 1);
	CHECK(session.clients[0]->get_lobby().names[0] == "Anna");
	CHECK(session.host.get_names()[1] == "Ben");

	session.add_client("Dora");
	REQUIRE(session.wait_for([&] { return session.clients[3]->get_state() == net::Client::State::Closed; }));
	CHECK_FALSE(session.clients[3]->get_error().empty());

	session.clients[0]->send_chat("hello");
	REQUIRE(session.wait_for([&] { return session.count<net::Chat>() == 1; }));

	// the place is free again
	session.clients[0]->close("");
	REQUIRE(session.wait_for([&] { return session.count<net::Host::Left>() == 1; }));
	CHECK(session.host.get_names()[1].empty());
}

TEST_CASE("whoever has another version or other files can't join")
{
	Session session;
	session.add_client("Ben", {.version = "1.2.4", .files = 77});
	session.add_client("Cleo", {.version = "1.2.3", .files = 78});
	REQUIRE(session.are_all(net::Client::State::Closed));
	CHECK(session.clients[0]->get_error() != session.clients[1]->get_error());
	CHECK(session.count<net::Host::Joined>() == 0);
}

TEST_CASE("everybody gets the ticks, and somebody who differs gets a new world")
{
	Session session;
	session.add_client("Ben");
	REQUIRE(session.are_all(net::Client::State::Waiting));
	REQUIRE(session.begin("first", 5));
	net::Client& ben = *session.clients[0];
	ben.send_input(to_bytes("a"));
	ben.send_input(to_bytes("b"));
	REQUIRE(session.wait_for([&] { return session.host.get_waiting_input_count(1) == 2; }));
	CHECK(session.host.take_input(1) == to_bytes("a"));
	CHECK(session.host.take_input(1) == to_bytes("b"));
	CHECK_FALSE(session.host.take_input(1));

	session.host.send_tick(to_bytes("1"));
	session.host.add_checksum(1, 11);
	session.host.send_tick(to_bytes("2"));
	session.host.add_checksum(2, 12);
	CHECK(session.host.get_lag().ticks == 2);
	REQUIRE(session.wait_for([&] { return ben.get_waiting_tick_count() == 2; }));
	CHECK(ben.take_tick() == to_bytes("1"));
	ben.send_progress(1, 11);
	REQUIRE(session.wait_for([&] { return session.host.get_lag().ticks == 1; }));
	CHECK(session.count<net::Host::Differed>() == 0);
	ben.send_progress(2, 99);
	REQUIRE(session.wait_for([&] { return session.count<net::Host::Differed>() == 1; }));
	CHECK(ben.get_state() == net::Client::State::Game);

	// ticks of the old one that haven't been taken don't matter anymore
	REQUIRE(session.begin("second", 6));
	CHECK_FALSE(ben.take_tick());
	session.host.send_tick(to_bytes("3"));
	REQUIRE(session.wait_for([&] { return ben.get_waiting_tick_count() == 1; }));
	CHECK(ben.take_tick() == to_bytes("3"));
	ben.send_progress(1, 1);
	REQUIRE(session.wait_for([&] { return session.host.get_lag().ticks == 0; }));
}

TEST_CASE("somebody may join a game that runs")
{
	Session session;
	REQUIRE(session.begin("alone", 1));
	session.host.send_tick(to_bytes("1"));
	session.add_client("Ben");
	REQUIRE(session.are_all(net::Client::State::Waiting));
	// it doesn't hold up the others until there is a world for it
	CHECK(session.host.are_all_loaded(1));
	session.host.send_tick(to_bytes("2"));
	REQUIRE(session.begin("both", 2));
	session.host.send_tick(to_bytes("3"));
	REQUIRE(session.wait_for([&] { return session.clients[0]->get_waiting_tick_count() == 1; }));
	CHECK(session.clients[0]->take_tick() == to_bytes("3"));
}

TEST_CASE("nothing is missing after the connection was lost")
{
	Session session;
	session.add_client("Ben");
	REQUIRE(session.are_all(net::Client::State::Waiting));
	REQUIRE(session.begin("first", 5));
	net::Client& ben = *session.clients[0];
	session.host.send_tick(to_bytes("1"));
	REQUIRE(session.wait_for([&] { return ben.get_waiting_tick_count() == 1; }));
	ben.lose_connection();
	CHECK(ben.get_lost_seconds());
	session.host.send_tick(to_bytes("2"));
	SECTION("in the same world")
	{
		REQUIRE(session.wait_for([&] { return ben.get_waiting_tick_count() == 2; }));
		CHECK(ben.take_tick() == to_bytes("1"));
		CHECK(ben.take_tick() == to_bytes("2"));
	}
	SECTION("while a new world began")
	{
		session.host.send_world(to_bytes("second"));
		std::optional<net::Bytes> world;
		REQUIRE(session.wait_for([&] { return (world = ben.take_world()).has_value() && !ben.get_lost_seconds(); }));
		CHECK(*world == to_bytes("second"));
		CHECK_FALSE(ben.take_tick());
		ben.send_loaded(6);
		REQUIRE(session.wait_for([&] { return session.host.are_all_loaded(6); }));
	}
	CHECK_FALSE(ben.get_lost_seconds());
	CHECK(session.count<net::Host::Left>() == 0);
}

TEST_CASE("the pacer waits after a gap and catches up when it is far behind")
{
	constexpr float seconds_per_tick = 1.0f / 60.0f;
	net::Pacer pacer(seconds_per_tick);
	const float reserve = pacer.get_reserve();
	pacer.starve();
	CHECK(pacer.is_starved());
	CHECK(pacer.get_reserve() > reserve);
	CHECK(pacer.advance(0.01f, 0.0f, 0, 1) == 0.0f);
	CHECK(pacer.advance(0.01f, 0.0f, 30, 1) > 0.0f);
	float advanced = 0.0f;
	// it looks for a while before it changes its speed
	for (int i = 0; i < 200; i++) advanced += pacer.advance(0.01f, 0.0f, 100, 1);
	CHECK(advanced > 2.5f);
}

TEST_CASE("the host knows that somebody has left although it was just sending something")
{
	Session session;
	session.add_client("Ben");
	REQUIRE(session.are_all(net::Client::State::Waiting));
	REQUIRE(session.begin("world", 5));
	const std::unique_ptr<net::Client> client = std::move(session.clients[0]);
	session.clients.clear();
	{
		// it waits for the host
		const std::jthread leaving([&] { client->close(""); });
		for (int i = 0; i < 3; i++)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			session.host.send_tick({});
		}
		CHECK(session.wait_for([&] { return session.count<net::Host::Left>() == 1; }));
	}
	CHECK(session.count<net::Host::Lost>() == 0);
}

TEST_CASE("the port can be used again at once, but not by two at the same time")
{
	uint16_t port = 0;
	{
		Session session;
		port = session.host.get_port();
		session.add_client("Ben");
		REQUIRE(session.are_all(net::Client::State::Waiting));
		CHECK_THROWS_AS(net::Host(port, rules, "Cleo", true), std::runtime_error);
	}
	CHECK_NOTHROW(net::Host(port, rules, "Anna", true));
}

TEST_CASE("whoever the host removes for good can't come back")
{
	Session session;
	session.add_client("Ben");
	REQUIRE(session.are_all(net::Client::State::Waiting));
	REQUIRE(session.begin("world", 5));
	session.host.remove(1, "Go away", true);
	REQUIRE(session.are_all(net::Client::State::Closed));
	CHECK(session.clients[0]->get_error() == "Go away");
	CHECK(session.wait_for([&] { return session.count<net::Host::Left>() == 1; }));
	session.add_client("Ben");
	CHECK(session.are_all(net::Client::State::Closed));
	CHECK(session.count<net::Host::Joined>() == 1);
	CHECK(session.host.get_names()[1].empty());
}

TEST_CASE("somebody without a connection can be removed as well")
{
	Session session;
	session.add_client("Ben");
	REQUIRE(session.are_all(net::Client::State::Waiting));
	REQUIRE(session.begin("world", 5));
	session.clients[0]->lose_connection();
	session.clients.clear();
	REQUIRE(session.wait_for([&] { return session.count<net::Host::Lost>() == 1; }));
	CHECK(session.count<net::Host::Left>() == 0);
	session.host.remove(1, "Go away", true);
	CHECK(session.wait_for([&] { return session.count<net::Host::Left>() == 1; }));
	session.add_client("Ben");
	CHECK(session.are_all(net::Client::State::Closed));
	CHECK(session.count<net::Host::Joined>() == 1);
}

TEST_CASE("whoever starts the program again gets the old place back")
{
	constexpr uint64_t bens_key = 77;
	Session session;
	session.add_client("Ben", rules, bens_key);
	REQUIRE(session.are_all(net::Client::State::Waiting));
	REQUIRE(session.begin("world", 5));
	SECTION("although the host hasn't noticed anything yet")
	{
		// the old one is still there
		session.add_client("Ben", rules, bens_key);
		REQUIRE(session.wait_for([&] { return session.count<net::Host::Rejoined>() == 1; }));
		session.clients.erase(session.clients.begin());
	}
	SECTION("after losing the connection")
	{
		session.clients[0]->lose_connection();
		session.clients.clear();
		REQUIRE(session.wait_for([&] { return session.count<net::Host::Lost>() == 1; }));
		session.add_client("Ben", rules, bens_key);
		REQUIRE(session.wait_for([&] { return session.count<net::Host::Rejoined>() == 1; }));
	}
	CHECK(session.count<net::Host::Joined>() == 1);
	CHECK(session.count<net::Host::Left>() == 0);
	REQUIRE(session.are_all(net::Client::State::Waiting));
	CHECK(session.clients[0]->get_lobby().player == 1);
	// nobody waits for it, and it doesn't get ticks of a world that it doesn't have
	session.host.send_tick(to_bytes("tick"));
	CHECK(session.host.get_lag().ticks == 0);
	REQUIRE(session.begin("next world", 6));
	session.host.send_tick(to_bytes("another tick"));
	std::optional<net::Bytes> tick;
	REQUIRE(session.wait_for([&] { return (tick = session.clients[0]->take_tick()).has_value(); }));
	CHECK(*tick == to_bytes("another tick"));

	// somebody else is somebody else
	session.add_client("Ben", rules, 78);
	REQUIRE(session.wait_for([&] { return session.count<net::Host::Joined>() == 2; }));
}
