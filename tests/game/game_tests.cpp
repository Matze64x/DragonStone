#include <array>
#include <algorithm>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "formats/archive_writer.hpp"
#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/game_files.hpp"
#include "formats/nif_writer.hpp"
#include "formats/xml_writer.hpp"
#include "game/visitors.hpp"
#include "game/game.hpp"
#include "game/packets.hpp"
#include "game/test_game.hpp"
#include "model/texture_cache.hpp"
#include "world/level.hpp"

TEST_CASE("players take things, open containers and put on clothes")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const TestElement prototypes = make_element("Items", {}, {
		make_element("item", {{"UUID", "Apple"}, {"FlavourText", "Red\\n\\nand round"}, {"ItemType", "Consumable"}, {"CanPickUp", "1"}, {"CanInteract", "1"}}),
		make_element("item", {{"UUID", "Coat"}, {"ItemType", "Armor"}, {"CanPickUp", "1"}, {"VisualUUID", "CoatVisual"}}, {make_element("preferredslots", {}, {make_element("preferredslot", {{"PreferredSlot", "torso"}})})}),
		make_element("item", {{"UUID", "IT_Gold"}, {"ItemType", "Gold"}}),
		make_element("item", {{"UUID", "Key"}, {"ItemType", "Key"}, {"CanPickUp", "1"}}),
		make_element("item", {{"UUID", "Chest"}, {"ItemType", "Container"}, {"CanInteract", "1"}, {"InventoryPrototype", "ChestContents"}})
	});
	const auto make_slot = [](const std::string& item, const std::string& amount, const std::string& is_worn) { return make_element("prototypeslots", {}, {make_element("prototypeslot", {{"ItemUUID", item}, {"A", amount}, {"E", is_worn}})}); };
	const auto make_lock = [](const std::string& name, const std::string& prototype, int number, const std::string& lock, const std::string& is_locked)
	{
		TestElement item = make_item(name, prototype, number);
		item.attributes.emplace_back("FunctionParameter", lock);
		item.attributes.emplace_back("IsLocked", is_locked);
		return item;
	};
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story()},
		{episode + "rpgstats_itemprototypes.xml", make_xml(prototypes)},
		{episode + "rpgstats_itemvisualprototypes.xml", make_xml(make_element("visuals", {}, {make_element("itemvisual", {{"UUID", "CoatVisual"}, {"ModelManagerName", "M_Torso_Coat"}, {"Folder", ""}, {"NifFileName", ""}})}))},
		{episode + "rpgstats_inventoryprototypes.xml", make_xml(make_element("inventoryprototypes", {}, {make_element("inventory", {{"UUID", "ChestContents"}}, {make_slot("Coat", "1", "0"), make_slot("IT_Gold", "30", "0")}), make_element("inventory", {{"UUID", "Player"}}, {make_slot("Coat", "1", "1")})}))},
		{episode + "Items\\a.xml", make_xml(make_element("CRpgStats_V2_ItemManager", {}, {make_item("GoldenApple", "Apple", 1)}))},
		{episode + "Regions\\Valley\\Items\\a.xml", make_xml(make_element("CRpgStats_V2_ItemManager", {}, {make_item("Apple_01", "Apple", 2), make_item("Chest_01", "Chest", 3), make_lock("Chest_02", "Chest", 4, "Secret", "1"), make_lock("Chest_03", "Chest", 5, "Other", "1"), make_lock("Key_01", "Key", 6, "secret", "0")}))},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game.enter(level);
	read_messages(game);
	using Kind = game::PlayerInput::Command::Kind;
	const auto tick = [&](const game::PlayerInput& input) { game.tick(std::span(&input, 1)); };
	const auto use = [&](int number)
	{
		game.get_simulation()->move_player(0, {float(number * 10), 0.0f, 0.0f}, 0.0f);
		tick({.interacts = true});
	};
	CHECK(game.get_item_data().find("apple")->description == "Red\n\nand round");

	enum class Variant
	{
		Alone,
		// everybody finds something of its own
		Pair,
		// somebody comes later, and they help each other
		Joined
	};
	const Variant variant = GENERATE(Variant::Alone, Variant::Pair, Variant::Joined);
	if (variant == Variant::Pair)
	{
		// not somebody new, who would get the first things of a hero as well
		REQUIRE(game.add_player({.experience = 1}) == 1);
		CHECK(game.get_player_count() == 2);
		for (std::size_t i = 0; i < 2; i++) game.get_simulation()->move_player(i, {30.0f, float(i), 0.0f}, 0.0f);
		const std::array both{game::PlayerInput{.interacts = true}, game::PlayerInput{.interacts = true}};
		game.tick(both);
		REQUIRE(game.get_open_container(0));
		REQUIRE(game.get_open_container(1));
		const game::PlayerInput takes{.command = game::PlayerInput::Command{.kind = Kind::TakeAll}};
		game.tick(std::array{game::PlayerInput(), takes});
		CHECK(game.get_hero(1).gold == 30);
		CHECK(game.get_hero(0).gold == 0);
		CHECK_FALSE(game.get_open_container(1));
		CHECK(game.get_open_container(0)->size() == 2);
		game.tick(std::array{takes, game::PlayerInput()});
		CHECK(game.get_hero(0).gold == 30);

		// what one puts down, the other one can take
		REQUIRE(game.get_hero(1).inventory.count("coat") == 1);
		// the only floor, which is small
		game.get_simulation()->move_player(1, {0.05f, 0.05f, 0.1f}, 0.0f);
		for (int i = 0; i < 60; i++) game.tick(std::array{game::PlayerInput(), game::PlayerInput()});
		REQUIRE(game.get_simulation()->get_player(1).is_on_ground);
		game.tick(std::array{game::PlayerInput(), game::PlayerInput{.command = game::PlayerInput::Command{.kind = Kind::Drop}}});
		CHECK(game.get_hero(1).inventory.count("coat") == 0);
		REQUIRE(game.get_dropped_bags().size() == 1);
		CHECK(game.list_loot(0).size() == 1);
		CHECK(game::read_save(game::write_save(game.save())).dropped_bags.begin()->second.contents.at(0).prototype == "coat");
		// a third machine would get everything, also where everybody is
		constexpr std::array<uint32_t, 2> players{0, 2};
		const std::vector<std::byte> shared = game::write_snapshot(game.take_snapshot(players));
		game::Game other(files, {});
		other.load(game::read_snapshot(shared));
		other.enter(level);
		CHECK(other.get_player_count() == 2);
		CHECK(other.get_hero(1).gold == game.get_hero(1).gold);
		CHECK(other.get_hero(1).inventory.count("coat") == 0);
		CHECK(glm::distance(other.get_simulation()->get_player(1).position, game.get_simulation()->get_player(1).position) < 1e-4f);
		CHECK(other.get_dropped_bags().size() == 1);
		game.get_simulation()->move_player(0, game.get_dropped_bags().begin()->second.position, 0.0f);
		game.tick(std::array{game::PlayerInput{.interacts = true}, game::PlayerInput()});
		REQUIRE(game.get_open_container(0));
		const int count = game.get_hero(0).inventory.count("coat");
		game.tick(std::array{takes, game::PlayerInput()});
		CHECK(game.get_hero(0).inventory.count("coat") == count + 1);
		CHECK(game.get_dropped_bags().empty());

		// the first one has the keys for the group
		game.get_simulation()->move_player(1, {60.0f, 0.0f, 0.0f}, 0.0f);
		game.tick(std::array{game::PlayerInput(), game::PlayerInput{.interacts = true}});
		CHECK(game.get_hero(0).inventory.count("key") == 1);
		CHECK(game.get_hero(1).inventory.count("key") == 0);
		const std::vector<rpg::ItemStack>& bag = game.get_hero(0).inventory.get_bag();
		const auto key = std::ranges::find(bag, "key", &rpg::ItemStack::prototype);
		// nobody can lose it
		game.tick(std::array{game::PlayerInput{.command = game::PlayerInput::Command{.kind = Kind::Drop, .number = uint32_t(key - bag.begin())}}, game::PlayerInput()});
		CHECK(game.get_dropped_bags().empty());
		game.get_simulation()->move_player(1, {40.0f, 0.0f, 0.0f}, 0.0f);
		game.tick(std::array{game::PlayerInput(), game::PlayerInput{.interacts = true}});
		CHECK(game.get_open_container(1));
		CHECK(game.get_hero(0).inventory.count("key") == 0);
		return;
	}
	const rpg::Hero& hero = game.get_hero(0);
	CHECK(game.get_outfit(0, false) == model::Outfit{{"torso", "Torso_Coat"}});

	use(1);
	use(2);
	CHECK(hero.inventory.count("apple") == 2);
	REQUIRE(level.items.size() == 6);
	CHECK_FALSE(game.is_item_visible(level.items[0]));
	CHECK_FALSE(game.is_item_visible(level.items[1]));
	// there is nothing left
	use(2);
	CHECK(hero.inventory.count("apple") == 2);

	use(3);
	REQUIRE(game.get_open_container(0));
	CHECK(game.get_open_container(0)->size() == 2);
	tick({.command = game::PlayerInput::Command{.kind = Kind::Take, .number = 100}});
	tick({.command = game::PlayerInput::Command{.kind = Kind::TakeAll}});
	CHECK_FALSE(game.get_open_container(0));
	CHECK(hero.gold == 30);
	CHECK(hero.inventory.count("coat") == 2);
	CHECK(game.get_notice(0) == "+ apple\n+ apple\n+ coat\n+ 30 it_gold");
	// one doesn't look into it again
	use(3);
	CHECK_FALSE(game.find_target(0));

	// a key opens one lock
	use(4);
	CHECK_FALSE(game.get_open_container(0));
	use(6);
	CHECK(hero.inventory.count("key") == 1);
	use(5);
	CHECK_FALSE(game.get_open_container(0));
	use(4);
	CHECK(game.get_open_container(0));
	CHECK(hero.inventory.count("key") == 0);
	tick({.command = game::PlayerInput::Command{.kind = Kind::CloseContainer}});

	if (variant == Variant::Joined)
	{
		REQUIRE(game.add_player({.level = 3}) == 1);
		const auto tick_both = [&](const game::PlayerInput& first, const game::PlayerInput& second)
		{
			const std::array inputs{first, second};
			game.tick(inputs);
		};
		const rpg::Hero& other = game.get_hero(1);
		game.get_simulation()->move_player(0, {0.0f, 0.0f, 0.0f}, 0.0f);
		// what others have found before is gone
		game.get_simulation()->move_player(1, {30.0f, 0.0f, 0.0f}, 0.0f);
		tick_both({}, {.interacts = true});
		CHECK_FALSE(game.get_open_container(1));

		// each finds something of its own, and only the one who looks sees it
		game.get_simulation()->move_player(1, {40.0f, 0.0f, 0.0f}, 0.0f);
		tick_both({}, {.interacts = true});
		CHECK_FALSE(game.get_open_container(0));
		// the chest was opened before the other one came
		CHECK_FALSE(game.get_open_container(1));

		// one falls, and the other one helps
		tick_both({}, {});
		game.get_simulation()->move_player(1, {1.0f, 0.0f, 0.0f}, 0.0f);
		game.hurt_player(0, 1000000.0f);
		CHECK(game.is_dead(0));
		CHECK_FALSE(game.is_everybody_dead());
		REQUIRE(game.find_target(1));
		CHECK(game.find_target(1)->kind == game::Target::Kind::Player);
		tick_both({}, {.interacts = true});
		CHECK(game.get_help_progress(1));
		for (int i = 0; i < 160; i++)
		{
			// there is no floor
			game.get_simulation()->move_player(1, {1.0f, 0.0f, 0.0f}, 0.0f);
			tick_both({}, {});
		}
		CHECK_FALSE(game.is_dead(0));
		CHECK_FALSE(game.get_simulation()->get_player(0).is_dead);
		CHECK(game.get_hero(0).health > 0.0f);

		// nobody is left to help
		for (int i = 0; i < 200; i++) tick_both({}, {});
		game.hurt_player(0, 1000000.0f);
		game.hurt_player(1, 1000000.0f);
		CHECK(game.is_everybody_dead());
		for (int i = 0; i < 1000; i++) tick_both({}, {});
		CHECK(game.is_everybody_dead());
		CHECK(other.health == 0.0f);
		return;
	}

	const uint64_t version = game.get_outfit_version(0);
	tick({.command = game::PlayerInput::Command{.kind = Kind::TakeOff, .slot = "torso"}});
	CHECK(game.get_outfit_version(0) != version);
	CHECK(game.get_outfit(0, false).empty());
	// without points, nothing happens
	tick({.command = game::PlayerInput::Command{.kind = Kind::RaiseStat, .number = 1}});
	CHECK(hero.stats.strength == 1);
}

TEST_CASE("the story knows when the players come into a level and leave it")
{
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{"Episodes\\Episode_1_Extended\\story\\story.div.osi", make_story()},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()},
		{"World\\City\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	REQUIRE(game.get_level_request());
	// the same object for all levels, like in the real game
	world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game.enter(level);
	CHECK_FALSE(game.get_level_request());
	CHECK(read_messages(game) == std::vector<std::string>{"EngineRegionLoaded Valley"});

	game.request_level({.level_directory = "World/City/Main"});
	level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/City/Main", textures);
	game.enter(level);
	CHECK(read_messages(game) == std::vector<std::string>{"EngineRegionEnded Valley", "EngineRegionLoaded City"});

	// it is still the same one
	game.request_level({.level_directory = "World/City/Main"});
	game.enter(level);
	CHECK(read_messages(game).empty());
	CHECK(game.take_problems().empty());
}

TEST_CASE("enemies that die give experience and leave something behind")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const auto make_text = [](const std::string& name, const std::string& text) { return TestElement{.name = name, .attributes = {}, .children = {}, .text = text}; };
	const auto make_prototype = [&](const std::string& name, const std::string& damage)
	{
		const TestElement stats = make_element("BaseStats", {}, {make_element("Stat", {{"Type", "Experience"}, {"Value", "13"}}), make_element("Stat", {{"Type", "Sight"}, {"Value", "5"}})});
		return make_element("Character", {{"UUID", name}}, {stats, make_text("DefaultLevel", "1"), make_text("CanStillMelee", "1"), make_text("MinimumMeleeDamage", damage), make_text("MaximumMeleeDamage", damage), make_text("FactionName", "Trolls"), make_text("TreasureID", "Pockets"), make_text("DefaultScript", "fight.lua")});
	};
	const auto make_character = [](const std::string& name, const std::string& prototype, int number)
	{
		TestElement character = make_item(name, prototype, number);
		character.name = "Character";
		return character;
	};
	const std::string script = "local function BehaveNormal(id)\nwhile 1 do Script.Wait(1) end\nend\nlocal function BehaveCombatPrimary(id)\nwhile 1 do\nlocal enemy = Script.GiveEnemy()\nif enemy ~= -1 then Script.MeleeAttack(enemy, 5, 0) end\nScript.Wait(0.1)\nend\nend\n";
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story()},
		{episode + "rpgstats_characterprototypes.xml", make_xml(make_element("Characters", {}, {make_prototype("Weak", "1"), make_prototype("Strong", "1000")}))},
		{episode + "Items\\a.xml", make_xml(make_element("CRpgStats_V2_ItemManager", {}, {make_item("Locket", "Jewel", 9)}))},
		{episode + "rpgstats_alignments.xml", make_xml(make_element("Alignments", {}, {make_element("Rules", {}, {make_element("Rule", {{"First", "Evil"}, {"Second", "Player"}, {"Value", "0"}})}), make_element("Groups", {}, {make_element("Group", {{"GroupName", "Trolls"}}, {make_element("Parent", {{"ParentName", "Evil"}})})})}))},
		{episode + "Regions\\Valley\\Characters\\a.xml", make_xml(make_element("CRpgStats_V2_CharacterManager", {}, {make_character("Troll_1", "Weak", 1), make_character("Troll_2", "Strong", 5)}))},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"Scripts\\fight.lua", script},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	REQUIRE(level.characters.size() == 2);
	CHECK(level.characters[0].combat.experience == 13);
	CHECK(level.characters[1].combat.max_melee_damage == 1000);
	game.enter(level);
	read_messages(game);
	// nothing is below the characters, so everybody floats where they are put
	const auto fight = [&](float x, int max_ticks, const auto& is_over)
	{
		for (int i = 0; i < max_ticks && !is_over(); i++)
		{
			if (!game.is_dead(0)) game.get_simulation()->move_player(0, {x, -1.2f, 0.0f}, 0.0f);
			const game::PlayerInput input{.movement = {.attacks = true}};
			game.tick(std::span(&input, 1));
		}
	};
	const auto get_state = [&](std::size_t character) { return game.get_simulation()->get_characters()->get_state(character); };
	CHECK(game.get_simulation()->get_characters()->are_enemies(0, sim::Characters::to_id(0)));
	// a hit for each blow of the simulation itself, as a player in the air can't begin one
	for (int i = 0; i < 100 && !get_state(0).is_dead; i++)
	{
		game.get_simulation()->move_player(0, {10.0f, -1.2f, 0.0f}, 0.0f);
		game.tick({});
		game.get_simulation()->get_characters()->strike(0, 1.5f, 1.0f);
	}
	game.tick({});
	CHECK(get_state(0).is_dead);
	CHECK(game.get_hero(0).experience == 13);
	CHECK_FALSE(game.has_loot(0, 0));

	const std::vector<std::byte> save = game::write_save(game.save());
	fight(50.0f, 600, [&] { return game.is_dead(0); });
	CHECK(game.is_dead(0));
	CHECK(game.get_simulation()->get_player(0).is_dead);
	CHECK_FALSE(game.can_save());

	// a stronger hero has stronger enemies, which give more
	const auto get_source = [&](std::size_t character) { return game.get_simulation()->get_characters()->get_source(character); };
	const float health = get_state(1).max_health;
	game.set_hero_level(20);
	for (int i = 0; i < 20; i++) game.tick({});
	CHECK(get_source(1).combat.level == 20);
	CHECK(get_source(1).combat.experience > 13 * 20);
	CHECK(get_state(1).max_health > health * 2.0f);
	CHECK(get_state(1).health == get_state(1).max_health);

	// whoever died is there again when the players come back
	game.request_level({.level_directory = "World/Valley/Main"});
	game.enter(level);
	CHECK(get_state(0).is_on_stage);
	CHECK_FALSE(get_state(0).is_dead);
	CHECK(get_state(1).is_on_stage);

	game.load(game::read_save(save));
	REQUIRE(game.get_level_request());
	CHECK(game.get_level_request()->level_directory == "World/Valley/Main");
	game.enter(level);
	CHECK_FALSE(game.is_dead(0));
	CHECK(game.get_hero(0).experience == 13);
	// the body lies there, and the story isn't told again that the players come
	CHECK(get_state(0).is_on_stage);
	CHECK(get_state(0).is_dead);
	CHECK_FALSE(game.get_message(0));
	CHECK(game::write_save(game.save()) == save);

	// the same if the program has just been started
	game::Game other(files, {});
	other.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	other.load(game::read_save(save));
	other.enter(level);
	CHECK_FALSE(other.get_message(0));
	CHECK_FALSE(other.take_autosave_request());
	CHECK(game::write_save(other.save()) == save);

	// what the story gave to it is still there later
	game::SaveData data = game::read_save(save);
	data.item_records["locket"].owner = "troll_1";
	other.load(std::move(data));
	other.enter(level);
	other.request_level({.level_directory = "World/Valley/Main"});
	other.enter(level);
	CHECK(other.get_simulation()->get_characters()->get_state(0).is_on_stage);
	CHECK(other.get_simulation()->get_characters()->get_state(0).is_dead);
	for (int i = 0; i < 600 && !other.has_loot(0, 0); i++) other.tick({});
	CHECK(other.has_loot(0, 0));
}

TEST_CASE("groups of enemies appear near the players and stay dead")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const auto make_text = [](const std::string& name, const std::string& text) { return TestElement{.name = name, .attributes = {}, .children = {}, .text = text}; };
	const TestElement prototype = make_element("Character", {{"UUID", "ARCH_Imp"}}, {make_element("BaseStats", {}, {make_element("Stat", {{"Type", "Strength"}, {"Value", "3"}})}), make_text("FactionName", "Evil")});
	const TestElement rule = make_element("Rule", {{"First", "Evil"}, {"Second", "Player"}, {"Value", "0"}});
	const auto make_point = [](const std::string& name, const std::string& x)
	{
		const TestElement place = make_element("Trigger_PointEncounter", {{"AreaName", "Cave"}}, {make_element("NiPoint3", {{"x", x}, {"y", "0"}, {"z", "0"}})});
		return make_element("Trigger", {{"UUID", name}, {"Type", "21"}}, {make_element("Trigger", {}, {place, make_element("Trigger_base", {{"Region", "Valley"}, {"SubRegion", "Main"}})})});
	};
	const TestElement member = make_element("Archetype", {{"ArchType", "Imp"}, {"Amount", "2"}, {"Name", "Angry Imp"}, {"Level", "20"}, {"XPMod", "0.5"}, {"HPMod", "150%"}, {"MeleeMod", "-50%"}, {"DamageMod", "100%"}, {"LuaScript", "imp.lua"}});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story()},
		{episode + "rpgstats_characterprototypes.xml", make_xml(make_element("Characters", {}, {prototype}))},
		{episode + "rpgstats_alignments.xml", make_xml(make_element("Alignments", {}, {make_element("Rules", {}, {rule}), make_element("Groups", {}, {})}))},
		{episode + "rpgstats_encounters.xml", make_xml(make_element("Areas", {}, {make_element("Area", {{"ID", "cave"}}, {make_element("Encounter", {{"ID", "Imps"}, {"Freq", "10"}}, {member})})}))},
		{episode + "Triggers\\a.xml", make_xml(make_element("CRpgStats_V2_TriggerManager", {}, {make_point("Near", "20"), make_point("Far", "500")}))},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	game.enter(level);
	read_messages(game);
	const auto wait = [](game::Game& some_game) { for (int i = 0; i < sim::ticks_per_second; i++) some_game.tick({}); };
	wait(game);
	sim::Characters* characters = game.get_simulation()->get_characters();
	REQUIRE(characters->get_count() == 2);
	const world::Character& imp = characters->get_source(0);
	CHECK(imp.title == "Angry Imp");
	CHECK(imp.combat.level == 20);
	CHECK(imp.combat.strength == 20.0f);
	CHECK(imp.combat.max_melee_damage == 24);
	CHECK(imp.combat.melee_armor == 0);
	CHECK(imp.combat.magic_armor == 10);
	CHECK(imp.combat.experience == 455);
	characters->kill(0, sim::no_character);
	wait(game);

	// the other one is still there after loading, although it isn't one of the level
	const std::vector<std::byte> save = game::write_save(game.save());
	game::Game other(files, {});
	other.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	other.load(game::read_save(save));
	other.enter(level);
	wait(other);
	characters = other.get_simulation()->get_characters();
	REQUIRE(characters->get_count() == 2);
	CHECK(characters->get_state(0).is_dead != characters->get_state(1).is_dead);
	CHECK(characters->get_source(0).title == "Angry Imp");
	CHECK(characters->get_source(0).combat.level == 20);

	// but others are there when the players come back
	other.request_level({.level_directory = "World/Valley/Main"});
	other.enter(level);
	read_messages(other);
	wait(other);
	CHECK(other.get_simulation()->get_characters()->get_count() == 2);
	CHECK_FALSE(other.get_simulation()->get_characters()->get_state(0).is_dead);
	CHECK_FALSE(other.get_simulation()->get_characters()->get_state(1).is_dead);

	// with two players, everybody is there twice, but gives as much as before
	game::Game shared(files, {});
	shared.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	REQUIRE(shared.add_player({.experience = 1}) == 1);
	shared.enter(level);
	read_messages(shared);
	wait(shared);
	characters = shared.get_simulation()->get_characters();
	REQUIRE(characters->get_count() == 4);
	std::set<std::string> names;
	for (std::size_t i = 0; i < 4; i++) names.insert(characters->get_source(i).name);
	CHECK(names.size() == 4);
	CHECK(std::ranges::count_if(names, [](const std::string& name) { return name.ends_with("/copy/1"); }) == 2);
	const int64_t experience = shared.get_hero(0).experience;
	for (std::size_t i = 0; i < 4; i++) characters->kill(i, 0);
	wait(shared);
	const int64_t gained = shared.get_hero(0).experience - experience;
	CHECK(gained >= 2 * 455);
	CHECK(gained <= 2 * 455 + 2);

	// who comes back alone only finds the usual ones
	const std::vector<std::byte> shared_save = game::write_save(shared.save());
	game::Game alone(files, {});
	alone.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	alone.load(game::read_save(shared_save));
	alone.enter(level);
	wait(alone);
	CHECK(alone.get_simulation()->get_characters()->get_count() == 2);
}

TEST_CASE("the Dragon Stone leads to the Battle Tower and back")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const auto make_vector = [](const std::string& x, const std::string& y, const std::string& z) { return make_element("NiPoint3", {{"x", x}, {"y", y}, {"z", z}}); };
	const TestElement place = make_element("Trigger_Orientation", {}, {make_element("NiMatrix3", {}, {make_vector("0", "0", "1"), make_vector("0", "1", "0"), make_vector("1", "0", "0")}), make_vector("7", "8", "9")});
	const TestElement waypoint = make_element("Trigger", {{"UUID", "BTT_Waypoint"}, {"Type", "5"}}, {make_element("Trigger", {}, {place, make_element("Trigger_base", {{"Region", "001_BattleTower_Beach"}, {"SubRegion", "Main"}})})});
	const TestElement prototype = make_element("item", {{"UUID", "IT_Unique_DragonStone"}, {"ItemType", "QuestItem"}, {"CanPickUp", "1"}, {"CanInteract", "1"}});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story()},
		{episode + "rpgstats_itemprototypes.xml", make_xml(make_element("Items", {}, {prototype}))},
		{episode + "Items\\a.xml", make_xml(make_element("CRpgStats_V2_ItemManager", {}, {make_item("DragonStone", "IT_Unique_DragonStone", 1)}))},
		{episode + "Triggers\\a.xml", make_xml(make_element("CRpgStats_V2_TriggerManager", {}, {waypoint}))},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()},
		{"World\\001_BattleTower_Beach\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	const world::Level valley = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	const world::Level tower = world::load_level(files, {}, world::Episode::EgoDraconis, "World/001_BattleTower_Beach/Main", textures);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	game.enter(valley);
	read_messages(game);
	const auto tick = [&](const game::PlayerInput& input) { game.tick(std::span(&input, 1)); };
	game.get_simulation()->move_player(0, {10.0f, 0.0f, 0.0f}, 0.0f);
	tick({.interacts = true});
	const std::vector<rpg::ItemStack>& bag = game.get_hero(0).inventory.get_bag();
	const auto stone = std::ranges::find(bag, "it_unique_dragonstone", &rpg::ItemStack::prototype);
	REQUIRE(stone != bag.end());
	const game::PlayerInput use{.command = game::PlayerInput::Command{.kind = game::PlayerInput::Command::Kind::Wear, .number = uint32_t(stone - bag.begin())}};
	game.get_simulation()->move_player(0, {3.0f, 4.0f, 0.0f}, 0.0f);
	tick(use);
	REQUIRE(game.get_level_request());
	CHECK(game.get_level_request()->level_directory == "World/001_BattleTower_Beach/Main");
	CHECK(game.get_level_request()->position == glm::vec3(7.0f, 8.0f, 9.0f));
	game.enter(tower);
	read_messages(game);
	tick(use);
	REQUIRE(game.get_level_request());
	CHECK(game.get_level_request()->level_directory == "World/Valley/Main");
	CHECK(game.get_level_request()->position.y > 3.9f);
	// only once
	game.enter(valley);
	read_messages(game);
	CHECK_FALSE(game.get_level_request());

	// with others, everybody is asked who isn't close
	REQUIRE(game.add_player({}) == 1);
	sim::Simulation& simulation = *game.get_simulation();
	const auto answer = [&](game::PlayerInput::Command::Kind kind) { game.tick(std::array{game::PlayerInput(), game::PlayerInput{.command = game::PlayerInput::Command{.kind = kind}}}); };
	const auto separate = [&]
	{
		simulation.move_player(0, {0.0f, 0.0f, 0.1f}, 0.0f);
		simulation.move_player(1, {40.0f, 0.0f, 0.1f}, 0.0f);
	};
	separate();
	tick(use);
	CHECK_FALSE(game.get_level_request());
	REQUIRE(game.get_departure());
	CHECK(game.get_departure()->player == 0);
	CHECK(game.get_departure()->has_agreed == std::vector<bool>{true, false});
	answer(game::PlayerInput::Command::Kind::Decline);
	CHECK_FALSE(game.get_departure());
	CHECK_FALSE(game.get_level_request());

	// nobody waits forever
	separate();
	tick(use);
	REQUIRE(game.get_departure());
	for (int i = 0; i < 31 * sim::ticks_per_second; i++)
	{
		separate();
		tick({});
	}
	CHECK_FALSE(game.get_departure());
	CHECK_FALSE(game.get_level_request());

	SECTION("somebody agrees")
	{
		separate();
		tick(use);
		REQUIRE(game.get_departure());
		answer(game::PlayerInput::Command::Kind::Agree);
	}
	SECTION("somebody is close")
	{
		simulation.move_player(0, {0.0f, 0.0f, 0.1f}, 0.0f);
		simulation.move_player(1, {2.0f, 0.0f, 0.1f}, 0.0f);
		tick(use);
	}
	REQUIRE(game.get_level_request());
	CHECK(game.get_level_request()->level_directory == "World/001_BattleTower_Beach/Main");
	CHECK_FALSE(game.get_departure());
}

TEST_CASE("saved games have everything, and damaged ones are rejected")
{
	game::SaveData data{.episode = world::Episode::FlamesOfVengeance, .place = {.level_directory = "World/Valley/Main", .position = {1.0f, 2.0f, 3.0f}, .yaw = 0.5f}};
	data.story.goals = {story::StoryMachine::GoalState::Waiting, story::StoryMachine::GoalState::Completed};
	data.story.facts["known/4"] = {{int32_t(-5), 2.5f, std::string("Rose"), story::Value()}};
	data.character_records["rose"] = {.is_on_stage = false, .can_die = false, .faction_attitudes = {{"evil", 50}}, .place = game::LevelRequest{.level_directory = "World/Other/Main"}, .goods = {{.prototype = "apple", .amount = 3}}};
	data.item_records["chest"] = {.is_locked = true, .position = glm::vec3(4.0f), .contents = {{.prototype = "ring", .name = "her_ring", .enchantments = {"sharp"}}}};
	data.known_formulas = {"f_sharp"};
	data.item_moves = {{.item = "lift", .end = glm::vec3(3.0f), .tick = 5, .seconds = 2.0f, .is_smooth = true}};
	data.item_links = {{"sword", "lift"}};
	data.choosy_areas = {"poison"};
	data.lighting = "Night";
	data.countdown = game::Timer{.name = "Rift", .end_tick = 5};
	data.watchers = {{"tagos", "player"}};
	data.escorts = {"zeppelin"};
	data.shown_paths = {{.level_directory = "World/Valley/Main", .end = glm::vec3(9.0f), .spacing = 5.0f, .scenery = "arrow"}};
	data.staging = {.broken_traps = {"7"}, .trap_runs = {{.trap = "fire", .step = 3, .tick = 60}}, .lights = {{"orb", {.level_directory = "World/Valley/Main", .color = glm::vec3(2.0f), .outer_radius = 4.0f}}}, .carried_lights = {{"player", glm::vec3(1.0f)}}, .sound_points = {{"wind", false}}, .tint = game::ScreenTint{.edge = {1.0f, 0.0f, 0.0f}}, .creature_bonus = 1, .is_dragon_slow = true};
	data.lamps = {{"world/valley/main/lantern", false}};
	data.dragon_stone_return = game::LevelRequest{.level_directory = "World/Cave/Main"};
	data.encounters["cave_1"] = {.choice = 2, .round = 1, .tick = 9};
	data.character_records["follower"] = {.faction_opinions = {{"player", 100}}, .is_fixed = false, .leader = "player"};
	data.hidden_scenery = {"rock"};
	data.known_markers = {"cave"};
	data.closed_shrines = {"mine"};
	data.summons = {{.name = "ghost_created_1", .end_tick = 77}};
	data.can_be_dragon = true;
	data.lasting_effects = {{.effect = {.name = "Fire", .carrier = game::Effect::Carrier::Item, .object = "candle", .height = 0.5f}, .ending = "FireEnd"}};
	data.dialog_flags["talk"] = {"1;asked"};
	data.faction_attitudes[{"evil", "player"}] = 0;
	data.timers = {{.name = "Door", .end_tick = uint64_t(1) << 40u}};
	data.later_events = {{.tick = 7, .name = "Event", .parameters = {int32_t(1)}}};
	rpg::Hero& hero = data.heroes.emplace_back();
	hero.level = 9;
	hero.experience = -1;
	hero.inventory = rpg::Inventory({{.prototype = "apple"}}, {{"torso", {.prototype = "coat"}}});
	hero.skills = {{"fireball", 3}};
	hero.slots[7] = "fireball";
	hero.is_female = true;
	hero.hair = "Hero_F_Hair_A";
	hero.skill_caps["fireball"] = 10;
	hero.cooldowns = {{"fireball", 2.5f}};
	data.characters = {{.name = "troll", .prototype = "weak", .memory = {.health = 0.5f, .start_position = glm::vec3(1.0f)}}};
	const std::vector<std::byte> file = game::write_save(data);
	const game::SaveData read = game::read_save(file);
	CHECK(read.episode == data.episode);
	CHECK(read.place.position == data.place.position);
	CHECK(read.story.facts.at("known/4") == data.story.facts.at("known/4"));
	CHECK(read.character_records.at("rose").goods.at(0).amount == 3);
	CHECK(read.item_records.at("chest").contents.at(0).enchantments == std::vector<std::string>{"sharp"});
	CHECK(read.known_formulas.contains("f_sharp"));
	REQUIRE(read.item_moves.size() == 1);
	CHECK(read.item_moves[0].end == glm::vec3(3.0f));
	CHECK(read.item_links.at("sword") == "lift");
	CHECK(read.choosy_areas.contains("poison"));
	CHECK(read.lighting == "Night");
	CHECK(read.lamps == data.lamps);
	CHECK(read.staging.broken_traps.contains("7"));
	REQUIRE(read.staging.trap_runs.size() == 1);
	CHECK(read.staging.trap_runs[0].step == 3);
	CHECK(read.staging.lights.at("orb").outer_radius == 4.0f);
	CHECK(read.staging.carried_lights.contains("player"));
	CHECK(read.staging.sound_points == data.staging.sound_points);
	REQUIRE(read.staging.tint);
	CHECK(read.staging.tint->edge == glm::vec3(1.0f, 0.0f, 0.0f));
	CHECK(read.staging.creature_bonus == 1);
	CHECK(read.staging.is_dragon_slow);
	REQUIRE(read.countdown);
	CHECK(read.countdown->name == "Rift");
	CHECK(read.watchers == data.watchers);
	CHECK(read.escorts == data.escorts);
	REQUIRE(read.shown_paths.size() == 1);
	CHECK(read.shown_paths[0].end == glm::vec3(9.0f));
	CHECK(read.shown_paths[0].scenery == "arrow");
	REQUIRE(read.dragon_stone_return);
	CHECK(read.dragon_stone_return->level_directory == "World/Cave/Main");
	CHECK(read.encounters.at("cave_1").choice == 2);
	CHECK(read.character_records.at("follower").leader == "player");
	CHECK(read.character_records.at("follower").is_fixed == false);
	CHECK(read.character_records.at("follower").faction_opinions.at("player") == 100);
	CHECK(read.timers.at(0).end_tick == uint64_t(1) << 40u);
	CHECK(read.heroes.at(0).inventory.get_worn().at("torso").prototype == "coat");
	CHECK(read.known_markers == data.known_markers);
	CHECK(read.closed_shrines == data.closed_shrines);
	CHECK(read.summons.at(0).end_tick == 77);
	CHECK(read.can_be_dragon);
	CHECK(read.lasting_effects.at(0).effect.object == "candle");
	CHECK(read.lasting_effects.at(0).ending == "FireEnd");
	CHECK(read.heroes.at(0).skills == hero.skills);
	CHECK(read.heroes.at(0).slots[7] == "fireball");
	CHECK(read.heroes.at(0).is_female);
	CHECK(read.heroes.at(0).hair == "Hero_F_Hair_A");
	CHECK(read.heroes.at(0).skill_caps.at("fireball") == 10);
	CHECK(read.heroes.at(0).cooldowns == hero.cooldowns);
	CHECK(read.characters.at(0).memory.start_position == glm::vec3(1.0f));
	CHECK(game::write_save(read) == file);
	check_damaged(file, [](std::span<const std::byte> bytes) { game::read_save(bytes); });
	std::vector<std::byte> newer = file;
	newer[4] = std::byte(255);
	CHECK_THROWS_AS(game::read_save(newer), formats::FormatError);
}

TEST_CASE("quests have rewards to choose from, and points can be given back")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const auto make_text = [](const std::string& name, const std::string& text) { return TestElement{.name = name, .attributes = {}, .children = {}, .text = text}; };
	const auto make_choice = [](const std::string& item) { return make_element("Reward", {{"Item", item}, {"Choice", "1"}}); };
	const TestElement status = make_element("Item", {}, {make_text("Status", "Done"), make_text("StatusType", "Completed"), make_element("RewardIDs", {}, {make_text("Reward", "Thanks")})});
	const TestElement quests = make_element("Quests", {}, {
		make_element("QuestPrototypes", {}, {make_element("Quest", {{"name", "High and Dry"}}, {status})}),
		make_element("Rewards", {}, {make_element("RewardPrototype", {{"name", "Thanks"}, {"nbchoices", "2"}}, {make_element("Reward", {{"GoldReward", "70"}, {"XPReward", "5"}}), make_choice("Ring"), make_choice("Apple"), make_choice("Stone")})})
	});
	const TestElement prototypes = make_element("Items", {}, {
		make_element("item", {{"UUID", "Apple"}, {"ItemType", "Consumable"}, {"CanPickUp", "1"}}, {make_element("Enchantment", {{"Name", "Fresh"}})}),
		make_element("item", {{"UUID", "Ring"}, {"ItemType", "Misc"}, {"CanPickUp", "1"}}),
		make_element("item", {{"UUID", "Stone"}, {"ItemType", "Misc"}, {"CanPickUp", "1"}}),
		make_element("item", {{"UUID", "IT_Gold"}, {"ItemType", "Gold"}})
	});
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story(Action{.name = "CharacterSetQuestStatus", .arguments = {"ENGINE_Divinity", "High and Dry", "Done"}})},
		{episode + "rpgstats_questprototypes.xml", make_xml(quests)},
		{episode + "rpgstats_itemprototypes.xml", make_xml(prototypes)},
		{episode + "rpgstats_itemenchantments.xml", make_xml(make_element("enchantment", {{"EnchantmentUUID", "Fresh"}, {"EnchantmentType", "Health"}, {"Value", "5"}}))},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game.enter(level);
	using Kind = game::PlayerInput::Command::Kind;
	const auto tell = [&](game::PlayerInput::Command command)
	{
		const game::PlayerInput input{.command = std::move(command)};
		game.tick(std::span(&input, 1));
	};
	const rpg::Hero& hero = game.get_hero(0);
	for (int i = 0; i < 5 && !game.get_message(0); i++) tell({.kind = Kind::CloseContainer});

	REQUIRE(game.get_message(0));
	REQUIRE(game.get_message(0)->reward);
	const game::Reward reward = *game.get_message(0)->reward;
	CHECK(reward.quest == "High and Dry");
	CHECK(reward.left == 2);
	REQUIRE(reward.choices.size() == 3);
	// what can't be chosen is there at once
	CHECK(hero.gold == 70);
	CHECK(hero.experience == 5);
	CHECK(hero.inventory.count("ring") == 0);
	// neither more nor less than what is allowed
	tell({.kind = Kind::TakeRewards, .number = 0xffffffffu});
	tell({.kind = Kind::TakeRewards, .number = 1});
	CHECK(hero.inventory.count("ring") == 0);
	REQUIRE(game.get_message(0));
	tell({.kind = Kind::TakeRewards, .number = 5});
	CHECK(hero.inventory.count("apple") == 0);
	CHECK(hero.inventory.count("ring") + hero.inventory.count("apple") + hero.inventory.count("stone") == 2);
	CHECK_FALSE(game.get_message(0));
	tell({.kind = Kind::TakeRewards, .number = 7});
	CHECK(hero.inventory.count("ring") + hero.inventory.count("apple") + hero.inventory.count("stone") == 2);

	game.set_hero_level(3);
	const int points = hero.stat_points;
	const int strength = hero.stats.strength;
	tell({.kind = Kind::RaiseStat, .number = 1});
	CHECK(hero.stats.strength == strength + 1);
	CHECK(hero.stat_points == points - 1);
	for (int i = 0; i < 50; i++) tell({.kind = Kind::LowerStat, .number = 1});
	CHECK(hero.stats.strength == 0);
	CHECK(hero.stat_points == points + strength);
	tell({.kind = Kind::LowerStat, .number = 99});
	CHECK(hero.stat_points == points + strength);

	// only what can be used belongs into the bar, and nothing is there twice
	tell({.kind = Kind::SetSlot, .number = 2, .slot = "item:apple"});
	CHECK(hero.slots[2] == "item:apple");
	tell({.kind = Kind::SetSlot, .number = 4, .slot = "item:apple"});
	CHECK(hero.slots[4] == "item:apple");
	CHECK(hero.slots[2].empty());
	tell({.kind = Kind::SetSlot, .number = 5, .slot = "item:ring"});
	CHECK(hero.slots[5].empty());
	tell({.kind = Kind::SetSlot, .number = 1000, .slot = "item:apple"});
	tell({.kind = Kind::SetSlot, .number = 4, .slot = ""});
	CHECK(hero.slots[4].empty());
}

TEST_CASE("what players do can be sent, and damaged data is rejected")
{
	const game::PlayerInput input{
		.movement = {.direction = {0.6f, -0.8f}, .walks = true, .attacks = true, .climb = -1.0f, .aim = {0.0f, 1.0f, 0.0f}},
		.interacts = true,
		.choice = 3,
		.command = game::PlayerInput::Command{.kind = game::PlayerInput::Command::Kind::Enchant, .number = 7, .slot = "f_sharp", .target = "weapon"},
		.skill = 5,
		.ends_video = true,
		.look = game::HeroLook{.is_female = true, .head = "Head_F", .hair = "Hair", .voice = "Voice"}
	};
	const auto check = [&](const game::PlayerInput& other)
	{
		CHECK(other.movement.direction == input.movement.direction);
		CHECK((other.movement.walks && !other.movement.jumps && other.movement.attacks && other.interacts && !other.skips && other.ends_video));
		CHECK(other.movement.climb == -1.0f);
		CHECK(other.movement.aim == input.movement.aim);
		CHECK(other.choice == input.choice);
		CHECK(other.skill == input.skill);
		REQUIRE(other.command);
		CHECK(other.command->kind == input.command->kind);
		CHECK(other.command->number == 7);
		CHECK(other.command->slot == "f_sharp");
		CHECK(other.command->target == "weapon");
		REQUIRE(other.look);
		CHECK(other.look->voice == "Voice");
	};
	const std::vector<std::byte> data = game::write_input(9, input);
	CHECK(game::read_input(data).first == 9);
	check(game::read_input(data).second);
	check_damaged(data, [](std::span<const std::byte> bytes) { game::read_input(bytes); });
	const std::vector<std::byte> tick = game::write_tick({.seats = {{}, {.input = input, .last_number = 12}}});
	const game::Tick read = game::read_tick(tick);
	REQUIRE(read.seats.size() == 2);
	CHECK(read.seats[1].last_number == 12);
	check(read.seats[1].input);
	check_damaged(tick, [](std::span<const std::byte> bytes) { game::read_tick(bytes); });

	const auto change = [&](const auto& function)
	{
		game::PlayerInput changed = input;
		function(changed);
		return game::write_input(9, changed);
	};
	// nobody runs faster or sends whole books
	const game::PlayerInput fast = game::read_input(change([](game::PlayerInput& one) { one.movement.direction = {5.0f, 0.0f}; one.movement.aim = {0.0f, 0.0f, -70.0f}; })).second;
	CHECK(fast.movement.direction == glm::vec2(1.0f, 0.0f));
	CHECK(fast.movement.aim == glm::vec3(0.0f, 0.0f, -1.0f));
	CHECK(game::read_input(change([](game::PlayerInput& one) { one.movement.aim.x = std::numeric_limits<float>::quiet_NaN(); })).second.movement.aim == glm::vec3(0.0f));
	CHECK_THROWS_AS(game::read_input(change([](game::PlayerInput& one) { one.command->slot = std::string(5000, 'a'); })), formats::FormatError);
	// the direction comes after the number and the flags
	std::vector<std::byte> forged = data;
	for (std::size_t k = 0; k < 4; k++) forged.at(8 + k) = std::byte(std::array<uint8_t, 4>{0, 0, 0xa0, 0x40}[k]);
	CHECK_THROWS_AS(game::read_input(forged), formats::FormatError);

	rpg::Hero hero;
	hero.level = 12;
	hero.skills["fireball"] = 3;
	const std::vector<std::byte> hero_data = game::write_hero(hero);
	CHECK(game::read_hero(hero_data).skills.at("fireball") == 3);
	check_damaged(hero_data, [](std::span<const std::byte> bytes) { game::read_hero(bytes); });
}

TEST_CASE("cheats change the hero and lead everywhere")
{
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{"Episodes\\Episode_1_Extended\\story\\story.div.osi", make_story()},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game.enter(level);
	const rpg::Hero& hero = game.get_hero(0);
	game.set_hero_level(20);
	CHECK(hero.level == 20);
	CHECK(hero.stat_points > 0);
	CHECK(hero.skill_points > 0);
	CHECK(hero.health == float(rpg::get_max_health(hero)));
	// from there, it goes on as usual
	CHECK(hero.experience == rpg::get_needed_experience(20));
	game.set_hero_level(1000);
	CHECK(hero.level == rpg::max_level);
	game.set_hero_level(3);
	CHECK(hero.level == 3);
	game.add_to_hero(0, 0, 500);
	game.add_to_hero(0, 0, -100000);
	CHECK(hero.gold == 0);
	game.travel({.level_directory = "World/City/Main", .position = {1.0f, 2.0f, 3.0f}});
	REQUIRE(game.get_level_request());
	CHECK(game.get_level_request()->level_directory == "World/City/Main");
}

TEST_CASE("shrines lead to those that the players have found")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const auto make_vector = [](const std::string& x) { return make_element("NiPoint3", {{"x", x}, {"y", "0"}, {"z", "0"}}); };
	const auto make_trigger = [&](const std::string& name, const std::string& x) { return make_element("Trigger", {{"UUID", name}, {"Type", "2"}}, {make_element("Trigger", {}, {make_element("Trigger_Point", {}, {make_vector(x)}), make_element("Trigger_base", {{"Region", "Valley"}, {"SubRegion", "Main"}})})}); };
	const auto make_shrine = [](const std::string& item, const std::string& name) { return make_element("waypoint", {{"ItemUUID", item}, {"Name", name}, {"DestinationTrigger", item + "_Point"}}); };
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story()},
		{episode + "rpgstats_itemprototypes.xml", make_xml(make_element("Items", {}, {make_element("item", {{"UUID", "Panel"}, {"ItemType", "Trigger"}, {"CanInteract", "1"}})}))},
		{episode + "Items\\a.xml", make_xml(make_element("CRpgStats_V2_ItemManager", {}, {make_item("Village", "Panel", 0), make_item("Mine", "Panel", 10)}))},
		{episode + "Triggers\\a.xml", make_xml(make_element("CRpgStats_V2_TriggerManager", {}, {make_trigger("Village_Point", "1"), make_trigger("Mine_Point", "101")}))},
		{episode + "waypoints.xml", make_xml(make_element("waypoints", {}, {make_shrine("Village", "Village Waypoint"), make_shrine("Mine", "Old Mine")}))},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main", .position = {50.0f, 0.0f, 0.0f}});
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game.enter(level);
	read_messages(game);
	const auto tick = [&](const game::PlayerInput& input) { game.tick(std::span(&input, 1)); };
	const auto use = [&](float x)
	{
		game.get_simulation()->move_player(0, {x, 0.0f, 0.0f}, 0.0f);
		tick({.interacts = true});
	};
	// nobody knows another one
	use(0.0f);
	CHECK_FALSE(game.get_open_shrine(0));
	use(100.0f);
	REQUIRE(game.get_open_shrine(0));
	CHECK(game.get_open_shrine(0)->title == "Old Mine");
	REQUIRE(game.get_destinations(0).size() == 1);
	CHECK(game.get_destinations(0)[0]->title == "Village");
	using Kind = game::PlayerInput::Command::Kind;
	tick({.command = game::PlayerInput::Command{.kind = Kind::Travel, .number = 5}});
	CHECK(game.get_open_shrine(0));
	tick({.command = game::PlayerInput::Command{.kind = Kind::Travel, .number = 0}});
	CHECK_FALSE(game.get_open_shrine(0));
	CHECK(game.get_simulation()->get_player(0).position.x < 2.0f);
}

TEST_CASE("traps shoot at the players until they are broken, and open doors")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const auto make_vector = [](const std::string& x, const std::string& y, const std::string& z) { return make_element("NiPoint3", {{"x", x}, {"y", y}, {"z", z}}); };
	const auto make_base = [] { return make_element("Trigger_base", {{"Region", "Valley"}, {"SubRegion", "Main"}}); };
	const auto make_corner = [&](const std::string& x, const std::string& y) { return make_element("AreaPoint", {}, {make_vector(x, y, "0")}); };
	const TestElement area = make_element("Trigger", {{"UUID", "Plate"}, {"Type", "9"}}, {make_element("Trigger", {}, {make_element("Trigger_TrapArea", {{"TrapUUID", "Start"}}), make_element("Trigger_area", {}, {make_element("PolyArea", {{"Top", "5"}, {"Bottom", "-5"}}, {make_element("Points", {}, {make_corner("-2", "-2"), make_corner("2", "-2"), make_corner("2", "2"), make_corner("-2", "2")})})}), make_base()})});
	// it flies along the first axis, and the rows are in the opposite order
	const TestElement point = make_element("Trigger", {{"UUID", "Mouth"}, {"Type", "5"}}, {make_element("Trigger", {}, {make_element("Trigger_Orientation", {}, {make_element("NiMatrix3", {}, {make_vector("0", "0", "1"), make_vector("0", "1", "0"), make_vector("1", "0", "0")}), make_vector("-5", "0", "1")}), make_base()})});
	TestElement lever = make_item("Lever", "Button", 3);
	lever.attributes.emplace_back("TrapUUID", "Stop");
	const TestElement prototypes = make_element("Items", {}, {make_element("item", {{"UUID", "Button"}, {"ItemType", "Trigger"}, {"CanInteract", "1"}}), make_element("item", {{"UUID", "Gate"}, {"ItemType", "Door"}, {"CanInteract", "1"}})});
	TestElement gate = make_item("The_Gate", "Gate", 5);
	gate.attributes.emplace_back("IsLocked", "1");
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story()},
		{episode + "rpgstats_itemprototypes.xml", make_xml(prototypes)},
		{episode + "Items\\a.xml", make_xml(make_element("CRpgStats_V2_ItemManager", {}, {lever, gate}))},
		{episode + "Triggers\\a.xml", make_xml(make_element("CRpgStats_V2_TriggerManager", {}, {area, point}))},
		{episode + "traps.txt", "trap Start\nbegin\nframe 1: executeframe Auto 1 0\nframe 1: breaktrap Start 0\nend\ntrap Auto\nbegin\nframe 1: shootprojectile 3 20 Mouth 0\nframe 1: executeframe Auto 1 1\nend\ntrap Stop\nbegin\nframe 1: breaktrap Auto 0\nframe 1: unlockdoor The_Gate 0\nframe 1: opendoor The_Gate 0\nend\n"},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game.enter(level);
	read_messages(game);
	const auto wait = [&](int ticks, bool interacts)
	{
		const game::PlayerInput input{.interacts = interacts};
		for (int i = 0; i < ticks; i++) game.tick(std::span(&input, 1));
	};
	const float health = game.get_hero(0).health;
	wait(100, false);
	const float hurt = game.get_hero(0).health;
	CHECK(hurt < health);
	// it goes on by itself
	wait(100, false);
	CHECK(game.get_hero(0).health < hurt);
	const std::size_t gate_number = std::size_t(std::ranges::find(level.items, "the_gate", &world::Item::id) - level.items.begin());
	REQUIRE(gate_number < level.items.size());
	CHECK_FALSE(game.find_motion(gate_number));
	game.get_simulation()->move_player(0, {30.0f, 0.0f, 0.0f}, 0.0f);
	wait(1, true);
	wait(150, false);
	REQUIRE(game.find_motion(gate_number));
	CHECK(game.find_motion(gate_number)->name == "opening");
	CHECK(game.get_simulation()->get_characters()->get_projectiles().empty());
	// not even for whoever steps onto it again
	game.get_simulation()->move_player(0, {0.0f, 0.0f, 0.0f}, 0.0f);
	const float rest = game.get_hero(0).health;
	wait(150, false);
	CHECK(game.get_hero(0).health >= rest);
}

TEST_CASE("the items of different stories stay apart")
{
	world::ItemData data;
	data.prototypes["sword"] = {.name = "sword", .type = "Weapon", .slots = {"handR"}};
	data.prototypes["letter"] = {.name = "letter", .type = "QuestItem"};
	data.prototypes["apple"] = {.name = "apple", .type = "Consumable"};
	const auto list = [](const rpg::Hero& hero)
	{
		std::set<std::string> found;
		for (const rpg::ItemStack& stack : hero.inventory.get_bag()) found.insert(stack.prototype + ":" + stack.name);
		for (const auto& [slot, stack] : hero.inventory.get_worn()) found.insert(slot + "=" + stack.prototype + ":" + stack.name);
		return found;
	};
	using Items = std::set<std::string>;
	const rpg::Hero home{.inventory = rpg::Inventory({{.prototype = "letter"}, {.prototype = "letter", .name = "old_letter"}, {.prototype = "apple", .amount = 3}}, {{"handR", {.prototype = "sword", .name = "old_sword"}}})};
	rpg::Hero guest = game::prepare_visit(home, data);
	CHECK(list(guest) == Items{"apple:", "handR=sword:guest/old_sword"});
	// going from one to the next doesn't mark them twice
	CHECK(list(game::prepare_visit(guest, data)) == list(guest));

	guest.inventory.add({.prototype = "sword", .name = "new_sword"}, data);
	guest.inventory.add({.prototype = "sword", .name = "later_sword"}, data);
	const rpg::Hero back = game::return_home(guest, home, data);
	CHECK(list(back) == Items{"letter:", "letter:old_letter", "apple:", "sword:", "handR=sword:old_sword"});
	// as often as it is saved
	CHECK(list(game::return_home(guest, back, data)) == list(back));

	// what was found after the saved game is gone
	rpg::Hero saved{.inventory = rpg::Inventory({{.prototype = "sword", .name = "new_sword"}}, {})};
	game::settle_items(saved, guest);
	CHECK(list(saved).empty());
	CHECK(list(guest) == Items{"apple:", "sword:new_sword", "handR=sword:guest/old_sword"});
	game::hand_over(guest, saved);
	CHECK(list(saved) == Items{"sword:new_sword"});
	CHECK(list(guest) == Items{"apple:", "handR=sword:guest/old_sword"});
	// each of them exists only once
	guest.inventory.add({.prototype = "sword", .name = "new_sword"}, data);
	game::hand_over(guest, saved);
	CHECK(saved.inventory.get_bag().size() == 1);
}

TEST_CASE("nobody else can play in the intro")
{
	const auto is_intro = [](world::Episode episode, const std::string& level) { return game::Game::is_intro(episode, level); };
	CHECK(is_intro(world::Episode::EgoDraconis, "World/004_Tutorial/Main"));
	CHECK(is_intro(world::Episode::EgoDraconis, "world/004_tutorial/subregions/Tut_House"));
	CHECK_FALSE(is_intro(world::Episode::EgoDraconis, "World/BrokenValley_2/Main"));
	CHECK_FALSE(is_intro(world::Episode::EgoDraconis, ""));
	CHECK_FALSE(is_intro(world::Episode::FlamesOfVengeance, "World/004_Tutorial/Main"));
}

TEST_CASE("everybody chooses an own way in the intro")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const auto make_weapon = [](const std::string& name) { return make_element("item", {{"UUID", name}, {"ItemType", "Weapon"}, {"ItemSubType", "WeaponSword2H"}, {"CanPickUp", "1"}}, {make_element("preferredslots", {}, {make_element("preferredslot", {{"PreferredSlot", "handR"}})})}); };
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story()},
		{episode + "rpgstats_itemprototypes.xml", make_xml(make_element("Items", {}, {make_weapon("EQ_Weapons_Tutorial_Mace"), make_weapon("EQ_Weapons_Tutorial_Sword")}))},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\004_Tutorial\\Main\\StaticMeshes.nif", make_level_file()},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	const world::Level intro = world::load_level(files, {}, world::Episode::EgoDraconis, "World/004_Tutorial/Main", textures);
	const world::Level valley = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/004_Tutorial/Main"});
	game.enter(intro);
	REQUIRE(game.add_player({}) == 1);
	REQUIRE(game.is_intro());
	CHECK(game.get_hero(0).stats.vitality == 0);
	CHECK(game.get_hero(1).stat_points == 0);
	const auto count = [&](std::size_t player, const char* weapon) { return game.get_hero(player).inventory.count(weapon); };
	const auto choose = [&](std::size_t player, rpg::Path path) { game.choose_path(player, path); };

	CHECK_FALSE(game.can_leave_intro());
	choose(0, rpg::Path::Wizard);
	CHECK_FALSE(game.can_leave_intro());
	choose(1, rpg::Path::Wizard);
	CHECK(game.can_leave_intro());
	// each has an own weapon
	CHECK(count(0, "eq_weapons_tutorial_mace") == 1);
	CHECK(count(1, "eq_weapons_tutorial_mace") == 1);
	// only one of them changes the mind
	choose(1, rpg::Path::Warrior);
	CHECK(game.get_hero(0).path == rpg::Path::Wizard);
	CHECK(game.get_hero(0).stats.intelligence == 4);
	CHECK(game.get_hero(1).stats.intelligence == 1);
	CHECK(game.get_hero(1).stats.strength == 4);
	CHECK(count(1, "eq_weapons_tutorial_mace") == 0);
	CHECK(count(1, "eq_weapons_tutorial_sword") == 1);
	CHECK(count(0, "eq_weapons_tutorial_mace") == 1);

	// it is saved
	const game::SaveData save = game::read_save(game::write_save(game.save()));
	CHECK(save.heroes.at(0).path == rpg::Path::Wizard);

	// who comes later or has seen more doesn't have to choose, but gets as much
	game.request_level({.level_directory = "World/Valley/Main"});
	game.enter(valley);
	REQUIRE(game.add_player({}) == 2);
	CHECK(game.get_hero(2).path == rpg::Path::Finished);
	CHECK(game.get_hero(2).stat_points == 8);
	CHECK(game.get_hero(2).level == 1);
	CHECK(game.get_hero(0).stat_points == 0);
	choose(2, rpg::Path::Wizard);
	CHECK(game.get_hero(2).stats.intelligence == 0);
}

TEST_CASE("whom the story knows stays dead")
{
	const std::string episode = "Episodes\\Episode_1_Extended\\";
	const auto make_character = [](const std::string& name, int number)
	{
		TestElement character = make_item(name, "Troll", number);
		character.name = "Character";
		return character;
	};
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive({
		{episode + "story\\story.div.osi", make_story(Action{.name = "CharacterStopEffect", .arguments = {"CHARACTER_Known_Troll"}})},
		{episode + "rpgstats_characterprototypes.xml", make_xml(make_element("Characters", {}, {make_element("Character", {{"UUID", "Troll"}})}))},
		{episode + "Regions\\Valley\\Characters\\a.xml", make_xml(make_element("CRpgStats_V2_CharacterManager", {}, {make_character("Known_Troll", 1), make_character("Other_Troll", 5)}))},
		{"Scripts\\CoreLibrary.lua", "--"},
		{"World\\Valley\\Main\\StaticMeshes.nif", make_level_file()}
	}))});
	model::TextureCache textures(files);
	const world::Level level = world::load_level(files, {}, world::Episode::EgoDraconis, "World/Valley/Main", textures);
	game::Game game(files, {});
	game.start(game::LevelRequest{.level_directory = "World/Valley/Main"});
	game.enter(level);
	read_messages(game);
	REQUIRE(game.get_simulation()->get_characters()->get_count() == 2);
	for (std::size_t i = 0; i < 2; i++) game.get_simulation()->get_characters()->kill(i, sim::no_character);
	game.tick({});
	game.request_level({.level_directory = "World/Valley/Main"});
	game.enter(level);
	const sim::Characters& characters = *game.get_simulation()->get_characters();
	for (std::size_t i = 0; i < 2; i++) CHECK(characters.get_state(i).is_on_stage == (characters.get_source(i).name == "Other_Troll"));
}
