#include <algorithm>
#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "rpg/combat.hpp"
#include "rpg/crafting.hpp"
#include "rpg/creature.hpp"
#include "rpg/equipment.hpp"
#include "rpg/hero.hpp"
#include "rpg/inventory.hpp"
#include "rpg/skills.hpp"
#include "rpg/treasure.hpp"

namespace
{
world::ItemData make_data()
{
	world::ItemData data;
	const auto add = [&](world::ItemPrototype prototype) { data.prototypes[prototype.name] = std::move(prototype); };
	add({.name = "sword", .type = "Weapon", .sub_type = "WeaponSword1H", .slots = {"handL", "handR"}, .min_level = 1, .max_level = 5, .min_damage = 2, .max_damage = 4});
	add({.name = "axe", .type = "Weapon", .sub_type = "WeaponAxe1H", .slots = {"handL", "handR"}, .min_level = 6, .max_level = 9, .min_damage = 5, .max_damage = 6});
	add({.name = "bow", .type = "Weapon", .sub_type = "WeaponBow", .slots = {"handL"}, .min_level = 1, .max_level = 9, .min_damage = 3, .max_damage = 5});
	add({.name = "shield", .type = "Weapon", .sub_type = "WeaponShield", .slots = {"handL"}, .melee_armor = 3});
	add({.name = "armor", .type = "Armor", .slots = {"torso"}, .melee_armor = 2, .magic_armor = 1});
	add({.name = "apple", .type = "Consumable"});
	add({.name = "it_gold", .type = "Gold"});
	data.groups["weapons"] = {"sword", "axe"};
	data.groups["money"] = {"gold"};
	return data;
}
} // namespace

TEST_CASE("things of the same kind are together in the bag")
{
	const world::ItemData data = make_data();
	rpg::Inventory inventory;
	inventory.add({.prototype = "apple", .amount = 2}, data);
	inventory.add({.prototype = "apple"}, data);
	inventory.add({.prototype = "apple", .name = "rose_apple"}, data);
	inventory.add({.prototype = "sword"}, data);
	inventory.add({.prototype = "sword"}, data);
	CHECK(inventory.get_bag().size() == 4);
	CHECK(inventory.count("Apple") == 4);
	CHECK(inventory.remove_named("Rose_Apple"));
	CHECK_FALSE(inventory.remove_named("Rose_Apple"));
	CHECK(inventory.remove("apple", 2) == 2);
	CHECK(inventory.remove("apple", 5) == 1);
	CHECK(inventory.count("apple") == 0);
}

TEST_CASE("one has two hands")
{
	const world::ItemData data = make_data();
	rpg::Inventory inventory;
	for (const char* const name : {"sword", "axe", "bow", "shield", "apple"}) inventory.add({.prototype = name}, data);
	const auto wear = [&](std::string_view name)
	{
		const auto stack = std::ranges::find(inventory.get_bag(), name, &rpg::ItemStack::prototype);
		REQUIRE(stack != inventory.get_bag().end());
		return inventory.wear(std::size_t(stack - inventory.get_bag().begin()), data);
	};
	const auto get = [&](const std::string& slot) { return inventory.get_worn().contains(slot) ? inventory.get_worn().at(slot).prototype : std::string(); };
	CHECK(wear("sword"));
	CHECK(get("handR") == "sword");
	CHECK(wear("axe"));
	CHECK(get("handL") == "axe");
	CHECK(wear("shield"));
	CHECK(get("handL") == "shield");
	CHECK(get("handR") == "sword");
	// that needs both
	CHECK(wear("bow"));
	CHECK(get("handL") == "bow");
	CHECK(get("handR").empty());
	CHECK(wear("sword"));
	CHECK(get("handL").empty());
	CHECK_FALSE(wear("apple"));
	CHECK_FALSE(inventory.wear(100, data));
	CHECK(inventory.get_bag().size() == 4);
}

TEST_CASE("what one wears and has learned makes one stronger")
{
	const world::ItemData data = make_data();
	rpg::Hero hero;
	CHECK(rpg::get_damage(hero, data).max == 2);
	CHECK(rpg::get_max_health(hero) == 64);
	hero.inventory.add({.prototype = "sword"}, data);
	hero.inventory.add({.prototype = "armor"}, data);
	hero.inventory.wear(0, data);
	hero.inventory.wear(0, data);
	hero.stats.strength = 11;
	CHECK(rpg::get_damage(hero, data).min == 7);
	CHECK(rpg::get_damage(hero, data).max == 9);
	CHECK(rpg::get_armor(hero, data).melee == 2);
	CHECK(rpg::get_armor(hero, data).magic == 1);
}

TEST_CASE("experience leads to levels")
{
	rpg::Hero hero;
	CHECK(rpg::add_experience(hero, rpg::get_needed_experience(2) - 1) == 0);
	CHECK(hero.level == 1);
	CHECK(rpg::add_experience(hero, 1) == 1);
	CHECK(hero.level == 2);
	CHECK(hero.stat_points == 4);
	CHECK(hero.health == float(rpg::get_max_health(hero)));
	CHECK(rpg::add_experience(hero, rpg::get_needed_experience(5) - hero.experience) == 3);
	CHECK(rpg::add_experience(hero, -100) == 0);
	CHECK(hero.level == 5);
}

TEST_CASE("treasures fit the level")
{
	world::ItemData data = make_data();
	data.treasures["chest"] = {.min_amount = 3, .max_amount = 3, .entries = {{.group = "weapons", .frequency = 1}}};
	data.treasures["trader"] = {.min_amount = 0, .max_amount = 0, .entries = {{.group = "apple", .frequency = -50}, {.group = "weapons", .frequency = 1}}};
	data.treasures["empty"] = {.min_amount = 5, .max_amount = 5, .entries = {{.group = "dummy", .frequency = 100}}};
	data.treasures["purse"] = {.min_amount = 2, .max_amount = 2, .entries = {{.group = "money", .frequency = 1}}};
	rpg::Random random(1);
	const std::vector<rpg::ItemStack> weak = rpg::roll_treasure(data, "Chest", 2, random);
	CHECK(weak.size() == 3);
	CHECK(std::ranges::all_of(weak, [](const rpg::ItemStack& stack) { return stack.prototype == "sword"; }));
	CHECK(rpg::roll_treasure(data, "chest", 7, random).front().prototype == "axe");
	const std::vector<rpg::ItemStack> goods = rpg::roll_treasure(data, "trader", 1, random);
	REQUIRE(goods.size() == 1);
	CHECK(goods[0].amount == 50);
	CHECK(rpg::roll_treasure(data, "empty", 1, random).empty());
	CHECK(rpg::roll_treasure(data, "nothing", 1, random).empty());
	const std::vector<rpg::ItemStack> purse = rpg::roll_treasure(data, "purse", 1, random);
	REQUIRE(purse.size() == 1);
	CHECK(purse[0].prototype == "it_gold");
	CHECK(purse[0].amount >= 8);
	CHECK(purse[0].amount <= 22);
	data.treasures["hoard"] = {.min_amount = 0, .max_amount = 0, .entries = {{.group = "money", .frequency = -125}}};
	CHECK(rpg::roll_treasure(data, "hoard", 9, random).at(0).amount == 125);
}

TEST_CASE("the health of characters comes from their level and vitality")
{
	// as that of the original's armored boar
	const rpg::Fighter boar = rpg::make_fighter(world::CombatValues{.level = 26, .vitality = 26.0f, .strength = 26.0f, .extra_health = 366.0f, .min_melee_damage = 18, .max_melee_damage = 30});
	CHECK(boar.max_health == 578.0f);
	CHECK(boar.melee_damage.min == 31);
	CHECK(boar.melee_damage.max == 43);
	// dummies for training have nothing at all
	CHECK(rpg::make_fighter(world::CombatValues{.level = 0, .extra_health = -100.0f}).max_health == 1.0f);
}

TEST_CASE("armor holds off a part of the damage of its kind")
{
	rpg::Fighter defender{.level = 5, .armor = {.melee = 35}};
	CHECK(rpg::get_protection(defender, rpg::DamageKind::Melee, 5) == 0.5f);
	CHECK(rpg::get_protection(defender, rpg::DamageKind::Ranged, 5) == 0.0f);
	// it helps less against stronger ones, and never against everything
	CHECK(rpg::get_protection(defender, rpg::DamageKind::Melee, 20) < 0.5f);
	defender.armor.melee = 100000;
	CHECK(rpg::get_protection(defender, rpg::DamageKind::Melee, 5) < 0.7f);
}

TEST_CASE("blows do the damage of the weapon")
{
	rpg::Random random(3);
	const rpg::Fighter attacker{.level = 5, .melee_damage = {.min = 10, .max = 20}};
	const rpg::Fighter bare;
	const rpg::Fighter armored{.armor = {.melee = 35}};
	for (int i = 0; i < 200; i++)
	{
		const rpg::Blow blow = rpg::roll_blow(attacker, bare, rpg::DamageKind::Melee, 1.0f, random);
		CHECK(blow.damage >= 10.0f);
		CHECK(blow.damage <= 20.0f);
		CHECK_FALSE(blow.is_critical);
		CHECK(rpg::roll_blow(attacker, armored, rpg::DamageKind::Melee, 1.0f, random).damage <= 10.0f);
	}
	// it has no bow, but whatever hits hurts
	CHECK(rpg::roll_blow(attacker, bare, rpg::DamageKind::Ranged, 1.0f, random).damage == 1.0f);
	const rpg::Fighter lucky{.melee_damage = {.min = 10, .max = 10}, .critical_chance = 100.0f};
	const rpg::Blow critical = rpg::roll_blow(lucky, bare, rpg::DamageKind::Melee, 1.5f, random);
	CHECK(critical.is_critical);
	CHECK(critical.damage == 30.0f);
}

TEST_CASE("weapons are in the hands or on the back")
{
	world::ItemData data = make_data();
	data.prototypes["sword"].mesh = "Sword_A";
	data.prototypes["bow"].mesh = "Bow_A";
	rpg::Inventory inventory;
	CHECK(rpg::get_weapon_name(inventory, data) == "ua");
	inventory.add({.prototype = "sword"}, data);
	REQUIRE(inventory.wear(0, data));
	CHECK(rpg::get_weapon_name(inventory, data) == "1h");
	CHECK(rpg::get_worn_meshes(inventory, data, true) == std::map<std::string, std::string>{{"handR", "Sword_A"}});
	CHECK(rpg::get_worn_meshes(inventory, data, false) == std::map<std::string, std::string>{{"weaponSlotBack", "Sword_A"}});
	inventory.add({.prototype = "shield"}, data);
	REQUIRE(inventory.wear(0, data));
	CHECK(rpg::get_weapon_name(inventory, data) == "1hsh");
	inventory.add({.prototype = "bow"}, data);
	REQUIRE(inventory.wear(0, data));
	CHECK(rpg::get_weapon_name(inventory, data) == "bow");
}

TEST_CASE("potions work over time and only for a while")
{
	world::ItemData data = make_data();
	data.prototypes["small"] = {.name = "small", .type = "Consumable", .effects = {{.type = "healing", .value = 20, .seconds = 5, .description = {}}}};
	data.prototypes["large"] = {.name = "large", .type = "Consumable", .effects = {{.type = "healing", .value = 50, .seconds = 5, .description = {}}}};
	data.prototypes["tonic"] = {.name = "tonic", .type = "Consumable", .effects = {{.type = "strength", .value = 10, .seconds = 3, .description = {}}}};
	rpg::Hero hero;
	const float full = float(rpg::get_max_health(hero));
	for (const char* const name : {"apple", "large", "small", "tonic"}) hero.inventory.add({.prototype = name}, data);
	hero.health = full;
	CHECK_FALSE(rpg::find_health_item(hero, data));
	const auto find = [&](float missing)
	{
		hero.health = full - missing;
		const std::optional<std::size_t> item = rpg::find_health_item(hero, data);
		return item ? hero.inventory.get_bag()[*item].prototype : std::string();
	};
	// not more than is needed, but as much as possible
	CHECK(find(10.0f) == "small");
	CHECK(find(30.0f) == "large");
	CHECK(find(60.0f) == "large");
	CHECK_FALSE(rpg::find_mana_item(hero, data));

	rpg::consume(hero, data.prototypes["large"]);
	rpg::tick_effects(hero, 2.5f);
	CHECK(std::abs(hero.health - (full - 35.0f)) < 0.01f);
	// the last tick doesn't give more than there is
	rpg::tick_effects(hero, 10.0f);
	CHECK(std::abs(hero.health - (full - 10.0f)) < 0.01f);
	CHECK(hero.effects.empty());
	rpg::consume(hero, data.prototypes["small"]);
	rpg::tick_effects(hero, 5.0f);
	CHECK(hero.health == full);

	const int damage = rpg::get_damage(hero, data).min;
	rpg::consume(hero, data.prototypes["tonic"]);
	rpg::consume(hero, data.prototypes["tonic"]);
	CHECK(rpg::get_stats(hero).strength == 10);
	CHECK(rpg::get_damage(hero, data).min == damage + 5);
	rpg::tick_effects(hero, 3.0f);
	CHECK(rpg::get_stats(hero).strength == 0);
	CHECK_FALSE(rpg::can_consume(data.prototypes["apple"]));
}

TEST_CASE("skills are learned for points and used for mana")
{
	world::SkillData data;
	const world::Skill::Place place{.column = 0, .row = 0};
	data.skills["fireball"] = {.name = "Fireball", .levels = {{.cost = 20, .cooldown = 2.0f, .required_level = 1}, {.cost = 30, .cooldown = 2.0f, .required_level = 3}}, .place = place};
	data.skills["fatigue consumption"] = {.name = "Fatigue Consumption", .levels = {{.required_level = 1, .parameters = {50.0f}}}, .place = place};
	data.skills["claw"] = {.name = "Claw", .levels = {{.cost = 1}}, .place = {}, .first_level = 1};
	rpg::Hero hero;
	rpg::begin_skills(hero, data);
	CHECK(hero.skills.empty());
	CHECK(rpg::can_learn(hero, data, "Fireball") == rpg::LearnResult::NoPoints);
	CHECK(rpg::can_use(hero, data, "Fireball") == rpg::UseResult::Unknown);
	hero.skill_points = 5;
	CHECK(rpg::learn(hero, data, "Fireball"));
	CHECK(hero.skill_points == 4);
	CHECK(hero.slots[0] == "fireball");
	// others can't be learned by players
	CHECK_FALSE(rpg::learn(hero, data, "Claw"));
	CHECK(rpg::can_learn(hero, data, "Fireball") == rpg::LearnResult::LevelTooLow);
	hero.level = 3;
	CHECK(rpg::learn(hero, data, "Fireball"));
	CHECK(rpg::can_learn(hero, data, "Fireball") == rpg::LearnResult::NoMoreLevels);

	hero.mana = 50.0f;
	CHECK(rpg::use(hero, data, "Fireball"));
	CHECK(hero.mana == 20.0f);
	CHECK(rpg::can_use(hero, data, "fireball") == rpg::UseResult::NotReady);
	rpg::tick_cooldowns(hero, 1.0f);
	CHECK(rpg::get_cooldown_part(hero, data, "Fireball") == 0.5f);
	rpg::tick_cooldowns(hero, 1.0f);
	CHECK(rpg::can_use(hero, data, "fireball") == rpg::UseResult::NoMana);
	// what always works has no slot and can't be used
	CHECK(rpg::learn(hero, data, "Fatigue Consumption"));
	CHECK(hero.slots[1].empty());
	CHECK(rpg::can_use(hero, data, "Fatigue Consumption") == rpg::UseResult::Unknown);
	CHECK(rpg::use(hero, data, "Fireball"));
	CHECK(hero.mana == 5.0f);
	rpg::set_skill_level(hero, data, "Fireball", 0);
	CHECK(hero.slots[0].empty());
	CHECK(rpg::get_skill_level(hero, "Fireball") == 0);
}

TEST_CASE("levels of skills can be given back, but not those that were gifts")
{
	world::SkillData data;
	const world::Skill::Place place{.column = 0, .row = 0};
	data.skills["fireball"] = {.name = "Fireball", .levels = {{.cost = 20}, {.cost = 20}, {.cost = 20}, {.cost = 20}}, .place = place};
	data.skills["dragon burst"] = {.name = "Dragon Burst", .levels = {{.cost = 20}, {.cost = 20}}, .place = place, .first_level = 1};
	rpg::Hero hero;
	rpg::begin_skills(hero, data);
	hero.skill_points = 2;
	CHECK_FALSE(rpg::unlearn(hero, data, "Fireball"));
	CHECK(rpg::learn(hero, data, "Fireball"));
	rpg::give_skill_level(hero, data, "Fireball", 2);
	CHECK(rpg::learn(hero, data, "Fireball"));
	CHECK(rpg::get_learned_level(hero, "Fireball") == 3);
	// somebody who has taken it out of the bar doesn't get it back there
	hero.slots[0].clear();
	CHECK(rpg::unlearn(hero, data, "Fireball"));
	CHECK(rpg::unlearn(hero, data, "Fireball"));
	CHECK(hero.slots[0].empty());
	CHECK_FALSE(rpg::unlearn(hero, data, "Fireball"));
	CHECK(rpg::get_learned_level(hero, "Fireball") == 1);
	CHECK(hero.skill_points == 2);
	rpg::give_skill_level(hero, data, "Fireball", 0);
	CHECK(hero.given_skills.empty());

	CHECK(rpg::get_dragon_points(hero, data) == 1);
	CHECK_FALSE(rpg::can_unlearn(hero, data, "Dragon Burst"));
	CHECK(rpg::learn(hero, data, "Dragon Burst"));
	CHECK(rpg::get_dragon_points(hero, data) == 0);
	CHECK(rpg::unlearn(hero, data, "Dragon Burst"));
	CHECK(rpg::get_dragon_points(hero, data) == 1);

	hero.slots[3] = "item:potion";
	CHECK(rpg::get_slots(hero)[3] == "item:potion");
}

TEST_CASE("what always works makes a hero stronger")
{
	const world::ItemData items = make_data();
	world::SkillData skills;
	const auto add = [&](const char* name, std::vector<float> parameters) { skills.skills[name] = {.name = name, .levels = {{.parameters = std::move(parameters)}}, .place = world::Skill::Place()}; };
	add("single handed weapon expertise", {50.0f});
	add("unarmed expertise", {900.0f});
	add("death blow", {3.0f});
	add("evade", {10.0f});
	rpg::Hero hero;
	hero.inventory.add({.prototype = "sword"}, items);
	REQUIRE(hero.inventory.wear(0, items));
	const rpg::Fighter before = rpg::make_fighter(hero, items, skills);
	for (const auto& [name, skill] : skills.skills) hero.skills[name] = 1;
	rpg::Fighter fighter = rpg::make_fighter(hero, items, skills);
	CHECK(before.melee_damage.max == 4);
	CHECK(fighter.melee_damage.max == 6);
	CHECK(fighter.critical_chance == before.critical_chance + 3.0f);
	CHECK(fighter.evasion == 10.0f);
	hero.effects = {{.type = "melee damage", .value = -100.0f, .duration = 1.0f, .seconds = 1.0f}, {.type = "magic armor", .value = 7.0f, .duration = 1.0f, .seconds = 1.0f}};
	fighter = rpg::make_fighter(hero, items, skills);
	CHECK(fighter.melee_damage.min == 0);
	CHECK(fighter.armor.magic == before.armor.magic + 7);
}

TEST_CASE("a dragon has skills, points and health of its own")
{
	world::SkillData data;
	data.skills["dragon burst"] = {.name = "Dragon Burst", .levels = {{.cost = 20, .cooldown = 5.0f, .required_level = 1}, {.cost = 30, .cooldown = 5.0f, .required_level = 1}}, .place = world::Skill::Place{.column = 0, .row = 11}};
	rpg::Hero hero;
	hero.level = 2;
	data.skills["fireball"] = {.name = "Fireball", .levels = {{.cost = 20}}, .place = {}};
	hero.slots[0] = "fireball";
	hero.health = float(rpg::get_max_health(hero)) / 2.0f;
	CHECK(rpg::get_dragon_points(hero, data) == 2);
	CHECK(rpg::learn(hero, data, "Dragon Burst"));
	CHECK(rpg::learn(hero, data, "Dragon Burst"));
	CHECK(rpg::get_dragon_points(hero, data) == 0);
	CHECK(hero.skill_points == 0);
	rpg::set_skill_level(hero, data, "fireball", 1);
	CHECK(rpg::get_slots(hero) == hero.slots);
	const float health = hero.health;
	const int max_health = rpg::get_max_health(hero);
	rpg::set_dragon(hero, world::DragonStats{.level = 2, .vitality = 50, .spirit = 50}, world::ItemData{});
	CHECK(rpg::get_max_health(hero) > max_health);
	CHECK(std::abs(hero.health - float(rpg::get_max_health(hero)) / 2.0f) < 0.01f);
	CHECK_FALSE(std::ranges::contains(rpg::get_slots(hero), std::string("fireball")));
	CHECK(std::ranges::contains(rpg::get_slots(hero), std::string("dragon burst")));
	CHECK(rpg::is_dragon_skill("Island Cleaner"));
	rpg::set_dragon(hero, std::nullopt, world::ItemData{});
	CHECK(std::abs(hero.health - health) < 0.01f);
	CHECK(rpg::get_slots(hero)[0] == "fireball");
}

TEST_CASE("what one wears raises values and skills")
{
	world::ItemData data;
	data.prototypes["ring"] = {.name = "Ring", .type = "Equipment", .slots = {"RingL"}, .modifiers = {{.type = "strength", .value = 10.0f}, {.type = "hpflatmods", .value = 50.0f}, {.type = "vitality", .value = 100.0f, .is_percent = true}}, .skill_boosts = {{.skill = "fireball", .levels = 2}}};
	data.prototypes["tail"] = {.name = "Tail", .type = "DragonArmor", .slots = {"tail"}, .modifiers = {{.type = "hppercentilemods", .value = 40.0f}}};
	data.prototypes["torso"] = {.name = "Torso", .type = "DragonArmor", .slots = {"torso"}};
	world::SkillData skills;
	skills.skills["fireball"] = {.name = "Fireball", .levels = {{.cost = 1}, {.cost = 2}}, .place = {}};
	rpg::Hero hero;
	hero.stats.vitality = 4;
	const int health = rpg::get_max_health(hero);
	for (const char* const name : {"ring", "tail", "torso"}) hero.inventory.add({.prototype = name, .name = {}, .amount = 1}, data);
	while (!hero.inventory.get_bag().empty()) CHECK(hero.inventory.wear(0, data));
	CHECK(hero.inventory.get_worn().contains("dragon torso"));
	rpg::update_bonuses(hero, data);
	CHECK(rpg::get_stats(hero).strength == 10);
	CHECK(rpg::get_max_health(hero) == health + 4 * 7 + 50);
	CHECK(rpg::get_skill_level(hero, "Fireball") == 2);
	CHECK(rpg::get_learned_level(hero, "Fireball") == 0);
	CHECK(rpg::find_skill_level(hero, skills, "Fireball")->cost == 2);
	rpg::set_dragon(hero, world::DragonStats{.vitality = 50}, data);
	CHECK(rpg::get_skill_level(hero, "Fireball") == 0);
	const int dragon_health = rpg::get_max_health(hero);
	hero.inventory.take_off("dragon tail", data);
	rpg::update_bonuses(hero, data);
	CHECK(rpg::get_max_health(hero) < dragon_health);
}

TEST_CASE("potions need their ingredients, and enchantments a thing that they fit to")
{
	world::ItemData data;
	data.prototypes["herb"] = {.name = "Herb", .type = "Ingredient"};
	data.prototypes["potion"] = {.name = "Potion", .type = "Consumable"};
	data.prototypes["sword"] = {.name = "Sword", .type = "Weapon", .slots = {"handR"}, .charm_slots = 1};
	data.prototypes["charm"] = {.name = "Charm", .type = "Charm", .modifiers = {{.type = "strength", .value = 5.0f}}};
	data.enchantments["healing"] = {.type = "healing", .item_type = "potions"};
	data.enchantments["sharp"] = {.type = "nxtradmg", .value = 8.0f, .item_type = "weapon"};
	data.enchantments["sharper"] = {.type = "nxtradmg", .value = 9.0f, .item_type = "weapon"};
	data.enchantments["thick"] = {.type = "rmelee", .value = 8.0f, .item_type = "armor"};
	data.formulas["f_potion"] = {.enchantment = "healing", .ingredients = {{.item = "herb", .amount = 2}}, .potion = "potion"};
	for (const char* const name : {"sharp", "sharper", "thick"}) data.formulas[std::string("f_") + name] = {.enchantment = name, .ingredients = {{.item = "herb", .amount = 1}}, .potion = {}};
	rpg::Hero hero;
	hero.inventory.add({.prototype = "herb", .name = {}, .amount = 4}, data);
	CHECK(rpg::brew(hero, data, "f_potion"));
	CHECK(hero.inventory.count("herb") == 2);
	CHECK(hero.inventory.count("potion") == 1);
	CHECK_FALSE(rpg::brew(hero, data, "f_sharp"));

	hero.inventory.add({.prototype = "sword", .name = {}, .amount = 1}, data);
	const std::size_t sword = hero.inventory.get_bag().size() - 1;
	REQUIRE(hero.inventory.wear(sword, data));
	rpg::update_bonuses(hero, data);
	const rpg::Range damage = rpg::get_damage(hero, data);
	CHECK_FALSE(rpg::enchant(hero, data, "handR", 0, "f_thick"));
	CHECK(rpg::enchant(hero, data, "handR", 0, "f_sharp"));
	// not the same kind twice
	CHECK_FALSE(rpg::enchant(hero, data, "handR", 0, "f_sharper"));
	CHECK(hero.inventory.count("herb") == 1);
	rpg::update_bonuses(hero, data);
	CHECK(rpg::get_damage(hero, data).min == damage.min + 8);
	CHECK_FALSE(rpg::enchant(hero, data, "handR", 0, "charm"));
	hero.inventory.add({.prototype = "charm", .name = {}, .amount = 2}, data);
	CHECK(rpg::enchant(hero, data, "handR", 0, "charm"));
	CHECK_FALSE(rpg::enchant(hero, data, "handR", 0, "charm"));
	rpg::update_bonuses(hero, data);
	CHECK(rpg::get_stats(hero).strength == 5);
}

TEST_CASE("lessons raise how far a skill can be learned")
{
	rpg::Hero hero;
	const world::Lesson lesson{.skill = "fireball", .max_level = 10, .gold = 100, .required_level = 2, .is_available = true};
	CHECK(rpg::can_take_lesson(hero, lesson) == rpg::LessonResult::LevelTooLow);
	hero.level = 2;
	CHECK(rpg::can_take_lesson(hero, lesson) == rpg::LessonResult::NoGold);
	hero.gold = 150;
	CHECK(rpg::take_lesson(hero, lesson));
	CHECK(hero.gold == 50);
	CHECK(rpg::get_skill_cap(hero, "Fireball") == 10);
	CHECK(rpg::can_take_lesson(hero, lesson) == rpg::LessonResult::Known);
}

TEST_CASE("a creature is as good as its limbs")
{
	world::ItemData data;
	data.prototypes["head"] = {.name = "Head", .type = "Limb", .mesh = "Creature_Head", .slots = {"head"}, .min_level = 3, .modifiers = {{.type = "hppercentilemods", .value = 50.0f}}, .parameters = "script=creature_brute.lua class=fighter skill1=creature_rushattack skilllevel1=2 skill2=creature_fatality skilllevel2=9"};
	world::SkillData skills;
	skills.skills["creature_rushattack"] = {.name = "Rush Attack", .levels = {{.parameters = {1.0f, 30.0f}}, {.parameters = {2.0f, 40.0f}}}, .place = {}};
	skills.skills["creature_fatality"] = {.name = "Fatality", .levels = {{.parameters = {10.0f}}}, .place = {}};
	rpg::Hero hero;
	hero.level = 2;
	const float health = rpg::make_fighter(rpg::make_creature(hero, data, skills, {}).combat).max_health;
	hero.inventory.add({.prototype = "head", .name = {}, .amount = 1}, data);
	CHECK_FALSE(rpg::attach_limb(hero, data, "head"));
	hero.level = 3;
	CHECK(rpg::attach_limb(hero, data, "head"));
	CHECK(hero.inventory.count("head") == 0);
	// the old one isn't lost
	CHECK(hero.inventory.get_bag().size() == 1);
	const world::Character creature = rpg::make_creature(hero, data, skills, {});
	CHECK(creature.script == "creature_brute.lua");
	CHECK(creature.held_weapons.at("head") == "Creature_Head");
	CHECK(rpg::make_fighter(creature.combat).max_health > health * 1.5f);
	REQUIRE(creature.skill_powers.size() == 2);
	CHECK(creature.skill_powers[0].second.strength == 2.0f);
	// there are no more levels than that
	CHECK(creature.skill_powers[1].second.level == 1);
	CHECK(creature.skill_powers[1].second.is_blow);
}

TEST_CASE("there are two sets of weapons")
{
	const world::ItemData data = make_data();
	rpg::Hero hero;
	for (const char* const name : {"sword", "shield", "bow"}) hero.inventory.add({.prototype = name}, data);
	hero.inventory.wear(0, data);
	hero.inventory.wear(0, data);
	REQUIRE(hero.inventory.get_worn().size() == 2);
	// the second one is empty at first
	rpg::switch_weapons(hero, data);
	CHECK(hero.has_second_weapons);
	CHECK(hero.inventory.get_worn().empty());
	const auto bow = std::ranges::find(hero.inventory.get_bag(), "bow", &rpg::ItemStack::prototype);
	hero.inventory.wear(std::size_t(bow - hero.inventory.get_bag().begin()), data);
	rpg::switch_weapons(hero, data);
	CHECK(hero.inventory.get_worn().at("handR").prototype == "sword");
	CHECK(hero.inventory.get_worn().at("handL").prototype == "shield");
	rpg::switch_weapons(hero, data);
	CHECK(hero.inventory.get_worn().at("handL").prototype == "bow");
	// one of them has been sold
	hero.inventory.remove("shield", 1);
	rpg::switch_weapons(hero, data);
	CHECK(hero.inventory.get_worn().size() == 1);
	CHECK(hero.inventory.get_worn().at("handR").prototype == "sword");
	CHECK(hero.inventory.count("bow") == 1);
}

TEST_CASE("a strong body and will shorten what is bad")
{
	rpg::Hero hero;
	hero.stats.strength = 10;
	const float usual = rpg::get_body_resistance(hero);
	CHECK(usual > 0.0f);
	hero.bonuses.points["conditionedbodyflatmods"] = 20.0f;
	CHECK(rpg::get_body_resistance(hero) > usual);
	hero.bonuses.points["conditionedbodyflatmods"] = 1.0e6f;
	CHECK(rpg::get_body_resistance(hero) <= 0.75f);
	hero.bonuses.points["indomitablewillflatmods"] = -1000.0f;
	CHECK(rpg::get_will_resistance(hero) == 0.0f);
}

TEST_CASE("characters of a higher level are like those that have it from the beginning")
{
	const world::CombatValues low{.level = 6, .vitality = 6.0f, .strength = 6.0f, .extra_health = 84.0f, .min_melee_damage = 6, .max_melee_damage = 10, .melee_armor = 3, .experience = 120};
	const world::CombatValues high = rpg::raise_level(low, 26);
	CHECK(high.level == 26);
	CHECK(rpg::make_fighter(high).max_health == 4.0f + 26.0f * (4.0f + 4.0f + 14.0f));
	CHECK(high.min_melee_damage == 18);
	CHECK(high.max_melee_damage == 30);
	CHECK(high.melee_armor == 13);
	CHECK(high.experience == 120 * rpg::get_kill_experience(26) / rpg::get_kill_experience(6));
	// nobody gets weaker
	CHECK(rpg::raise_level(low, 3).level == 6);
	CHECK(rpg::make_fighter(rpg::raise_level({.level = 0, .extra_health = -100.0f}, 20)).max_health == 1.0f);
}
