#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "coop/shared_game.hpp"
#include "formats/archive_writer.hpp"
#include "formats/game_files.hpp"
#include "game/test_game.hpp"
#include "model/texture_cache.hpp"
#include "world/level.hpp"

namespace
{
const net::Rules rules{.version = "1.2.3", .files = 42};

std::string make_two_levels(const TemporaryDirectory& directory)
{
	return directory.write("a.dv2", make_archive({
		{"Episodes\\Episode_1_Extended\\story\\story.div.osi", make_story()},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()},
		{"World\\City\\Main\\StaticMeshes.nif", make_level_file()}
	})).string();
}

// a program that takes part, on the same machine
struct Machine
{
	const formats::GameFiles& files;
	std::unique_ptr<coop::SharedGame> shared;
	std::unique_ptr<game::Game> game;
	std::unique_ptr<world::Level> level;
	game::PlayerInput input;
	uint64_t tick_count = 0;

	void enter()
	{
		model::TextureCache textures(files);
		std::unique_ptr<world::Level> next = std::make_unique<world::Level>(world::load_level(files, {}, world::Episode::EgoDraconis, game->get_level_request()->level_directory, textures));
		game->enter(*next);
		level = std::move(next);
		shared->set_entered(*game);
	}

	void run()
	{
		shared->update(game.get());
		if (std::optional<game::Snapshot> snapshot = shared->take_snapshot())
		{
			game = std::make_unique<game::Game>(files, game::Game::Setup{});
			game->load(std::move(*snapshot));
		}
		if (!game) return;
		if (game->get_level_request()) enter();
		// whoever asks something gets an answer
		if (game->get_message(shared->get_own_hero())) input.choice = 0;
		if (!shared->is_host()) shared->send_input(input);
		while (const std::optional<std::vector<game::PlayerInput>> inputs = shared->take_tick(input))
		{
			game->tick(*inputs);
			tick_count++;
			shared->report(*game);
			if (shared->is_host() || game->get_level_request()) break;
		}
		input = {.movement = {.direction = input.movement.direction}};
	}
};

// Until the condition is true, or for a few seconds.
template<class Condition>
bool run_until(std::vector<Machine*> machines, const Condition& condition)
{
	const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
	while (std::chrono::steady_clock::now() < end)
	{
		for (Machine* const machine : machines) machine->run();
		if (condition()) return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return false;
}
} // namespace

TEST_CASE("somebody joins a game, plays in it, is repaired, and leaves")
{
	const TemporaryDirectory directory;
	const formats::GameFiles files({make_two_levels(directory)});
	Machine host{.files = files, .shared = std::make_unique<coop::SharedGame>(rules, "Anna", uint16_t(0), true), .game = std::make_unique<game::Game>(files, game::Game::Setup{.seed = 77}), .level = {}, .input = {}};
	host.game->start(game::LevelRequest{.level_directory = "World/Valley/Main", .position = {0.05f, 0.05f, 0.1f}});
	host.enter();
	REQUIRE(run_until({&host}, [&] { return host.game->can_save(); }));

	rpg::Hero hero;
	hero.level = 7;
	hero.gold = 123;
	Machine guest{.files = files, .shared = std::make_unique<coop::SharedGame>(rules, "Ben", "127.0.0.1:" + std::to_string(host.shared->get_port()), hero), .game = {}, .level = {}, .input = {}};
	REQUIRE(run_until({&host, &guest}, [&] { return guest.tick_count > 30; }));
	CHECK(guest.shared->get_own_hero() == 1);
	CHECK(guest.shared->get_hero_names() == std::vector<std::string>{"Anna", "Ben"});
	REQUIRE(host.game->get_player_count() == 2);
	REQUIRE(guest.game->get_player_count() == 2);
	CHECK(host.game->get_hero(1).gold == 123);
	CHECK(guest.game->get_hero(1).level == 7);

	// what the guest does happens in both games
	const float start = host.game->get_simulation()->get_player(1).position.x;
	guest.input.movement.direction = {1.0f, 0.0f};
	CHECK(run_until({&host, &guest}, [&] { return std::abs(host.game->get_simulation()->get_player(1).position.x - start) > 0.02f; }));
	guest.input.movement.direction = {};
	guest.input.interacts = true;
	CHECK(run_until({&host, &guest}, [&] { return guest.shared->get_pending_inputs().size() < 5; }));

	// the level is so small that they fall out of it
	const auto put_back = [&]
	{
		for (Machine* const machine : {&host, &guest})
		{
			if (!machine->shared) continue;
			sim::Simulation* const simulation = machine->game->get_simulation();
			for (std::size_t i = 0; simulation && i < simulation->get_player_count(); i++)
			{
				if (simulation->get_player(i).position.z < -0.5f) simulation->move_player(i, {0.05f, 0.05f, 0.1f}, 0.0f);
			}
		}
	};
	// one of the games isn't right anymore, and becomes it again
	const uint64_t share_count = host.shared->get_share_count();
	put_back();
	guest.game->hurt_player(0, 5.0f);
	guest.game->add_to_hero(0, 0, 1000);
	CHECK(run_until({&host, &guest}, [&]
	{
		put_back();
		return host.shared->get_share_count() > share_count && guest.shared->get_share_count() == host.shared->get_share_count() && guest.game->get_hero(0).gold == host.game->get_hero(0).gold && guest.game->get_simulation();
	}));
	CHECK(host.shared->get_difference_count() > 0);

	host.shared->take_lines();
	guest.shared->take_lines();
	guest.shared->send_chat("Over here!");
	host.shared->send_chat("Coming");
	std::vector<std::string> heard;
	CHECK(run_until({&host, &guest}, [&]
	{
		for (std::string& line : guest.shared->take_lines()) heard.push_back(std::move(line));
		return heard.size() >= 2;
	}));
	CHECK(std::ranges::contains(heard, "Ben: Over here!"));
	CHECK(std::ranges::contains(heard, "Anna: Coming"));

	// a connection that comes back
	guest.shared->lose_connection();
	const uint64_t last_tick = guest.tick_count;
	CHECK(run_until({&host, &guest}, [&] { return guest.tick_count > last_tick + 60; }));
	CHECK_FALSE(guest.shared->is_closed());

	// everybody goes on from a saved game, in another place
	game::SaveData save = host.game->save();
	save.place = {.level_directory = "World/City/Main", .position = {0.05f, 0.05f, 0.1f}};
	save.heroes.at(0).gold = 5000;
	host.shared->restart(*host.game, save);
	CHECK(run_until({&host, &guest}, [&] { return guest.level->name == "World/City/Main" && host.level->name == "World/City/Main" && guest.game->get_hero(0).gold == 5000; }));
	CHECK(host.game->get_hero(1).gold == 123);

	SECTION("by itself") { guest.shared.reset(); }
	SECTION("because the host doesn't want it anymore")
	{
		REQUIRE(host.shared->get_guests() == std::vector<std::pair<uint32_t, std::string>>{{1, "Ben"}});
		// somebody else is meant
		host.shared->remove_guest(1, "Cleo");
		CHECK(host.shared->get_guests().size() == 1);
		host.shared->remove_guest(1, "Ben");
		CHECK(host.shared->get_guests().empty());
		CHECK(run_until({&host, &guest}, [&] { return guest.shared->is_closed(); }));
		CHECK(guest.shared->get_error() == "The host has removed you from this game");
		guest.shared.reset();
	}
	CHECK(run_until({&host}, [&]
	{
		put_back();
		return host.game->get_player_count() == 1;
	}));
}

TEST_CASE("whoever has another game or no hero can't join")
{
	const TemporaryDirectory directory;
	const formats::GameFiles files({make_two_levels(directory)});
	Machine host{.files = files, .shared = std::make_unique<coop::SharedGame>(rules, "Anna", uint16_t(0), true), .game = {}, .level = {}, .input = {}};
	const std::string address = "127.0.0.1:" + std::to_string(host.shared->get_port());
	Machine other{.files = files, .shared = std::make_unique<coop::SharedGame>(net::Rules{.version = "1.2.3", .files = 43}, "Ben", address, rpg::Hero()), .game = {}, .level = {}, .input = {}};
	CHECK(run_until({&host, &other}, [&] { return other.shared->is_closed(); }));
	CHECK_FALSE(other.shared->get_error().empty());
	Machine waiting{.files = files, .shared = std::make_unique<coop::SharedGame>(rules, "Cleo", address, rpg::Hero()), .game = {}, .level = {}, .input = {}};
	// there is no game yet
	CHECK(run_until({&host, &waiting}, [&] { return host.shared->get_newcomer_names() == std::vector<std::string>{"Cleo"}; }));
	CHECK_FALSE(waiting.shared->is_closed());
}

TEST_CASE("up to four play, and whoever starts the program again goes on with the same hero")
{
	const TemporaryDirectory directory;
	const formats::GameFiles files({make_two_levels(directory)});
	Machine host{.files = files, .shared = std::make_unique<coop::SharedGame>(rules, "Anna", uint16_t(0), true), .game = std::make_unique<game::Game>(files, game::Game::Setup{.seed = 5}), .level = {}, .input = {}};
	host.game->start(game::LevelRequest{.level_directory = "World/Valley/Main", .position = {0.05f, 0.05f, 0.1f}});
	host.game->set_hero_level(9);
	host.enter();
	const std::string address = "127.0.0.1:" + std::to_string(host.shared->get_port());
	const auto put_back = [&]
	{
		for (Machine* const machine : {&host})
		{
			sim::Simulation* const simulation = machine->game->get_simulation();
			for (std::size_t i = 0; simulation && i < simulation->get_player_count(); i++)
			{
				if (simulation->get_player(i).position.z < -0.5f) simulation->move_player(i, {0.05f, 0.05f, 0.1f}, 0.0f);
			}
		}
	};
	rpg::Hero experienced;
	experienced.level = 4;
	experienced.experience = rpg::get_needed_experience(4);
	experienced.gold = 11;
	const auto join = [&](const std::string& name, const rpg::Hero& hero, uint64_t key) { return Machine{.files = files, .shared = std::make_unique<coop::SharedGame>(rules, name, address, hero, key), .game = {}, .level = {}, .input = {}}; };
	Machine ben = join("Ben", rpg::Hero(), 1);
	Machine cleo = join("Cleo", experienced, 2);
	Machine dora = join("Dora", experienced, 3);
	const auto wait = [&](std::vector<Machine*> machines, const auto& condition) { return run_until(std::move(machines), [&] { put_back(); return condition(); }); };
	REQUIRE(wait({&host, &ben, &cleo, &dora}, [&] { return host.game->get_player_count() == 4 && ben.game && cleo.game && dora.game && ben.game->get_simulation() && dora.game->get_player_count() == 4 && cleo.game->get_player_count() == 4 && ben.game->get_player_count() == 4; }));
	const std::vector<std::string>& names = host.shared->get_hero_names();
	const std::size_t new_one = std::size_t(std::ranges::find(names, "Ben") - names.begin());
	const std::size_t old_one = std::size_t(std::ranges::find(names, "Cleo") - names.begin());
	REQUIRE(new_one < 4);
	REQUIRE(old_one < 4);
	// somebody new isn't weaker than the host
	CHECK(host.game->get_hero(new_one).level == 9);
	CHECK(host.game->get_hero(old_one).level == 4);
	// a fifth one can't join
	Machine emil = join("Emil", experienced, 4);
	CHECK(wait({&host, &ben, &cleo, &dora, &emil}, [&] { return emil.shared->is_closed(); }));

	// how it looks is its own choice, and everybody sees it
	const uint64_t count = ben.tick_count;
	CHECK(wait({&host, &ben, &cleo, &dora}, [&]
	{
		ben.input.look = game::HeroLook{.is_female = true, .head = "face", .hair = "hair", .voice = "voice"};
		return ben.tick_count > count && dora.game->get_hero(new_one).head == "face" && host.game->get_hero(new_one).is_female;
	}));

	// Cleo's program crashes, and is started again with an older saved game
	cleo.shared->lose_connection();
	cleo.shared.reset();
	experienced.gold = 0;
	Machine again = join("Cleo", experienced, 2);
	CHECK(wait({&host, &ben, &dora, &again}, [&] { return again.game && again.game->get_simulation() && again.tick_count > 5; }));
	CHECK(host.game->get_player_count() == 4);
	CHECK(again.game->get_hero(again.shared->get_own_hero()).gold == 11);
}
