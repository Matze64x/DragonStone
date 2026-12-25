// what the skills of players do; the meaning of their parameters is in the descriptions of the game
#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "formats/text.hpp"
#include "game/game.hpp"

namespace game
{
namespace
{
using sim::Condition;
using sim::Impact;
using rpg::DamageKind;

constexpr float arrow_distance = 45.0f;

bool needs_bow(std::string_view name)
{
	return name.ends_with("arrows") || name == "ranger surprise" || name == "way of the ranger";
}

bool needs_blade(std::string_view name)
{
	constexpr std::array<std::string_view, 5> skills{"jump attack", "whirlwind", "rush attack", "fatality", "thousand strikes"};
	return std::ranges::contains(skills, name);
}

// the effect at the beginning; empty for those that have none
const char* get_cast_look(std::string_view name)
{
	constexpr std::array<std::pair<std::string_view, const char*>, 28> looks{{{"fireball", "FireBall_Cast"}, {"magic missile", "MagicMissile_Cast"}, {"magic blast", "MagicBlast_Cast"}, {"healing", "Healing_Cast"}, {"life tap", "LifeTap_Cast"}, {"fear", "Fear_Cast"}, {"curse", "Curse_Cast"}, {"firewall", "FireBall_Cast"}, {"battle rage", "BattleRage_Cast"},
		{"defensive posture", "DefensivePosture_Cast"}, {"way of the battle mage", "WayOfTheBattleMage_Cast"}, {"way of the wise wizard", "WayOfTheWiseWizard_Cast"}, {"way of the ranger", "WayOfTheRanger_Cast"}, {"explosive arrows", "Arrow_Explosive_Cast"}, {"poison arrows", "Arrow_Poison_Cast"}, {"stun arrows", "Arrow_Stun_Cast"}, {"splitting arrows", "Arrow_Split_Cast"},
		{"ranger surprise", "RangerSurprise_Cast"}, {"whirlwind", "Whirlwind"}, {"rush attack", "RushAttack"}, {"thousand strikes", "ThousandStrikes_Cast"}, {"blind", "Blind_Cast"}, {"charm", "Charm_Cast"}, {"polymorph", "Polymorph_Cast"}, {"hide in shadows", "Invisibility_Impact"}, {"summon demon", "Summon_Hand_A"}, {"summon ghost", "Summon_Hand_B"}, {"summon undead", "Summon_Hand_C"}}};
	const auto look = std::ranges::find(looks, name, &std::pair<std::string_view, const char*>::first);
	return look == looks.end() ? "" : look->second;
}

const char* get_animation(std::string_view name)
{
	constexpr std::array<std::pair<std::string_view, const char*>, 13> animations{{{"whirlwind", "skill_whirlwind"}, {"rush attack", "skill_rush"}, {"fatality", "skill_fatality"}, {"thousand strikes", "skill_kstrikes"}, {"fireball", "skill_cast_target"}, {"magic missile", "skill_cast_target"}, {"magic blast", "skill_cast_target"}, {"blind", "skill_cast_target"}, {"charm", "skill_cast_target"}, {"polymorph", "skill_cast_target"}, {"summon demon", "skill_summon"}, {"summon ghost", "skill_summon"}, {"summon undead", "skill_summon"}}};
	const auto animation = std::ranges::find(animations, name, &std::pair<std::string_view, const char*>::first);
	if (animation != animations.end()) return animation->second;
	return needs_bow(name) && name != "way of the ranger" ? "ranged_0" : "skill_cast_self";
}
} // namespace

bool Game::use_skill(std::size_t slot, glm::vec3 aim)
{
	rpg::Hero& hero = own_hero();
	const std::array<std::string, 8> slots = rpg::get_slots(hero);
	if (slot >= slots.size() || slots[slot].empty() || is_dead(acting)) return true;
	const std::string name = slots[slot];
	if (name.starts_with(rpg::item_slot_start))
	{
		const std::string prototype = name.substr(rpg::item_slot_start.size());
		const std::vector<rpg::ItemStack>& bag = hero.inventory.get_bag();
		const auto stack = std::ranges::find_if(bag, [&](const rpg::ItemStack& candidate) { return formats::to_lower(candidate.prototype) == prototype; });
		if (stack == bag.end()) show_notice("You have none of these left.");
		else run_command({.kind = PlayerInput::Command::Kind::Wear, .number = uint32_t(stack - bag.begin()), .slot = {}});
		return true;
	}
	const auto tell = [&](const char* text)
	{
		show_notice(text);
		return true;
	};
	switch (rpg::can_use(hero, skill_data, name))
	{
		case rpg::UseResult::Possible: break;
		case rpg::UseResult::NoMana: return tell("You don't have enough mana.");
		case rpg::UseResult::Unknown:
		case rpg::UseResult::NotReady: return true;
	}
	if (!rpg::is_supported(name)) return tell("This skill doesn't work yet.");
	if (rpg::is_dragon_skill(name))
	{
		use_dragon_skill(name, aim);
		return true;
	}
	const bool has_bow = get_weapon_name(acting) == "bow";
	if (needs_bow(name) && !has_bow) return tell("This needs a bow.");
	if (needs_blade(name) && has_bow) return tell("This doesn't work with a bow.");
	const sim::Characters& characters = *simulation->get_characters();
	float rush_distance = 0.0f;
	if (name == "rush attack")
	{
		constexpr float max_distance = 12.0f;
		constexpr float max_angle = 0.6f;
		const std::optional<glm::vec3> way = characters.find_aim(sim::CharacterId(acting), aim, max_angle, max_distance);
		if (!way) return tell("There is nobody to rush to.");
		aim = *way;
		// not into the enemy
		rush_distance = std::max(glm::length(glm::vec2(*way)) - 1.2f, 0.0f);
	}
	if (!simulation->begin_cast(acting, get_animation(name), rush_distance)) return false;
	rpg::use(hero, skill_data, name);
	end_hiding();
	// such as "Skill_MagicMissile_Cast"
	std::string sound = "Skill_" + name;
	std::erase(sound, ' ');
	add_sound({.kind = Sound::Kind::Event, .name = sound + "_Cast", .other_name = sound, .object = get_own_name()});
	add_player_effect(name == "fatality" ? "Fatality_Cast_A" : get_cast_look(name));
	own().cast_skill = name;
	own().cast_aim = aim;
	own().cast_target = characters.find_focus(sim::CharacterId(acting), aim);
	if (own().cast_target != sim::no_character) aim = *characters.find_middle(own().cast_target) - own_state().position;
	if (glm::length(glm::vec2(aim)) > 0.01f) simulation->turn_player(acting, std::atan2(aim.x, aim.y));
	return true;
}

void Game::perform_skill(const std::string& name, std::size_t number)
{
	constexpr float blade_reach = 1.8f;
	const sim::CharacterId player = sim::CharacterId(acting);
	rpg::Hero& hero = own_hero();
	const world::Skill::Level* const learned = rpg::find_skill_level(hero, skill_data, name);
	const world::Skill* const skill = skill_data.find(name);
	if (!learned || !skill) return;
	sim::Characters& characters = *simulation->get_characters();
	const auto get = [&](std::size_t parameter) { return learned->get(parameter); };
	const auto add_effect = [&](const char* type, float value, float seconds)
	{
		std::erase_if(hero.effects, [&](const rpg::ActiveEffect& other) { return other.type == type; });
		hero.effects.push_back({.type = type, .value = value, .duration = seconds, .seconds = seconds, .source = skill->name});
	};
	// whoever was meant at the beginning may be dead or behind something now
	const sim::CharacterId focus = characters.can_be_shot(own().cast_target) ? own().cast_target : characters.find_focus(player, own().cast_aim);
	// some magic stuns
	std::optional<Condition> confusion;
	if (const world::Skill::Level* const passive = rpg::find_skill_level(hero, skill_data, "confusion")) confusion = Condition{.kind = Condition::Kind::Stunned, .seconds = passive->get(2), .chance = passive->get(1), .look = "Confused"};
	// the name is for its effects, such as "Arrow_Poison"
	const auto shoot_arrow = [&](Impact impact, const std::string& look, float radius = 0.0f)
	{
		impact.kind = DamageKind::Ranged;
		impact.flight_look = look + "_Fly";
		impact.end_look = look + "_Impact";
		characters.shoot_at(player, focus, own().cast_aim, impact, radius);
	};

	if (needs_blade(name))
	{
		if (name == "whirlwind") characters.strike(player, blade_reach + 0.7f, Impact{.extra_damage = get(1), .knockdown_chance = get(2)}, true);
		else if (name == "jump attack") characters.strike(player, blade_reach + 0.4f, Impact{.extra_damage = get(1), .knockdown_chance = get(2)}, true);
		else if (name == "rush attack") characters.strike(player, blade_reach, Impact{.strength = get(1), .condition = Condition{.kind = Condition::Kind::Stunned, .seconds = 3.0f, .chance = get(2), .look = "Stunned"}});
		else if (name == "fatality") characters.strike(player, blade_reach, Impact{.deadly_part = number == 0 ? get(1) / 100.0f : 0.0f});
		else characters.strike(player, blade_reach, Impact{.strength = get(2) / 2.0f, .knockdown_chance = get(1)});
		return;
	}
	// the others work once, even if their animations have several moments
	if (number > 0) return;
	constexpr std::array<std::pair<std::string_view, const char*>, 7> looks{{{"healing", "Healing_Impact"}, {"battle rage", "BattleRage"}, {"defensive posture", "DefensivePosture"}, {"way of the battle mage", "WayOfTheBattleMage"}, {"way of the wise wizard", "WayOfTheWiseWizard"}, {"way of the ranger", "WayOfTheRanger"}, {"firewall", "Firewall_Expanding"}}};
	if (const auto look = std::ranges::find(looks, std::string_view(name), &std::pair<std::string_view, const char*>::first); look != looks.end()) add_player_effect(look->second);
	constexpr std::string_view summon_start = "summon ";
	if (name.starts_with(summon_start))
	{
		// the second parameter is the level of the creature, the third one its time
		begin_summoning(name.substr(summon_start.size()), int(get(2)), get(3));
	}
	else if (name == "blind" || name == "charm" || name == "polymorph") cast_at_enemy(name, *learned);
	else if (name == "hide in shadows") add_effect(hiding_effect.data(), get(1), get(2));
	else if (name == "fireball")
	{
		const Condition fire{.kind = Condition::Kind::Burning, .seconds = 5.0f, .value = std::max(get(11), 1.0f), .chance = get(10), .look = "Burning"};
		characters.shoot_at(player, focus, own().cast_aim, Impact{.kind = DamageKind::Magic, .extra_damage = get(3), .condition = confusion ? confusion : std::optional(fire), .flight_look = learned->required_level < 15 ? "FireBall_Travel_Low" : "FireBall_Travel_Medium", .end_look = "FireBall_Impact"}, get(5));
	}
	else if (name == "magic missile" || name == "magic blast")
	{
		const bool seeks = name == "magic missile";
		const int count = std::clamp(int(get(1)), 1, 12);
		const std::vector<sim::CharacterId> enemies = seeks ? characters.find_enemies(player, arrow_distance * 0.6f) : std::vector<sim::CharacterId>();
		const glm::vec3 way = focus == sim::no_character ? own().cast_aim : *characters.find_middle(focus) - own_state().position - glm::vec3(0.0f, 0.0f, 1.35f);
		for (int i = 0; i < count; i++)
		{
			// a fan, from left to right
			const float angle = (float(i) - float(count - 1) / 2.0f) * (seeks ? 0.35f : 0.06f);
			const glm::vec3 direction(way.x * std::cos(angle) + way.y * std::sin(angle), way.y * std::cos(angle) - way.x * std::sin(angle), way.z);
			characters.shoot(player, direction, Impact{.kind = DamageKind::Magic, .strength = 1.0f / float(count), .extra_damage = get(2), .condition = confusion, .flight_look = seeks ? "MagicMissile_Travel" : "MagicBlast_Travel", .end_look = seeks ? "MagicMissile_Impact" : "MagicBlast_Impact"}, 0.0f, enemies.empty() || (i == 0 && focus != sim::no_character) ? focus : enemies[std::size_t(i) % enemies.size()]);
		}
	}
	else if (name == "healing") add_effect("healing", get(1) * get(2), std::max(get(2), 1.0f));
	else if (name == "life tap")
	{
		const float health = std::min(float(rpg::get_max_health(hero)) * 0.1f, hero.health - 1.0f);
		hero.health -= health;
		hero.mana = std::min(hero.mana + health * get(1), float(rpg::get_max_mana(hero)));
	}
	else if (name == "poison arrows") shoot_arrow(Impact{.condition = Condition{.kind = Condition::Kind::Burning, .seconds = get(2), .value = get(1), .look = "Poisoned"}}, "Arrow_Poison");
	else if (name == "stun arrows") shoot_arrow(Impact{.condition = Condition{.kind = Condition::Kind::Stunned, .seconds = get(1), .look = "Stunned"}}, "Arrow_Stun");
	else if (name == "explosive arrows") shoot_arrow(Impact{.extra_damage = get(1), .knockdown_chance = get(3)}, "Arrow_Explosive", get(2));
	else if (name == "ranger surprise") shoot_arrow(Impact{.strength = 0.0f, .condition = Condition{.kind = Condition::Kind::Weak, .seconds = get(4), .value = -get(2), .look = "RangerSurprise"}}, "Arrow");
	else if (name == "splitting arrows")
	{
		// one for each, and if there are fewer, only for them
		const std::vector<sim::CharacterId> enemies = characters.find_enemies(player, arrow_distance * 0.6f);
		const std::size_t count = std::min(std::size_t(std::max(get(1), 1.0f)), enemies.size());
		if (count == 0) shoot_arrow(Impact(), "Arrow");
		for (std::size_t i = 0; i < count; i++) characters.shoot(player, *characters.find_middle(enemies[i]) - own_state().position - glm::vec3(0.0f, 0.0f, 1.35f), Impact{.kind = DamageKind::Ranged, .flight_look = "Arrow_Fly", .end_look = "Arrow_Impact"}, 0.0f, enemies[i]);
	}
	else if (name == "firewall") characters.add_zone(player, 5.0f, get(2), Condition{.kind = Condition::Kind::Burning, .seconds = 1.0f, .value = get(1), .look = "Burning"});
	else if (name == "fear" || name == "curse")
	{
		const bool is_fear = name == "fear";
		for (const sim::CharacterId enemy : characters.find_enemies(player, get(is_fear ? 3 : 4)))
		{
			if (characters.find_fighter(enemy)->level > int(get(1))) continue;
			characters.add_condition(player, enemy, is_fear ? Condition{.kind = Condition::Kind::Afraid, .seconds = get(2), .look = "Fear"} : Condition{.kind = Condition::Kind::Weak, .seconds = get(2), .value = -get(3), .look = "Curse"});
		}
	}
	else if (name == "battle rage")
	{
		add_effect("melee damage", get(2), get(1));
		add_effect("melee armor", get(3), get(1));
	}
	else if (name == "defensive posture")
	{
		add_effect("melee damage", get(2), get(1));
		add_effect("ranged damage", get(3), get(1));
		add_effect("melee armor", get(4), get(1));
		add_effect("ranged armor", get(5), get(1));
	}
	else if (name == "way of the battle mage")
	{
		add_effect("magic damage", get(2), get(1));
		add_effect("magic armor", get(3), get(1));
	}
	else if (name == "way of the wise wizard")
	{
		add_effect("magic damage", get(2), get(1));
		add_effect("magic armor", get(3), get(1));
	}
	else if (name == "way of the ranger")
	{
		add_effect("melee damage", get(2), get(1));
		add_effect("melee armor", get(3), get(1));
		add_effect("ranged damage", get(4), get(1));
		add_effect("ranged armor", get(5), get(1));
	}
}

void Game::tick_jump_attack(const PlayerInput& input)
{
	constexpr float min_air_seconds = 0.15f;
	const std::string name = "jump attack";
	const sim::PlayerState& player = own_state();
	if (!player.is_on_ground)
	{
		own().wants_jump_attack = own().wants_jump_attack || (input.movement.attacks && player.air_seconds > min_air_seconds);
		return;
	}
	rpg::Hero& hero = own_hero();
	if (!std::exchange(own().wants_jump_attack, false) || get_weapon_name(acting) == "bow" || rpg::can_use(hero, skill_data, name) != rpg::UseResult::Possible) return;
	if (!simulation->begin_cast(acting, "melee_01_05")) return;
	rpg::use(hero, skill_data, name);
	own().cast_skill = name;
	own().cast_aim = input.movement.aim;
}
} // namespace game
