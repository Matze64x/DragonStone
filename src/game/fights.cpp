// what fights mean for the players and the story
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

#include "formats/text.hpp"
#include "game/game.hpp"
#include "rpg/combat.hpp"
#include "rpg/equipment.hpp"
#include "rpg/treasure.hpp"

namespace game
{
namespace
{
constexpr const char* player_object = "CHARACTER_Player";
constexpr const char* player_name = "player";
constexpr uint64_t help_ticks = 5 * sim::ticks_per_second / 2;

bool is_player(sim::CharacterId id)
{
	return id >= 0 && id < sim::first_character_id;
}

} // namespace

std::string Game::get_weapon_name(std::size_t player) const
{
	return rpg::get_weapon_name(heroes.at(player).inventory, item_data);
}

void Game::equip(world::Character& character) const
{
	rpg::Inventory inventory;
	const auto put_on = [&](const std::string& prototype)
	{
		inventory.add({.prototype = prototype, .name = {}, .amount = 1}, item_data);
		inventory.wear(inventory.get_bag().size() - 1, item_data);
	};
	if (const auto entries = item_data.inventories.find(character.inventory); entries != item_data.inventories.end())
	{
		for (const world::InventoryEntry& entry : entries->second)
		{
			const world::ItemPrototype* const prototype = item_data.find(entry.prototype);
			// the models have their own clothes
			if (entry.is_worn && prototype && prototype->type == "Weapon") put_on(entry.prototype);
		}
	}
	if (const auto record = character_records.find(formats::to_lower(character.name)); record != character_records.end())
	{
		for (const std::string& prototype : record->second.outfit)
		{
			if (item_data.find(prototype)) put_on(prototype);
		}
	}
	if (inventory.get_worn().empty()) return;
	character.weapon = rpg::get_weapon_name(inventory, item_data);
	character.weapon_sound = rpg::get_weapon_sound(inventory, item_data);
	character.held_weapons = rpg::get_worn_meshes(inventory, item_data, true);
	character.stowed_weapons = rpg::get_worn_meshes(inventory, item_data, false);
}

void Game::tick_hero()
{
	constexpr uint64_t rest_ticks = 5 * sim::ticks_per_second;
	// of the whole health and mana, per second
	constexpr float healing = 0.05f;
	rpg::Hero& hero = own_hero();
	// only a saved game helps then
	if (is_dead(acting)) return;
	rpg::tick_effects(hero, sim::seconds_per_tick);
	rpg::tick_cooldowns(hero, sim::seconds_per_tick);
	rpg::update_bonuses(hero, item_data);
	rpg::Fighter fighter = rpg::make_fighter(hero, item_data, skill_data);
	if (cheats.kills_at_once)
	{
		constexpr int damage = 1000000;
		fighter.melee_damage = fighter.ranged_damage = fighter.magic_damage = {.min = damage, .max = damage};
	}
	if (cheats.has_free_skills)
	{
		hero.mana = float(rpg::get_max_mana(hero));
		hero.cooldowns.clear();
	}
	simulation->set_flying(acting, cheats.is_flying);
	if (const world::Skill::Level* const regeneration = rpg::find_skill_level(hero, skill_data, "regenerate")) hero.health += fighter.max_health * regeneration->get(1) / 100.0f * sim::seconds_per_tick;
	if (tick_count > own().last_hit_tick + rest_ticks) hero.health += fighter.max_health * healing * sim::seconds_per_tick;
	// the original's values seem to be for a minute
	hero.health += hero.bonuses.get_points("hpregeneration") / 60.0f * sim::seconds_per_tick;
	hero.health = std::min(hero.health, fighter.max_health);
	const float max_mana = float(rpg::get_max_mana(hero));
	const float mana_regeneration = max_mana * healing + (hero.dragon ? hero.dragon->mana_regeneration : 0.0f) + hero.bonuses.get_points("endregeneration") / 60.0f;
	hero.mana = std::min(hero.mana + mana_regeneration * sim::seconds_per_tick, max_mana);
	simulation->get_characters()->set_player_fighter(acting, fighter);
	if (own().armed_version == own().outfit_version) return;
	own().armed_version = own().outfit_version;
	const std::string name = get_weapon_name(acting);
	const float reach = name == "ua" ? 0.9f : name == "2hsw" ? 1.7f : 1.3f;
	simulation->set_weapon(acting, {.name = name, .animation_times = setup.get_player_animation_times ? setup.get_player_animation_times(own_hero().is_female, name) : nullptr, .shoots = name == "bow", .reach = reach});
}

std::string Game::get_object(sim::CharacterId id) const
{
	if (is_player(id)) return player_object;
	const std::size_t index = std::size_t(id - sim::first_character_id);
	const sim::Characters& characters = *simulation->get_characters();
	return id >= sim::first_character_id && index < characters.get_count() ? "CHARACTER_" + characters.get_source(index).name : std::string();
}

void Game::add_blood(const sim::Characters::Report& report)
{
	const sim::Characters& characters = *simulation->get_characters();
	const std::optional<glm::vec3> middle = characters.find_middle(report.victim);
	const rpg::Fighter* const victim = characters.find_fighter(report.victim);
	if (!middle || !victim) return;
	// away from whoever has struck
	const std::optional<glm::vec3> other = characters.find_middle(report.attacker);
	const glm::vec3 way = other ? *middle - *other : glm::vec3(0.0f, 1.0f, 0.0f);
	// the effects squirt it to the left
	const float yaw = std::atan2(way.x, way.y) + std::acos(-1.0f) / 2.0f;
	const float part = report.blow.damage / std::max(victim->max_health, 1.0f);
	const std::size_t size = report.blow.is_critical || part > 0.25f ? 2 : part > 0.08f ? 1 : 0;
	static const std::array<std::string, 3> human_blood{"Blood_Small", "Blood_Medium", "Blood_Large"};
	const world::Character::Effects* const looks = is_player(report.victim) ? nullptr : &characters.get_source(std::size_t(report.victim - sim::first_character_id)).effects;
	add_effect({.name = looks ? looks->blood[size] : human_blood[size], .position = *middle, .yaw = yaw});
	if (report.blow.is_critical) add_effect({.name = looks ? looks->spark : "hit_spark", .position = *middle, .yaw = yaw});
}

void Game::handle_blow(const sim::Characters::Report& report)
{
	const sim::Characters& characters = *simulation->get_characters();
	const ActingGuard guard(*this, is_player(report.victim) ? std::size_t(report.victim) : is_player(report.attacker) ? std::size_t(report.attacker) : 0);
	const auto get_prototype = [&](sim::CharacterId id) { return is_player(id) ? std::string("CHARACTERPROTOTYPE_Player") : "CHARACTERPROTOTYPE_" + characters.get_source(std::size_t(id - sim::first_character_id)).prototype; };
	const std::string attacker = get_object(report.attacker);
	const std::string victim = get_object(report.victim);
	if (report.attacker >= sim::first_character_id && !victim.empty())
	{
		const world::Character& source = characters.get_source(std::size_t(report.attacker - sim::first_character_id));
		if (source.building) raise("BuildingAttacksCharacter", {"BUILDING_" + source.name.substr(source.name.find_last_of('/') + 1), victim});
	}
	if (report.blow.damage > 0.0f)
	{
		const std::string tag = is_player(report.victim) ? (is_dragon(acting) ? "PlayerDragon" : "Player") : characters.get_source(std::size_t(report.victim - sim::first_character_id)).sound_tag;
		const std::string object = is_player(report.victim) ? get_player_name(std::size_t(report.victim)) : formats::to_lower(characters.get_source(std::size_t(report.victim - sim::first_character_id)).name);
		if (!tag.empty()) add_sound({.kind = Sound::Kind::Event, .name = tag + "_Hit", .other_name = is_player(report.victim) ? (own_hero().is_female ? "HumanFemale_Hit" : "HumanMale_Hit") : "", .object = object});
		add_blood(report);
		constexpr std::size_t max_hit_count = 100;
		constexpr float player_height = 1.9f;
		const bool is_victim_player = is_player(report.victim);
		if ((is_victim_player || is_player(report.attacker)) && hits.size() < max_hit_count)
		{
			const std::size_t index = is_victim_player ? 0 : std::size_t(report.victim - sim::first_character_id);
			const glm::vec3 feet = is_victim_player ? own_state().position : characters.get_state(index).position;
			hits.push_back({.position = feet + glm::vec3(0.0f, 0.0f, is_victim_player ? player_height : characters.get_source(index).height), .damage = report.blow.damage, .is_critical = report.blow.is_critical, .is_player = is_victim_player, .character = index});
		}
		if (report.blow.is_critical) add_sound({.kind = Sound::Kind::Event, .name = "CriticalHit", .other_name = {}, .object = object});
	}
	if (is_player(report.attacker))
	{
		simulation->alert_player(std::size_t(report.attacker));
		end_hiding();
	}
	if (is_player(report.victim) && !is_dead(acting) && !dialog && !cutscene && !camera_shot)
	{
		simulation->alert_player(acting);
		hurt_player(acting, report.blow.damage);
	}
	apply_enchantments(report);
	const auto roll = [&](const char* name, std::size_t chance) -> const world::Skill::Level*
	{
		const world::Skill::Level* const level = rpg::find_skill_level(own_hero(), skill_data, name);
		return level && (chance == 0 || random.next_float() * 100.0f < level->get(chance)) ? level : nullptr;
	};
	if (is_player(report.attacker) && report.blow.damage > 0.0f && !is_player(report.victim) && get_weapon_name(acting) != "bow" && !is_dragon(acting))
	{
		rpg::Hero& hero = own_hero();
		if (const world::Skill::Level* const leech = roll("life leech", 2)) hero.health = std::min(hero.health + report.blow.damage * leech->get(1) / 100.0f, float(rpg::get_max_health(hero)));
		if (const world::Skill::Level* const leech = roll("mana leech", 2)) hero.mana = std::min(hero.mana + report.blow.damage * leech->get(1) / 100.0f, float(rpg::get_max_mana(hero)));
		if (const world::Skill::Level* const bleeding = roll("bleed", 1); bleeding && bleeding->get(3) > 0.0f) simulation->get_characters()->add_condition(report.attacker, report.victim, {.kind = sim::Condition::Kind::Burning, .seconds = bleeding->get(3), .value = report.blow.damage * bleeding->get(2) / 100.0f / bleeding->get(3), .look = "Bleeding"});
	}
	if (is_player(report.victim) && !is_player(report.attacker) && !is_dead(acting))
	{
		// that isn't a blow of its own, or two of them would never stop
		if (const world::Skill::Level* const reflection = roll("reflect", 0)) simulation->get_characters()->add_condition(report.victim, report.attacker, {.kind = sim::Condition::Kind::Burning, .seconds = 0.5f, .value = report.blow.damage * reflection->get(1) / 100.0f * 2.0f});
	}
	if (attacker.empty() || victim.empty()) return;
	raise("CharacterAttackedCharacter", {attacker, victim});
	raise("CharacterPrototypeAttackedCharacter", {get_prototype(report.attacker), victim});
}

void Game::handle_death(const sim::Characters::Report& report)
{
	const ActingGuard guard(*this, is_player(report.attacker) ? std::size_t(report.attacker) : 0);
	const world::Character source = simulation->get_characters()->get_source(report.character);
	const std::string name = formats::to_lower(source.name);
	character_records[name].is_dead = true;
	const bool is_own_deed = is_player(report.attacker) || simulation->get_characters()->serves_players(report.attacker);
	// all of them together give as much as the original alone
	const int count = count_copies(name);
	bool is_first = true;
	for (std::size_t i = 0; i < simulation->get_characters()->get_count() && count > 1; i++)
	{
		const std::string other = formats::to_lower(simulation->get_characters()->get_source(i).name);
		if (i != report.character && simulation->get_characters()->get_state(i).is_dead && get_first_name(other) == get_first_name(name)) is_first = false;
	}
	const int experience = source.combat.experience > 0 ? std::max(int(std::lround(float(source.combat.experience) / float(count))), 1) : 0;
	if (is_own_deed && experience > 0)
	{
		for_everyone([&]
		{
			show_notice(std::format("+ {} experience", experience));
			give_experience(experience);
		});
	}
	if (source.building) return destroy_building(source, simulation->get_characters()->get_state(report.character).position);
	ItemRecord& body = item_records[get_body_id(name)];
	body.has_treasure = true;
	body.position = simulation->get_characters()->get_state(report.character).position;
	const auto roll_treasure = [&]
	{
		const bool has_treasure = count == 1 || random.next_float() * float(count) < 1.0f;
		return has_treasure ? rpg::roll_treasure(item_data, source.combat.treasure, std::max(source.combat.level, 1), random) : std::vector<rpg::ItemStack>();
	};
	body.contents = roll_treasure();
	for (std::size_t i = 1; i < heroes.size(); i++) sessions[i].contents[get_body_id(name)] = roll_treasure();
	leave_belongings(name);
	// For the story, all of them are one, which has died with the first of them.
	if (!is_first) return;
	const std::string victim = "CHARACTER_" + (count > 1 ? get_first_name(name) : source.name);
	const std::string prototype = "CHARACTERPROTOTYPE_" + source.prototype;
	if (const std::string attacker = get_object(report.attacker); !attacker.empty())
	{
		raise("CharacterKilledCharacter", {attacker, victim});
		raise("CharacterKilledCharacterPrototype", {attacker, prototype});
	}
	raise("CharacterIsKilled", {victim});
	raise("CharacterPrototypeIsKilled", {prototype});
}

std::string Game::get_body_id(const std::string& name)
{
	return "body/" + formats::to_lower(name);
}

void Game::leave_belongings(const std::string& name)
{
	const std::string body = get_body_id(name);
	std::vector<rpg::ItemStack> belongings;
	for (auto& [item, record] : item_records)
	{
		const auto known = record.owner == name ? known_items.find(item) : known_items.end();
		if (known == known_items.end()) continue;
		belongings.push_back({.prototype = known->second.prototype, .name = item, .amount = 1});
		record.owner = body;
	}
	if (!belongings.empty()) item_records[body].contents.append_range(std::move(belongings));
}

bool Game::has_loot(std::size_t player, std::size_t character) const
{
	// first it has to lie there
	if (!simulation->get_characters()->is_at_rest(character)) return false;
	const std::string body = get_body_id(simulation->get_characters()->get_source(character).name);
	const auto record = item_records.find(body);
	if (record == item_records.end()) return false;
	const std::vector<rpg::ItemStack>* const contents = find_contents(player, body);
	// what the story knows is there for everybody
	return (contents && !contents->empty()) || std::ranges::any_of(record->second.contents, [](const rpg::ItemStack& stack) { return !stack.name.empty(); });
}

std::vector<Game::Loot> Game::list_loot(std::size_t player) const
{
	std::vector<Loot> all;
	if (!simulation) return all;
	const sim::Characters& characters = *simulation->get_characters();
	for (std::size_t i = 0; i < characters.get_count(); i++)
	{
		if (characters.get_state(i).is_on_stage && characters.get_state(i).is_dead && has_loot(player, i)) all.push_back({.id = characters.get_source(i).name, .position = characters.get_state(i).position});
	}
	for (const world::Item& item : level->items)
	{
		if (!item.debris_file.empty() && has_remains(player, item)) all.push_back({.id = item.id, .position = glm::vec3(get_item_transform(item)[3])});
	}
	for (const auto& [id, bag] : dropped_bags)
	{
		if (is_here(bag.level_directory)) all.push_back({.id = id, .position = bag.position});
	}
	return all;
}

std::optional<std::size_t> Game::find_focus(std::size_t player, glm::vec3 aim) const
{
	if (!simulation || dialog || cutscene || camera_shot || is_dead(player)) return std::nullopt;
	const sim::CharacterId focus = simulation->get_characters()->find_focus(sim::CharacterId(player), aim);
	return focus == sim::no_character ? std::nullopt : std::optional(std::size_t(focus - sim::first_character_id));
}

void Game::loot(std::size_t character)
{
	const std::string body = get_body_id(simulation->get_characters()->get_source(character).name);
	take_story_items(body);
	const std::vector<rpg::ItemStack>* const contents = find_contents(acting, body);
	if (!contents || contents->empty()) return;
	own().open_container = body;
	own().open_container_position = simulation->get_characters()->get_state(character).position;
}

void Game::apply_attitudes(std::size_t character, const CharacterRecord& record)
{
	sim::Characters& characters = *simulation->get_characters();
	for (const auto& [faction, attitude] : record.faction_attitudes) characters.set_attitude(character, faction, attitude);
	for (const auto& [faction, attitude] : record.faction_opinions) characters.set_opinion(character, faction, attitude);
	for (const auto& [name, attitude] : record.character_attitudes)
	{
		if (name == player_name)
		{
			for (std::size_t i = 0; i < simulation->get_player_count(); i++) characters.set_attitude(character, sim::CharacterId(i), attitude);
		}
		else if (const std::optional<std::size_t> other = characters.find_index(name)) characters.set_attitude(character, sim::Characters::to_id(*other), attitude);
	}
}

void Game::align_factions(const std::string& first, const std::string& second, int attitude)
{
	faction_changes[{formats::to_lower(first), formats::to_lower(second)}] = attitude;
	factions.set_attitude(first, second, attitude);
	if (simulation) simulation->get_characters()->set_factions(factions);
}

void Game::hurt_player(std::size_t player, float damage)
{
	if (is_dead(player) || tick_count < sessions.at(player).safe_end_tick) return;
	const ActingGuard guard(*this, player);
	rpg::Hero& hero = heroes.at(player);
	own().last_hit_tick = tick_count;
	if (!cheats.is_invulnerable) hero.health = std::max(hero.health - absorb_damage(damage), 0.0f);
	if (!is_dead(player)) return;
	simulation->kill_player(player);
	close_windows(player);
	own().calm_tick = tick_count;
	if (heroes.size() > 1) for_everyone([&] { if (acting != player) show_notice("Somebody has fallen and needs your help."); });
}

bool Game::is_everybody_dead() const
{
	return std::ranges::all_of(heroes, [](const rpg::Hero& hero) { return hero.health <= 0.0f; });
}

std::optional<float> Game::get_help_progress(std::size_t player) const
{
	std::optional<float> progress;
	for (std::size_t i = 0; i < sessions.size(); i++)
	{
		if (!sessions[i].helped || (i != player && sessions[i].helped != player)) continue;
		progress = std::max(progress.value_or(0.0f), std::min(float(tick_count - sessions[i].help_tick) / float(help_ticks), 1.0f));
	}
	return progress;
}

void Game::get_up(std::size_t player, float health)
{
	constexpr uint64_t safe_ticks = 2 * sim::ticks_per_second;
	const ActingGuard guard(*this, player);
	rpg::Hero& hero = own_hero();
	hero.health = float(rpg::get_max_health(hero)) * health;
	own().safe_end_tick = tick_count + safe_ticks;
	if (player < burns.size()) burns[player] = {};
	if (player < stuns.size()) stuns[player] = {};
	if (!simulation) return;
	simulation->revive_player(player);
	add_player_effect("Healing_Impact");
}

void Game::tick_help()
{
	constexpr float max_distance = 2.4f;
	constexpr float helped_health = 0.4f;
	// if nobody can come, but nobody fights either
	constexpr uint64_t calm_ticks = 12 * sim::ticks_per_second;
	constexpr float rested_health = 0.25f;
	if (heroes.size() < 2 || is_everybody_dead()) return;
	for (std::size_t i = 0; i < heroes.size(); i++)
	{
		std::optional<std::size_t>& helped = sessions[i].helped;
		if (!helped) continue;
		const bool is_disturbed = is_dead(i) || sessions[i].last_hit_tick > sessions[i].help_tick || is_stunned(i) || glm::distance(simulation->get_player(i).position, simulation->get_player(*helped).position) > max_distance;
		if (is_disturbed || !is_dead(*helped)) helped.reset();
		else if (tick_count >= sessions[i].help_tick + help_ticks) get_up(*std::exchange(helped, std::nullopt), helped_health);
	}
	bool is_calm = true;
	for (std::size_t i = 0; i < heroes.size(); i++) is_calm = is_calm && (is_dead(i) || !simulation->is_fighting(i));
	for (std::size_t i = 0; i < heroes.size(); i++)
	{
		if (!is_dead(i) || !is_calm) sessions[i].calm_tick = tick_count;
		else if (tick_count >= sessions[i].calm_tick + calm_ticks) get_up(i, rested_health);
	}
}

std::vector<std::string> Game::get_burn_looks(std::size_t player) const
{
	std::vector<std::string> looks;
	if (player < burns.size() && burns[player].end_tick > tick_count && !burns[player].look.empty() && !is_dead(player)) looks.push_back(burns[player].look);
	if (is_stunned(player) && !is_dead(player)) looks.emplace_back("Stunned");
	return looks;
}

void Game::afflict_player(std::size_t player, const sim::Condition& condition)
{
	// nobody is held forever
	constexpr float pause_seconds = 5.0f;
	if (player >= heroes.size() || is_dead(player) || is_dragon(acting) || dialog || cutscene || camera_shot) return;
	burns.resize(heroes.size());
	stuns.resize(heroes.size());
	const rpg::Hero& hero = heroes[player];
	const auto to_ticks = [](float seconds) { return uint64_t(std::max(seconds, 0.0f) * float(sim::ticks_per_second)); };
	if (condition.kind == sim::Condition::Kind::Burning)
	{
		// it doesn't get better by being hit again
		if (burns[player].end_tick > tick_count && burns[player].damage > condition.value) return;
		burns[player] = {.damage = condition.value, .end_tick = tick_count + to_ticks(condition.seconds * (1.0f - rpg::get_body_resistance(hero))), .look = condition.look};
	}
	else if (condition.kind == sim::Condition::Kind::Stunned && stuns[player].next_tick <= tick_count)
	{
		stuns[player].end_tick = tick_count + to_ticks(condition.seconds * (1.0f - rpg::get_will_resistance(hero)));
		stuns[player].next_tick = stuns[player].end_tick + to_ticks(pause_seconds);
	}
}

void Game::tick_burns()
{
	// nobody can do anything against it then
	if (dialog || cutscene || camera_shot) return;
	constexpr glm::vec3 offset(0.0f, 0.0f, 0.5f);
	burns.resize(heroes.size());
	for (const auto& [name, area] : triggers.areas)
	{
		if (area.damage <= 0.0f || !is_here(area.level_directory)) continue;
		if (choosy_areas.contains(name) && std::ranges::none_of(registrations, [&](const Registration& known) { return known.area == name && known.character == player_name; })) continue;
		for (std::size_t i = 0; i < std::min(simulation->get_player_count(), heroes.size()); i++)
		{
			if (!area.contains(simulation->get_player(i).position + offset)) continue;
			// where several of them meet, the worst one counts
			if (burns[i].end_tick <= tick_count || area.damage >= burns[i].damage) burns[i] = {.damage = area.damage, .end_tick = tick_count + 1 + uint64_t(area.burn_seconds * float(sim::ticks_per_second))};
		}
	}
	for (std::size_t i = 0; i < burns.size(); i++)
	{
		if (burns[i].end_tick > tick_count) hurt_player(i, burns[i].damage * sim::seconds_per_tick);
	}
}
} // namespace game
