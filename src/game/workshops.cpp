// what players learn, brew and enchant, and what enchanted things do
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "formats/text.hpp"
#include "game/game.hpp"
#include "rpg/crafting.hpp"
#include "rpg/creature.hpp"

namespace game
{
std::vector<world::Lesson> Game::get_lessons(std::size_t player) const
{
	std::vector<world::Lesson> lessons;
	const std::optional<Workshop>& workshop = sessions.at(player).workshop;
	const auto trainer = workshop ? all_characters.find(workshop->trainer) : all_characters.end();
	const auto all = trainer == all_characters.end() ? item_data.lessons.end() : item_data.lessons.find(trainer->second.lessons);
	if (all == item_data.lessons.end()) return lessons;
	const auto record = character_records.find(workshop->trainer);
	const int limit = record == character_records.end() ? 0 : record->second.lesson_limit;
	for (const world::Lesson& lesson : all->second)
	{
		if ((lesson.is_available || lesson.max_level <= limit) && skill_data.find(lesson.skill)) lessons.push_back(lesson);
	}
	return lessons;
}

std::vector<std::string> Game::get_formulas(std::size_t player, bool for_potions) const
{
	std::set<std::string> names = known_formulas;
	for (const rpg::ItemStack& stack : heroes.at(player).inventory.get_bag()) names.insert(stack.prototype);
	std::vector<std::string> formulas;
	for (const std::string& name : names)
	{
		const auto formula = item_data.formulas.find(name);
		if (formula != item_data.formulas.end() && formula->second.potion.empty() != for_potions) formulas.push_back(name);
	}
	return formulas;
}

void Game::run_workshop_command(const PlayerInput::Command& command)
{
	using Kind = PlayerInput::Command::Kind;
	if (!own().workshop) return;
	rpg::Hero& hero = own_hero();
	if (command.kind == Kind::CloseWorkshop) own().workshop.reset();
	else if (command.kind == Kind::TakeLesson)
	{
		const std::vector<world::Lesson> lessons = get_lessons(acting);
		if (command.number < lessons.size() && rpg::take_lesson(hero, lessons[command.number])) add_sound({.kind = Sound::Kind::Event, .name = "Trade_Buy", .other_name = {}, .object = {}});
	}
	else if (command.kind == Kind::Brew)
	{
		if (!std::ranges::contains(get_formulas(acting, true), command.slot) || !rpg::brew(hero, item_data, command.slot)) return;
		add_item_sound(item_data.formulas.at(command.slot).potion, "AddItemToInventory");
	}
	else if (command.kind == Kind::AttachLimb)
	{
		if (!rpg::attach_limb(hero, item_data, command.slot)) return;
		add_item_sound(command.slot, "ItemEquipSucces");
		// it comes back with it
		if (has_creature) remove_creature();
	}
	else if (command.kind == Kind::Enchant)
	{
		const bool is_charm = !item_data.formulas.contains(command.slot);
		if (!is_charm && !std::ranges::contains(get_formulas(acting, false), command.slot)) return;
		if (!rpg::enchant(hero, item_data, command.target, command.number, command.slot)) return;
		const rpg::ItemStack* const stack = rpg::find_stack(hero, command.target, command.number);
		if (stack) add_item_sound(stack->prototype, "ItemEquipSucces");
		own().outfit_version++;
	}
}

void Game::apply_enchantments(const sim::Characters::Report& report)
{
	sim::Characters& characters = *simulation->get_characters();
	rpg::Hero& hero = own_hero();
	if (report.blow.damage <= 0.0f || is_dead(acting)) return;
	const auto is_player = [](sim::CharacterId id) { return id >= 0 && id < sim::first_character_id; };
	const bool attacks = is_player(report.attacker) && !is_player(report.victim);
	const bool suffers = is_player(report.victim) && !is_player(report.attacker) && report.attacker != sim::no_character;
	if (!attacks && !suffers) return;
	// It isn't a blow of its own, or two of them would never stop.
	const auto harm = [&](sim::CharacterId victim, float damage, float seconds, const char* look)
	{
		seconds = std::max(seconds, 0.5f);
		characters.add_condition(sim::CharacterId(acting), victim, {.kind = sim::Condition::Kind::Burning, .seconds = seconds, .value = damage / seconds, .look = look});
	};
	for (const world::ItemEffect& effect : hero.bonuses.effects)
	{
		if (random.next_float() * 100.0f >= effect.chance) continue;
		const std::string_view type = effect.type;
		if (attacks)
		{
			const float part = effect.value / 100.0f;
			if (type == "lifeleech") hero.health = std::min(hero.health + report.blow.damage * part, float(rpg::get_max_health(hero)));
			else if (type == "manaleech") hero.mana = std::min(hero.mana + report.blow.damage * part, float(rpg::get_max_mana(hero)));
			else if (type == "firecurse") harm(report.victim, effect.value, float(effect.seconds), "Burning");
			else if (type == "poison") harm(report.victim, effect.value, float(effect.seconds), "Poisoned");
		}
		else if (type == "auraretribution") harm(report.attacker, report.blow.damage * effect.value / 100.0f, 0.0f, "");
		else if (type.starts_with("aurastaticcharge")) harm(report.attacker, effect.value * float(std::max(effect.seconds, 1)), 0.0f, "");
	}
}

void Game::tick_auras()
{
	// the chances are for each of these times
	constexpr uint64_t interval = 2 * sim::ticks_per_second;
	constexpr float radius = 4.0f;
	if (tick_count % interval != 0 || is_dead(acting)) return;
	sim::Characters& characters = *simulation->get_characters();
	for (const world::ItemEffect& effect : own_hero().bonuses.effects)
	{
		const bool is_poison = effect.type == "aurapoison";
		if (!is_poison && effect.type != "spontaneouscombustion") continue;
		const float seconds = float(std::max(effect.seconds, 1));
		for (const sim::CharacterId enemy : characters.find_enemies(sim::CharacterId(acting), radius))
		{
			if (random.next_float() * 100.0f < effect.chance) characters.add_condition(sim::CharacterId(acting), enemy, {.kind = sim::Condition::Kind::Burning, .seconds = seconds, .value = effect.value / seconds, .look = is_poison ? "Poisoned" : "Burning"});
		}
	}
}
} // namespace game
