#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "sim/characters.hpp"
#include "sim/simulation.hpp"
#include "sim/test_level.hpp"

namespace
{
using Catch::Approx;

// a level where characters run the scripts "<name>.lua"
class TestWorld
{
public:
	sim::Collision collision;
	sim::Navigation navigation;
	sim::Characters::Setup setup;
	std::unique_ptr<sim::Characters> characters;
	bool player_can_be_attacked = true;
	bool player_is_dragon = false;

	explicit TestWorld(const TestLevel& level = {}) : collision(level), navigation(level)
	{
		setup.level_directory = "World/Test/Main";
		setup.get_animation_times = [times = std::make_shared<const sim::AnimationTimes>(sim::AnimationTimes{{"wave", {.seconds = 1.5f}}, {"melee_static_01", {.seconds = 1.0f, .blows = {0.5f}}}, {"ranged_0", {.seconds = 1.0f, .blows = {0.4f}}}, {"die_melee_01", {.seconds = 1.0f}}, {"stunned", {.seconds = 1.0f}}, {"hit_knockdown", {.seconds = 1.5f}}})](const std::string&) { return times; };
		setup.points["well"] = {.level_directory = "World/Test/Main", .position = {5.0f, 5.0f, 0.0f}, .direction = {1.0f, 0.0f, 0.0f}};
		setup.points["elsewhere"] = {.level_directory = "World/Other/Main"};
		setup.paths["patrol"] = {.level_directory = "World/Test/Main", .waypoints = {{"A", {0.0f, 0.0f, 0.0f}}, {"B", {4.0f, 0.0f, 0.0f}}, {"C", {4.0f, 4.0f, 0.0f}}}};
	}

	// the script is what is in its function BehaveNormal
	void add(const std::string& name, glm::vec3 position, const std::string& script, const std::string& initialization = "")
	{
		scripts[name + ".lua"] = "local function Initialize(OwnerId)\n" + initialization + "\nend\nlocal function BehaveNormal(OwnerId)\n" + script + "\nwhile 1 do Script.Wait(1000) end\nend";
		setup.characters.push_back({.name = name, .script = name + ".lua", .position = position, .walking_speed = 2.0f});
	}

	void append(const std::string& name, const std::string& text) { scripts[name + ".lua"] += "\n" + text; }

	void run(float seconds, const std::vector<glm::vec3>& players = {{0.0f, -10.0f, 0.0f}})
	{
		if (!characters)
		{
			setup.read_script = [this](const std::string& name) -> std::optional<std::string>
			{
				if (name == "CoreLibrary.lua") return "CHARACTER=0\nDOUBLETYPE=1\nNIPOINT3TYPE=3\n";
				const auto script = scripts.find(name);
				return script == scripts.end() ? std::nullopt : std::optional(script->second);
			};
			characters = std::make_unique<sim::Characters>(collision, navigation, setup);
		}
		for (int i = 0; i < int(std::lround(seconds * float(sim::ticks_per_second))); i++)
		{
			std::vector<sim::PlayerBody> bodies;
			for (const glm::vec3& player : players) bodies.push_back({.position = player, .can_be_attacked = player_can_be_attacked, .is_dragon = player_is_dragon});
			characters->tick(++tick_count, bodies);
		}
	}

	const sim::CharacterState& get(std::size_t character) const { return characters->get_state(character); }

private:
	std::map<std::string, std::string> scripts;
	uint64_t tick_count = 0;
};
} // namespace

TEST_CASE("a character walks to a point and looks where it is told")
{
	TestWorld world;
	world.add("Rose", {0.0f, 5.0f, 0.5f}, "Script.WalkToTrigger(\"well\", 0.1, 30)\nScript.LookAtTriggerDirection(\"Well\")\nScript.PlayAnimation(\"Wave\")");
	world.run(1.0f);
	CHECK(world.get(0).position.x > 1.0f);
	CHECK(world.get(0).position.x < 2.1f);
	CHECK(world.get(0).position.z == Approx(0.0f).margin(0.02));
	CHECK(world.get(0).speed == Approx(2.0f).margin(0.01));
	CHECK(world.get(0).animation.empty());
	world.run(2.5f);
	CHECK(world.get(0).position.x == Approx(5.0f).margin(0.15));
	CHECK(world.get(0).yaw == Approx(std::acos(0.0f)).margin(0.05));
	CHECK(world.get(0).animation == "wave");
	CHECK(world.get(0).speed == 0.0f);
	world.run(1.5f);
	CHECK(world.get(0).animation.empty());
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("an angle of 0 is against the second axis, and it grows clockwise")
{
	TestWorld world;
	world.add("South", {0.0f, 0.0f, 0.0f}, "Script.LookAtAngle(0)");
	world.add("West", {3.0f, 0.0f, 0.0f}, "Script.LookAtAngle(90)");
	world.run(2.0f);
	CHECK(std::abs(world.get(0).yaw) == Approx(std::acos(-1.0f)).margin(0.03));
	CHECK(world.get(1).yaw == Approx(-std::acos(0.0f)).margin(0.03));
}

TEST_CASE("paths go around in circles")
{
	TestWorld world;
	world.add("Guard", {0.0f, 0.0f, 0.0f}, "Script.StartPath(\"Patrol\", Script.GivePathNode(\"Patrol\", \"b\"), 2, 60)\nScript.Wait(1)\nScript.ContinuePath(1, 60)");
	world.run(4.6f);
	CHECK(glm::distance(world.get(0).position, glm::vec3(4.0f, 4.0f, 0.0f)) < 0.3f);
	world.run(5.0f);
	CHECK(glm::distance(world.get(0).position, glm::vec3(0.0f, 0.0f, 0.0f)) < 0.3f);
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("what takes too long ends")
{
	TestWorld world;
	world.add("Slow", {0.0f, 0.0f, 0.0f}, "Script.WalkToPosition(15, 0, 0, 1)\nScript.LookAtAngle(180)");
	world.run(4.0f);
	CHECK(world.get(0).position.x == Approx(2.0f).margin(0.3));
}

TEST_CASE("variables keep their values")
{
	TestWorld world;
	world.add("Memory", {0.0f, 0.0f, 0.0f}, "local x, y = Script.GetVar(Script.GetVarHandle(CHARACTER, OwnerId, \"Home\"))\nlocal h = Script.GetVarHandle(CHARACTER, OwnerId, \"Gone\")\nif x == 3 and h == -1 then Script.TeleportToPosition(x, y, 0) end", "local v = Script.CreateVar(CHARACTER, OwnerId, NIPOINT3TYPE, \"Home\")\nScript.SetVar(v, 3, 7, 0)\nScript.DestroyVar(Script.CreateVar(CHARACTER, OwnerId, DOUBLETYPE, \"Gone\"))");
	world.run(2.0f);
	CHECK(world.get(0).position.x == 3.0f);
	CHECK(world.get(0).position.y == 7.0f);
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("characters sleep while no player is near")
{
	TestWorld world;
	world.add("Sleeper", {0.0f, 0.0f, 0.0f}, "Script.WalkToPosition(15, 0, 0, 60)");
	world.add("Sleepless", {0.0f, 2.0f, 0.0f}, "Script.WalkToPosition(15, 2, 0, 60)", "Script.UpdateWhenCulled()");
	world.run(0.1f);
	world.run(1.0f, {{1000.0f, 0.0f, 0.0f}});
	CHECK_FALSE(world.get(0).is_awake);
	CHECK(world.get(0).position.x < 0.3f);
	CHECK(world.get(1).position.x > 1.0f);
	// one player is enough
	world.run(1.0f, {{1000.0f, 0.0f, 0.0f}, {5.0f, 0.0f, 0.0f}});
	CHECK(world.get(0).position.x > 1.0f);
}

TEST_CASE("events interrupt what a character does")
{
	TestWorld world;
	world.add("Wesson", {0.0f, 0.0f, 0.0f}, "Script.WalkToPosition(15, 0, 0, 60)", "Script.RegisterEventHandler(\"Alarm\", 1)");
	world.append("Wesson", "local function EventAlarm_True(OwnerId)\nScript.TeleportToPosition(-10, 0, 0)\nScript.EventHandled(\"Alarm_True\")\nScript.TeleportToPosition(10, 10, 0)\nend");
	world.run(1.0f);
	world.characters->raise_event("Alarm", false);
	world.run(0.1f);
	CHECK(world.get(0).position.x > 1.0f);
	world.characters->raise_event("Alarm", true);
	world.run(0.1f);
	CHECK(world.get(0).position.x == Approx(-10.0f).margin(0.3));
	// then it does the usual again
	world.run(1.0f);
	CHECK(world.get(0).position.x > -9.0f);
	CHECK(world.get(0).position.y == Approx(0.0f).margin(0.1));
}

TEST_CASE("orders come before the script")
{
	TestWorld world;
	world.add("Quincy", {0.0f, 0.0f, 0.0f}, "Script.WalkToPosition(15, 0, 0, 60)");
	world.run(1.0f);
	world.characters->order_walk(0, {0.0f, 6.0f, 0.0f}, true, "home");
	CHECK(world.characters->take_reports().empty());
	world.run(1.5f);
	CHECK(world.get(0).position.y == Approx(6.0f).margin(0.2));
	const std::vector<sim::Characters::Report> reports = world.characters->take_reports();
	REQUIRE(reports.size() == 1);
	CHECK(reports[0].kind == sim::Characters::Report::Kind::OrderDone);
	CHECK(reports[0].text == "home");
	// the script goes on from there
	world.run(2.0f);
	CHECK(world.get(0).position.x > 3.0f);
	world.characters->order_animation(0, "Wave", "waved");
	world.run(0.1f);
	CHECK(world.get(0).animation == "wave");
	world.run(1.5f);
	CHECK(world.characters->take_reports().size() == 1);
}

TEST_CASE("characters come to somebody or follow until they are told otherwise")
{
	TestWorld world;
	world.add("Quincy", {0.0f, 0.0f, 0.0f}, "Script.Wait(100)");
	world.add("Peavey", {0.0f, 6.0f, 0.0f}, "Script.Wait(100)");
	world.run(0.1f);
	const auto get_distance = [&] { return glm::distance(world.get(0).position, world.get(1).position); };
	world.characters->order_approach(0, sim::Characters::to_id(1), "there");
	world.run(8.0f);
	const std::vector<sim::Characters::Report> reports = world.characters->take_reports();
	REQUIRE(reports.size() == 1);
	CHECK(reports[0].text == "there");
	CHECK(get_distance() < 3.0f);
	CHECK(get_distance() > 0.5f);
	world.characters->order_follow(0, sim::Characters::to_id(1), 2.0f, 4.0f, 1000.0f);
	world.characters->teleport(1, {8.0f, 6.0f, 0.0f}, 0.0f);
	world.run(8.0f);
	CHECK(world.characters->take_reports().empty());
	CHECK(get_distance() < 2.5f);
	world.characters->cancel_orders(0);
	world.characters->teleport(1, {0.0f, 6.0f, 0.0f}, 0.0f);
	world.run(3.0f);
	CHECK(get_distance() > 4.0f);
}

TEST_CASE("somebody from a hostile group can be a friend")
{
	TestWorld world;
	world.setup.factions.set_attitude("Evil", "Player", world::Factions::hostile);
	world.setup.factions.set_attitude("Player", "Evil", world::Factions::hostile);
	world.add("Abram", {0.0f, 0.0f, 0.0f}, "Script.Wait(100)");
	world.setup.characters.back().faction = "Evil";
	world.run(0.1f);
	const sim::CharacterId abram = sim::Characters::to_id(0);
	CHECK(world.characters->are_enemies(0, abram));
	// one side isn't enough
	world.characters->set_attitude(0, "Player", world::Factions::friendly);
	CHECK(world.characters->are_enemies(0, abram));
	world.characters->set_opinion(0, "Player", world::Factions::friendly);
	CHECK_FALSE(world.characters->are_enemies(0, abram));
	CHECK_FALSE(world.characters->are_enemies(abram, 0));
	world.characters->set_attitude(0, "Player", world::Factions::hostile);
	CHECK(world.characters->are_enemies(0, abram));
}

TEST_CASE("whoever is held waits and looks at somebody")
{
	TestWorld world;
	world.add("Rose", {0.0f, 0.0f, 0.0f}, "Script.WalkToPosition(15, 0, 0, 60)");
	world.run(1.0f);
	world.characters->hold(0, true);
	const float x = world.get(0).position.x;
	world.characters->look_at(0, {x, 10.0f, 0.0f});
	world.run(2.0f);
	CHECK(world.get(0).position.x == x);
	CHECK(world.get(0).yaw == Approx(0.0f).margin(0.03));
	world.characters->hold(0, false);
	world.run(2.0f);
	CHECK(world.get(0).position.x > x + 2.0f);
}

TEST_CASE("characters come and go, and change what they do")
{
	TestWorld world;
	world.add("Rose", {0.0f, 0.0f, 0.0f}, "Script.StartDialog(\"Rose_Alone\")\nScript.TriggerEvent(\"Rose_Ready\", 1)");
	world.add("Walker", {0.0f, 5.0f, 0.0f}, "Script.WalkToPosition(15, 5, 0, 60)");
	world.run(0.5f);
	const std::vector<sim::Characters::Report> reports = world.characters->take_reports();
	REQUIRE(reports.size() == 2);
	CHECK(reports[0].kind == sim::Characters::Report::Kind::Dialog);
	CHECK(reports[0].text == "Rose_Alone");
	CHECK(reports[1].kind == sim::Characters::Report::Kind::Event);
	CHECK(reports[1].value);
	const float x = world.get(1).position.x;
	world.characters->set_on_stage(1, false);
	world.run(1.0f);
	CHECK(world.get(1).position.x == x);
	world.characters->set_on_stage(1, true);
	world.characters->set_script(0, "Walker.lua");
	const std::size_t added = world.characters->add({.name = "New", .script = "Walker.lua", .position = {0.0f, -5.0f, 0.5f}});
	CHECK(world.characters->find_index("NEW") == added);
	world.run(2.0f);
	CHECK(world.get(1).position.x > x + 2.0f);
	CHECK(world.get(0).position.x > 1.0f);
	CHECK(world.get(added).position.x > 1.0f);
	CHECK(world.get(added).position.z == Approx(0.0f).margin(0.02));
	world.characters->teleport(added, {-8.0f, 0.0f, 0.0f}, 1.0f);
	CHECK(world.get(added).position.x == -8.0f);
}

TEST_CASE("mistakes in a script only stop this character")
{
	TestWorld world;
	world.add("Broken", {0.0f, 0.0f, 0.0f}, "Script.WalkToPosition(\"home\")");
	world.add("Missing", {2.0f, 0.0f, 0.0f}, "Script.WalkToTrigger(\"Elsewhere\", 1, 1)\nScript.TeleportToPosition(5, 0, 0)");
	world.run(3.0f);
	CHECK(world.characters->take_problems().size() == 1);
	CHECK(world.get(0).position.x == 0.0f);
	// a point that isn't there is no reason to stop
	CHECK(world.get(1).position.x == 5.0f);
}

TEST_CASE("players can't walk through characters")
{
	const TestLevel level;
	sim::Collision collision(level);
	sim::Navigation navigation(level);
	sim::Simulation simulation(collision);
	sim::Characters::Setup setup{.characters = {{.name = "Rock", .position = {0.0f, 3.0f, 0.0f}}}};
	setup.read_script = [](const std::string& name) { return std::optional<std::string>(name == "CoreLibrary.lua" ? "" : "local function BehaveNormal(OwnerId)\nwhile 1 do Script.Wait(1) end\nend"); };
	simulation.set_characters(std::make_unique<sim::Characters>(collision, navigation, setup));
	const std::size_t first = simulation.add_player({0.0f, 0.0f, 0.0f}, 0.0f);
	const std::size_t second = simulation.add_player({2.0f, 0.0f, 0.0f}, 0.0f);
	for (int i = 0; i < sim::ticks_per_second; i++)
	{
		simulation.set_input(first, {.direction = {0.0f, 1.0f}});
		simulation.set_input(second, {.direction = {0.0f, 1.0f}});
		simulation.tick();
	}
	CHECK(simulation.get_player(first).position.y < 2.5f);
	CHECK(simulation.get_player(second).position.y > 5.0f);
}

namespace
{
constexpr const char* fighting = R"(
local function BehaveCombatPrimary(OwnerId)
	while 1 do
		local Enemy = Script.GiveEnemy()
		if (Enemy ~= -1) then Script.MeleeAttack(Enemy, 6.0, 0) end
		Script.Wait(0.2)
	end
end
local function BehaveCombatSecondary(OwnerId)
	BehaveCombatPrimary(OwnerId)
end
local function BehaveRepel(OwnerId)
	while 1 do
		Script.RunToPosition(0, 10, 0, 30.0)
		Script.RepelHandled()
	end
end
)";
constexpr const char* shooting = R"(
local function BehaveCombatPrimary(OwnerId)
	while 1 do
		local Enemy = Script.GiveEnemy()
		if (Enemy ~= -1 and Script.IsRangedAttackPossible(OwnerId)) then Script.RangedAttack(Enemy, 6.0) end
		Script.Wait(0.2)
	end
end
)";

// one that attacks players, 10 meters before the origin
void add_enemy(TestWorld& world, const std::string& name, glm::vec3 position, const std::string& script)
{
	world.add(name, position, "");
	world.append(name, script);
	world::Character& character = world.setup.characters.back();
	character.faction = "Evil";
	character.running_speed = 6.0f;
	character.combat = {.level = 1, .vitality = 10.0f, .min_melee_damage = 5, .max_melee_damage = 5, .min_ranged_damage = 3, .max_ranged_damage = 3, .strikes_standing = true};
	world.setup.factions.set_attitude("Evil", "Player", world::Factions::hostile);
}

float sum_damage(const std::vector<sim::Characters::Report>& reports, sim::CharacterId victim)
{
	float damage = 0.0f;
	for (const sim::Characters::Report& report : reports)
	{
		if (report.kind == sim::Characters::Report::Kind::Blow && report.victim == victim) damage += report.blow.damage;
	}
	return damage;
}

std::size_t count_deaths(const std::vector<sim::Characters::Report>& reports)
{
	return std::size_t(std::ranges::count(reports, sim::Characters::Report::Kind::Death, &sim::Characters::Report::kind));
}
} // namespace

TEST_CASE("enemies run to a player and strike")
{
	TestWorld world;
	add_enemy(world, "Goblin", {0.0f, 10.0f, 0.0f}, fighting);
	world.run(0.6f, {{0.0f, 0.0f, 0.0f}});
	CHECK(world.get(0).is_fighting);
	CHECK(sum_damage(world.characters->take_reports(), 0) == 0.0f);
	world.run(5.0f, {{0.0f, 0.0f, 0.0f}});
	CHECK(world.get(0).position.y < 2.5f);
	CHECK(world.get(0).position.y > 0.5f);
	const float damage = sum_damage(world.characters->take_reports(), 0);
	CHECK(damage >= 10.0f);
	CHECK(damage <= 25.0f);
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("enemies go back when the player is gone")
{
	TestWorld world;
	add_enemy(world, "Goblin", {0.0f, 10.0f, 0.0f}, fighting);
	world.run(4.0f, {{0.0f, 0.0f, 0.0f}});
	CHECK(world.get(0).is_fighting);
	world.player_can_be_attacked = false;
	world.run(5.0f, {{0.0f, 0.0f, 0.0f}});
	CHECK_FALSE(world.get(0).is_fighting);
	CHECK(world.get(0).position.y == Approx(10.0f).margin(0.3));
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("nobody fights through walls or without a reason")
{
	TestLevel level;
	level.add_box({40.0f, 1.0f, 5.0f}, {0.0f, 5.0f, 0.0f});
	TestWorld world(level);
	add_enemy(world, "Goblin", {0.0f, 10.0f, 0.0f}, fighting);
	add_enemy(world, "Neighbor", {3.0f, 2.0f, 0.0f}, fighting);
	world.setup.characters.back().faction = "Good";
	add_enemy(world, "Tame", {-3.0f, 2.0f, 0.0f}, fighting);
	world.run(0.1f, {{0.0f, 0.0f, 0.0f}});
	world.characters->set_attitude(2, "Player", world::Factions::friendly);
	world.run(2.0f, {{0.0f, 0.0f, 0.0f}});
	for (std::size_t i = 0; i < 3; i++) CHECK_FALSE(world.get(i).is_fighting);
	world.characters->set_attitude(1, sim::CharacterId(0), world::Factions::hostile);
	world.run(1.0f, {{0.0f, 0.0f, 0.0f}});
	CHECK(world.get(1).is_fighting);
	world.characters->set_can_attack(1, false);
	CHECK_FALSE(world.get(1).is_fighting);
}

TEST_CASE("whoever has no functions for fights goes on")
{
	TestWorld world;
	add_enemy(world, "Rabbit", {0.0f, 10.0f, 0.0f}, "");
	world.run(3.0f, {{0.0f, 0.0f, 0.0f}});
	CHECK_FALSE(world.get(0).is_fighting);
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("arrows fly to the player")
{
	TestWorld world;
	add_enemy(world, "Archer", {0.0f, 15.0f, 0.0f}, shooting);
	bool has_seen_arrow = false;
	for (int i = 0; i < 30; i++)
	{
		world.run(0.1f, {{0.0f, 0.0f, 0.0f}});
		has_seen_arrow = has_seen_arrow || !world.characters->get_projectiles().empty();
	}
	CHECK(has_seen_arrow);
	CHECK(world.get(0).position.y == Approx(15.0f).margin(0.1));
	CHECK(sum_damage(world.characters->take_reports(), 0) >= 3.0f);
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("what a player shoots follows the enemy that was meant")
{
	TestWorld world;
	add_enemy(world, "Runner", {2.0f, 15.0f, 0.0f}, "");
	add_enemy(world, "Aside", {-14.0f, 5.0f, 0.0f}, "");
	const std::vector<glm::vec3> players{{0.0f, 0.0f, 0.0f}};
	world.run(0.1f, players);
	world.characters->set_player_fighter(0, {.magic_damage = {.min = 5, .max = 5}});
	// it isn't aimed at exactly
	const sim::CharacterId focus = world.characters->find_focus(0, {0.0f, 1.0f, 0.0f});
	REQUIRE(focus == sim::Characters::to_id(0));
	const float health = world.get(0).health;
	world.characters->shoot_at(0, focus, {0.0f, 1.0f, 0.0f}, {.kind = rpg::DamageKind::Magic});
	world.run(0.3f, players);
	world.characters->teleport(0, {-3.0f, 14.0f, 0.0f}, std::nullopt);
	world.run(1.7f, players);
	CHECK(world.get(0).health < health);
	CHECK(world.characters->find_focus(0, {0.0f, -1.0f, 0.0f}) == sim::no_character);
}

TEST_CASE("players smash things, but others don't")
{
	TestWorld world;
	add_enemy(world, "Archer", {20.0f, 20.0f, 0.0f}, "");
	const std::vector<glm::vec3> players{{0.0f, 0.0f, 0.0f}};
	world.run(0.1f, players);
	world.characters->take_reports();
	world.characters->set_breakables({{.name = "barrel", .middle = {0.0f, 1.2f, 0.5f}, .radius = 0.5f}, {.name = "crate", .middle = {0.0f, 9.0f, 1.3f}, .radius = 0.5f}, {.name = "urn", .middle = {-3.0f, 9.0f, 0.5f}, .radius = 0.3f}});
	const auto get_broken = [&]
	{
		std::vector<std::string> names;
		for (const sim::Characters::Report& report : world.characters->take_reports())
		{
			if (report.kind == sim::Characters::Report::Kind::Break) names.push_back(report.text);
		}
		return names;
	};
	world.characters->shoot(sim::Characters::to_id(0), {-1.0f, -1.0f, 0.0f}, {});
	world.run(1.5f, players);
	CHECK(get_broken().empty());
	world.characters->strike(0, 1.3f, 1.0f);
	CHECK(get_broken() == std::vector<std::string>{"barrel"});
	// it isn't there anymore
	world.characters->strike(0, 1.3f, 1.0f);
	CHECK(get_broken().empty());
	world.characters->shoot(0, {0.0f, 1.0f, 0.0f}, {.kind = rpg::DamageKind::Magic}, 4.0f);
	world.run(1.0f, players);
	CHECK(get_broken() == std::vector<std::string>{"crate", "urn"});
}

TEST_CASE("weak enemies are as strong as each of the players who fight with them")
{
	TestWorld world;
	add_enemy(world, "Goblin", {0.0f, 1.2f, 0.0f}, "");
	const std::vector<glm::vec3> players{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
	world.run(0.1f, players);
	constexpr rpg::Range damage{.min = 20, .max = 20};
	world.characters->set_player_fighter(0, {.level = 1, .melee_damage = damage});
	world.characters->set_player_fighter(1, {.level = 11, .melee_damage = damage});
	const float health = world.get(0).max_health;
	world.characters->strike(0, 1.3f, 1.0f);
	CHECK(world.get(0).health == health - 20.0f);
	// for the stronger one, it has ten levels more
	const float raised_health = health + 10.0f * (4.0f + 4.0f + 14.0f);
	world.characters->strike(1, 1.3f, 1.0f);
	CHECK(std::abs(world.get(0).health - (health - 20.0f - 20.0f * health / raised_health)) < 0.01f);
	// also when it strikes
	world.characters->take_reports();
	const auto get_damage = [&](sim::CharacterId player)
	{
		// the other one isn't in the way
		std::vector<glm::vec3> places(2, glm::vec3(0.0f, 50.0f, 0.0f));
		places[std::size_t(player)] = glm::vec3(0.0f);
		world.run(0.1f, places);
		world.characters->take_reports();
		world.characters->shoot(sim::Characters::to_id(0), {0.0f, -1.0f, 0.0f}, {.kind = rpg::DamageKind::Melee}, 0.0f, player);
		world.run(0.5f, places);
		return sum_damage(world.characters->take_reports(), player);
	};
	const float weak = get_damage(0);
	CHECK(weak > 0.0f);
	CHECK(get_damage(1) > weak * 2.0f);
}

TEST_CASE("a player strikes what is in front until it dies")
{
	TestWorld world;
	add_enemy(world, "Goblin", {0.0f, 1.2f, 0.0f}, "");
	add_enemy(world, "Behind", {0.0f, -1.2f, 0.0f}, "");
	add_enemy(world, "Friend", {0.8f, 1.0f, 0.0f}, "");
	world.setup.characters.back().faction = "Good";
	const std::vector<glm::vec3> players{{0.0f, 0.0f, 0.0f}};
	world.run(0.1f, players);
	world.characters->set_player_fighter(0, {.melee_damage = {.min = 20, .max = 20}});
	const float health = world.get(0).max_health;
	CHECK(health == 48.0f);
	CHECK(world.characters->strike(0, 1.3f, 1.0f) == 1);
	CHECK(world.get(0).health == health - 20.0f);
	CHECK(world.get(1).health == health);
	world.characters->strike(0, 1.3f, 1.0f);
	CHECK(count_deaths(world.characters->take_reports()) == 0);
	world.characters->strike(0, 1.3f, 1.0f);
	CHECK(world.get(0).is_dead);
	CHECK(world.get(0).animation == "die_melee_01");
	CHECK(count_deaths(world.characters->take_reports()) == 1);
	// it stays dead
	CHECK(world.characters->strike(0, 1.3f, 1.0f) == 0);
	world.run(1.0f, players);
	CHECK(world.get(0).is_dead);
	CHECK(world.get(2).health == health);
}

TEST_CASE("groups that hate each other fight without a player")
{
	TestWorld world;
	add_enemy(world, "Goblin", {0.0f, 4.0f, 0.0f}, fighting);
	add_enemy(world, "Guard", {0.0f, 8.0f, 0.0f}, fighting);
	world.setup.characters.back().faction = "Good";
	world.setup.factions.set_attitude("Good", "Evil", world::Factions::hostile);
	world.setup.factions.set_attitude("Evil", "Player", world::Factions::friendly);
	world.run(60.0f);
	CHECK(world.get(0).is_dead != world.get(1).is_dead);
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("events of animations tell when something hits and how fast it goes")
{
	const std::vector<model::Animation::Event> events{{0.0f, "start"}, {0.5f, "v=0"}, {0.0f, "v=2.5"}, {0.4f, "Hit=Right"}, {0.2f, "Cast"}, {0.3f, "v=x"}, {0.6f, "vh=3"}};
	const sim::AnimationFacts facts = sim::read_animation_facts(1.0f, events);
	CHECK(facts.blows == std::vector{0.4f});
	CHECK(facts.casts == std::vector{0.2f});
	CHECK(facts.get_speed(0.3f) == 2.5f);
	CHECK(facts.get_speed(0.7f) == 0.0f);
}

TEST_CASE("a script that fails in a fight goes on in peace")
{
	TestWorld world;
	add_enemy(world, "Lawyer", {0.0f, 10.0f, 0.0f}, "local function BehaveCombatPrimary(OwnerId)\nScript.Nonsense()\nend");
	world.setup.characters.back().script = "Lawyer.lua";
	world.run(2.0f, {{0.0f, 0.0f, 0.0f}});
	CHECK_FALSE(world.characters->take_problems().empty());
	CHECK_FALSE(world.get(0).is_fighting);
	world.run(2.0f, {{0.0f, 0.0f, 0.0f}});
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("the story protects characters from blows")
{
	TestWorld world;
	add_enemy(world, "Immortal", {0.0f, 1.2f, 0.0f}, "");
	const std::vector<glm::vec3> players{{0.0f, 0.0f, 0.0f}};
	world.run(0.1f, players);
	world.characters->set_player_fighter(0, {.melee_damage = {.min = 1000, .max = 1000}});
	const float health = world.get(0).max_health;
	world.characters->set_can_be_hurt(0, false);
	CHECK(world.characters->strike(0, 1.3f, 1.0f) == 1);
	CHECK(world.get(0).health == health);
	world.characters->set_can_be_hurt(0, true);
	world.characters->set_can_die(0, false);
	world.characters->strike(0, 1.3f, 1.0f);
	CHECK(world.get(0).health == 1.0f);
	CHECK_FALSE(world.get(0).is_dead);
	world.characters->set_health(0, 0.5f);
	CHECK(world.get(0).health == health / 2.0f);
	world.characters->set_can_die(0, true);
	world.characters->strike(0, 1.3f, 1.0f);
	CHECK(world.get(0).is_dead);
	world.characters->set_health(0, 1.0f);
	CHECK(world.get(0).health == 0.0f);
}

TEST_CASE("the stunned do nothing, and the burning lose health")
{
	TestWorld world;
	add_enemy(world, "Goblin", {0.0f, 6.0f, 0.0f}, fighting);
	const std::vector<glm::vec3> players{{0.0f, 0.0f, 0.0f}};
	world.run(0.1f, players);
	const float health = world.get(0).max_health;
	const sim::CharacterId goblin = sim::Characters::to_id(0);
	world.characters->add_condition(0, goblin, {.kind = sim::Condition::Kind::Stunned, .seconds = 2.0f});
	world.characters->add_condition(0, goblin, {.kind = sim::Condition::Kind::Burning, .seconds = 3.0f, .value = 4.0f});
	world.characters->add_condition(0, goblin, {.kind = sim::Condition::Kind::Weak, .seconds = 3.0f, .chance = 0.0f});
	CHECK_FALSE(world.characters->has_condition(0, sim::Condition::Kind::Weak));
	world.run(1.5f, players);
	CHECK(world.get(0).position.y == Approx(6.0f).margin(0.1));
	CHECK(world.get(0).animation == "stunned");
	CHECK(world.get(0).health == Approx(health - 6.0f).margin(0.3));
	world.run(2.0f, players);
	// it goes on
	CHECK(world.get(0).position.y < 5.0f);
	CHECK(world.get(0).health == Approx(health - 12.0f).margin(0.3));
	world.characters->add_condition(0, goblin, {.kind = sim::Condition::Kind::Burning, .seconds = 3.0f, .value = 1000.0f});
	world.run(0.2f, players);
	CHECK(world.get(0).is_dead);
	const std::vector<sim::Characters::Report> reports = world.characters->take_reports();
	const auto death = std::ranges::find(reports, sim::Characters::Report::Kind::Death, &sim::Characters::Report::kind);
	REQUIRE(death != reports.end());
	CHECK(death->attacker == 0);
}

TEST_CASE("the afraid run away and come back")
{
	TestWorld world;
	add_enemy(world, "Goblin", {0.0f, 4.0f, 0.0f}, fighting);
	const std::vector<glm::vec3> players{{0.0f, 0.0f, 0.0f}};
	world.run(0.1f, players);
	world.characters->add_condition(0, sim::Characters::to_id(0), {.kind = sim::Condition::Kind::Afraid, .seconds = 1.5f});
	world.run(1.4f, players);
	CHECK(glm::length(world.get(0).position) > 6.0f);
	world.run(6.0f, players);
	CHECK(glm::length(world.get(0).position) < 3.0f);
	CHECK(world.characters->take_problems().empty());
}

TEST_CASE("some projectiles explode, and some find their target")
{
	TestWorld world;
	add_enemy(world, "Target", {0.0f, 10.0f, 0.0f}, "");
	add_enemy(world, "Near", {2.0f, 10.0f, 0.0f}, "");
	add_enemy(world, "Far", {12.0f, 10.0f, 0.0f}, "");
	const std::vector<glm::vec3> players{{0.0f, 0.0f, 0.0f}};
	world.run(0.1f, players);
	world.characters->set_player_fighter(0, {.magic_damage = {.min = 1, .max = 1}});
	const float health = world.get(0).max_health;
	const sim::Impact fire{.kind = rpg::DamageKind::Magic, .extra_damage = 9.0f};
	world.characters->shoot(0, {0.0f, 1.0f, 0.0f}, fire, 4.0f);
	world.run(2.0f, players);
	CHECK(world.get(0).health == health - 10.0f);
	CHECK(world.get(1).health == health - 10.0f);
	CHECK(world.get(2).health == health);
	// it begins in another direction
	world.characters->shoot(0, {0.0f, 1.0f, 0.3f}, fire, 0.0f, sim::Characters::to_id(2));
	world.run(2.5f, players);
	CHECK(world.get(2).health == health - 10.0f);
	CHECK(world.get(0).health == health - 10.0f);
	CHECK(world.characters->find_enemies(0, 11.0f) == std::vector{sim::Characters::to_id(0), sim::Characters::to_id(1)});
	world.characters->add_zone(0, 11.0f, 1.0f, {.kind = sim::Condition::Kind::Burning, .seconds = 0.5f, .value = 2.0f});
	world.run(1.1f, players);
	CHECK(world.get(0).health < health - 10.5f);
	CHECK(world.get(2).health == health - 10.0f);
	// whoever is weak enough dies at once
	world.characters->hit(0, sim::Characters::to_id(0), {.strength = 0.0f, .deadly_part = 0.9f});
	CHECK(world.get(0).is_dead);
}

TEST_CASE("the charmed fight for the players for a while")
{
	TestWorld world;
	add_enemy(world, "First", {0.0f, 6.0f, 0.0f}, fighting);
	add_enemy(world, "Second", {3.0f, 6.0f, 0.0f}, fighting);
	const std::vector<glm::vec3> players{{0.0f, 0.0f, 0.0f}};
	world.run(0.1f, players);
	const sim::CharacterId first = sim::Characters::to_id(0);
	const sim::CharacterId second = sim::Characters::to_id(1);
	CHECK(world.characters->find_aimed_enemy(0, {0.0f, 1.0f, 0.0f}, 0.3f, 20.0f) == first);
	CHECK_FALSE(world.characters->are_enemies(first, second));
	world.characters->charm(first, 2.0f, 1);
	CHECK(world.characters->serves_players(first));
	CHECK_FALSE(world.characters->are_enemies(first, 0));
	CHECK(world.characters->are_enemies(first, second));
	CHECK(world.characters->find_aimed_enemy(0, {0.0f, 1.0f, 0.0f}, 0.3f, 20.0f) == sim::no_character);
	// only one at the same time
	world.characters->charm(second, 2.0f, 1);
	world.run(0.1f, players);
	CHECK_FALSE(world.characters->serves_players(first));
	CHECK(world.characters->serves_players(second));
	world.run(2.5f, players);
	CHECK_FALSE(world.characters->serves_players(second));
	CHECK(world.characters->are_enemies(second, 0));
}

namespace
{
constexpr const char* flying = R"(
local function BehaveCombatPrimary(OwnerId)
	while 1 do
		local Enemy = Script.GiveEnemy()
		if (Enemy ~= -1) then Script.RangedAttack(Enemy, 6.0) end
		Script.Wait(0.2)
	end
end
)";

void add_flyer(TestWorld& world, glm::vec3 position, bool can_target_ground)
{
	add_enemy(world, "Wyvern", position, flying);
	world::Character& character = world.setup.characters.back();
	character.flies = true;
	character.sight = 100.0f;
	character.flight_weapon = {.count = 3, .damage = 7.0f, .can_target_ground = can_target_ground};
}
} // namespace

TEST_CASE("who flies shoots from far away, but not always at the ground")
{
	for (const bool can_target_ground : {true, false})
	{
		TestWorld world;
		add_flyer(world, {0.0f, 30.0f, 20.0f}, can_target_ground);
		world.run(5.0f);
		const std::vector<sim::Characters::Report> reports = world.characters->take_reports();
		CHECK((sum_damage(reports, 0) >= 7.0f) == can_target_ground);
	}
}

TEST_CASE("who flies goes around what is in the way, and over it")
{
	TestLevel level;
	level.add_box({30.0f, 1.0f, 12.0f}, {0.0f, 15.0f, 0.0f});
	TestWorld world(level);
	world.add("Wyvern", {0.0f, 0.0f, 4.0f}, "Script.RunToPosition(0, 30, 4, 60.0)");
	world.setup.characters.back().flies = true;
	bool was_inside = false;
	for (int i = 0; i < 200; i++)
	{
		world.run(0.1f);
		const glm::vec3 position = world.get(0).position;
		was_inside = was_inside || (std::abs(position.y - 15.0f) < 0.4f && position.z < 11.0f && std::abs(position.x) < 14.5f);
	}
	CHECK_FALSE(was_inside);
	CHECK(glm::distance(world.get(0).position, glm::vec3(0.0f, 30.0f, 4.0f)) < 1.0f);
}

TEST_CASE("what flew falls down when it is dead")
{
	TestWorld world;
	add_flyer(world, {0.0f, 30.0f, 20.0f}, false);
	world.run(0.5f);
	world.characters->kill(0, 0);
	world.run(3.0f);
	CHECK(world.get(0).position.z < 0.2f);
}

TEST_CASE("towers fight dragons until they are destroyed")
{
	for (const bool is_dragon : {true, false})
	{
		// the tower is in its own way
		TestLevel level;
		level.add_box({4.0f, 4.0f, 10.0f}, {0.0f, 30.0f, 0.0f});
		TestWorld world(level);
		world.player_is_dragon = is_dragon;
		world.setup.factions.set_attitude("Evil", "Player", world::Factions::hostile);
		world.setup.characters.push_back({.name = "building/Tower", .faction = "Evil", .position = {0.0f, 30.0f, 0.0f}, .sight = 100.0f, .radius = 2.0f, .height = 10.0f, .flies = true, .flight_weapon = {.count = 1, .interval = 1.0f, .range = 100.0f, .damage = 7.0f, .can_target_ground = false}, .building = world::Building{.health = 30.0f}, .is_fixed = true});
		world.run(3.0f);
		CHECK((sum_damage(world.characters->take_reports(), 0) >= 7.0f) == is_dragon);
		for (int i = 0; i < 4; i++)
		{
			const glm::vec3 start(0.0f, -10.0f, 4.0f);
			world.characters->shoot_from(0, start, glm::vec3(0.0f, 30.0f, 6.0f) - start, 60.0f, {.kind = rpg::DamageKind::Magic, .strength = 0.0f, .extra_damage = 10.0f}, 5.0f);
			world.run(1.0f);
		}
		CHECK(world.get(0).is_dead == is_dragon);
		CHECK(count_deaths(world.characters->take_reports()) == (is_dragon ? 1 : 0));
		CHECK(world.get(0).position.y == Approx(30.0f));
	}
}

TEST_CASE("skills with values of their own hurt and kill")
{
	const auto fight = [](const std::string& skill, const world::SkillPower& power, float distance)
	{
		TestWorld world;
		add_enemy(world, "Creature", {0.0f, 0.0f, 0.0f}, "local function BehaveCombatPrimary(OwnerId)\n	while 1 do\n		local Enemy = Script.GiveEnemy()\n		if (Enemy ~= -1) then Script.UseSkill(\"" + skill + "\", Script.GiveCreatureSkillLevel(0), Enemy) end\n		Script.Wait(0.2)\n	end\nend\n");
		world.setup.characters.back().skill_powers = {{skill, power}};
		world.setup.characters.back().sight = 40.0f;
		// two that stand next to each other
		add_enemy(world, "Goblin", {0.0f, distance, 0.0f}, "");
		world.setup.characters.back().faction = "Goblins";
		world.setup.characters.back().combat.vitality = 100.0f;
		add_enemy(world, "Other", {1.5f, distance, 0.0f}, "");
		world.setup.characters.back().faction = "Goblins";
		world.setup.factions.set_attitude("Evil", "Goblins", world::Factions::hostile);
		world.player_can_be_attacked = false;
		world.run(8.0f, {{0.0f, -30.0f, 0.0f}});
		CHECK(world.characters->take_problems().empty());
		return std::pair(world.get(1), world.get(2));
	};
	const auto [burned, neighbor] = fight("creature_fireball", {.level = 3, .damage = 9.0f, .radius = 4.0f}, 12.0f);
	CHECK(burned.health < burned.max_health);
	CHECK(neighbor.health < neighbor.max_health);
	const auto struck = fight("creature_rushattack", {.is_blow = true, .strength = 2.0f}, 6.0f).first;
	CHECK(struck.health < struck.max_health);
	CHECK_FALSE(struck.is_dead);
	CHECK(fight("creature_fatality", {.is_blow = true, .strength = 1.0f, .deadly_part = 1.1f}, 6.0f).first.is_dead);
}
