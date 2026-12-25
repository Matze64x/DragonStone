#include "rpg/skills.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "formats/text.hpp"

namespace rpg
{
namespace
{
constexpr const char* cheap_skills = "fatigue consumption";
constexpr std::array<std::string_view, 62> supported_skills{"mindread", "island cleaner", "zeppelin barrage", "dragon fireball", "dragon super fireball", "dragon polymorph", "dragon burst", "dragon summon friend", "dragon shield", "dragon spirit", "summon demon", "summon ghost", "summon undead", "summon mastery", "polymorph", "charm", "blind", "hide in shadows", "jump attack", "ranger stealth", "lockpick", "magic missile", "fatigue consumption", "mana leech", "firewall", "fireball", "magic blast", "destruction", "healing", "way of the battle mage", "way of the wise wizard", "whirlwind", "defensive posture", "life leech", "regenerate", "death blow", "rush attack", "fatality", "battle rage", "bleed", "thousand strikes", "reflect", "poison arrows", "ranger strength", "splitting arrows", "explosive arrows", "way of the ranger", "ranger surprise", "stun arrows", "potion efficiency", "evade", "wisdom", "unarmed expertise", "single handed weapon expertise", "dual wielding expertise", "sword and shield expertise", "two handed weapon expertise", "fear", "curse", "life tap", "confusion", "encumbrance"};

// Isobel gives it at the beginning. Then it can be improved.
constexpr std::string_view given_skill = "mindread";
constexpr std::string_view dragon_start = "dragon ";
// two that the story lends to a dragon for its last flight
constexpr std::array<std::string_view, 2> lent_skills{"island cleaner", "zeppelin barrage"};
// in the order of the keys; the fire breath is what a dragon attacks with
constexpr std::array<const char*, 8> dragon_slots{"dragon super fireball", "dragon burst", "dragon shield", "dragon spirit", "dragon polymorph", "dragon summon friend", "island cleaner", "zeppelin barrage"};

// others always work
bool is_active(const world::Skill::Level& level)
{
	return level.cost > 0 || level.cooldown > 0.0f;
}

void put_into_slot(Hero& hero, const std::string& name)
{
	if (std::ranges::contains(hero.slots, name)) return;
	const auto free = std::ranges::find(hero.slots, std::string());
	if (free != hero.slots.end()) *free = name;
}

// how much of a skill the hero didn't pay for
int get_given_level(const Hero& hero, const world::Skill& skill, const std::string& key)
{
	const auto given = hero.given_skills.find(key);
	return std::max({given == hero.given_skills.end() ? 0 : given->second, skill.place ? skill.first_level : 0, key == given_skill ? 1 : 0});
}
} // namespace

void begin_skills(Hero& hero, const world::SkillData& data)
{
	for (const auto& [name, skill] : data.skills)
	{
		if (skill.first_level > 0 && skill.place) hero.skills[name] = skill.first_level;
	}
}

int get_skill_cap(const Hero& hero, const std::string& name)
{
	const auto cap = hero.skill_caps.find(formats::to_lower(name));
	return cap == hero.skill_caps.end() ? max_learned_level : std::max(cap->second, max_learned_level);
}

int get_learned_level(const Hero& hero, const std::string& name)
{
	const auto level = hero.skills.find(formats::to_lower(name));
	return level == hero.skills.end() ? 0 : level->second;
}

int get_skill_level(const Hero& hero, const std::string& name)
{
	const auto boost = hero.bonuses.skills.find(formats::to_lower(name));
	return get_learned_level(hero, name) + (boost == hero.bonuses.skills.end() ? 0 : boost->second);
}

const world::Skill::Level* find_skill_level(const Hero& hero, const world::SkillData& data, const std::string& name)
{
	const world::Skill* const skill = data.find(name);
	// items may raise it beyond the last one
	const int level = skill ? std::min(get_skill_level(hero, name), int(skill->levels.size())) : 0;
	return level >= 1 ? &skill->levels[std::size_t(level - 1)] : nullptr;
}

bool is_supported(const std::string& name)
{
	return std::ranges::contains(supported_skills, std::string_view(formats::to_lower(name)));
}

LearnResult can_learn(const Hero& hero, const world::SkillData& data, const std::string& name)
{
	const world::Skill* const skill = data.find(name);
	const int level = get_learned_level(hero, name);
	if (!skill || !skill->place || level >= std::min(int(skill->levels.size()), get_skill_cap(hero, name))) return LearnResult::NoMoreLevels;
	if (!is_supported(name)) return LearnResult::NotThereYet;
	if (level == 0 && formats::to_lower(name) == given_skill) return LearnResult::NotGiven;
	if (hero.level < skill->levels[std::size_t(level)].required_level) return LearnResult::LevelTooLow;
	return (is_dragon_skill(name) ? get_dragon_points(hero, data) : hero.skill_points) > 0 ? LearnResult::Possible : LearnResult::NoPoints;
}

bool learn(Hero& hero, const world::SkillData& data, const std::string& name)
{
	if (can_learn(hero, data, name) != LearnResult::Possible) return false;
	if (!is_dragon_skill(name)) hero.skill_points--;
	set_skill_level(hero, data, name, get_learned_level(hero, name) + 1);
	return true;
}

bool can_unlearn(const Hero& hero, const world::SkillData& data, const std::string& name)
{
	const world::Skill* const skill = data.find(name);
	return skill && get_learned_level(hero, name) > get_given_level(hero, *skill, formats::to_lower(name));
}

bool unlearn(Hero& hero, const world::SkillData& data, const std::string& name)
{
	if (!can_unlearn(hero, data, name)) return false;
	// the points of a dragon are counted from its skills
	if (!is_dragon_skill(name)) hero.skill_points++;
	set_skill_level(hero, data, name, get_learned_level(hero, name) - 1);
	return true;
}

void give_skill_level(Hero& hero, const world::SkillData& data, const std::string& name, int level)
{
	const std::string key = formats::to_lower(name);
	const int before = get_learned_level(hero, name);
	set_skill_level(hero, data, name, level);
	const int now = get_learned_level(hero, name);
	const auto known = hero.given_skills.find(key);
	const int given = std::clamp((known == hero.given_skills.end() ? 0 : known->second) + now - before, 0, now);
	if (given > 0) hero.given_skills[key] = given;
	else hero.given_skills.erase(key);
}

void set_skill_level(Hero& hero, const world::SkillData& data, const std::string& name, int level)
{
	const world::Skill* const skill = data.find(name);
	if (!skill) return;
	const std::string key = formats::to_lower(name);
	level = std::clamp(level, 0, int(skill->levels.size()));
	if (level > 0)
	{
		const bool is_new = !hero.skills.contains(key);
		hero.skills[key] = level;
		// players may have taken it out of its slot
		if (is_new && is_active(skill->levels.front()) && !is_dragon_skill(key)) put_into_slot(hero, key);
		return;
	}
	hero.skills.erase(key);
	std::ranges::replace(hero.slots, key, std::string());
}

int get_cost(const Hero& hero, const world::SkillData& data, const std::string& name)
{
	const world::Skill::Level* const level = find_skill_level(hero, data, name);
	if (!level) return 0;
	// in percent of what it would be
	const world::Skill::Level* const cheap = find_skill_level(hero, data, cheap_skills);
	return cheap ? int(std::ceil(float(level->cost) * cheap->get(1) / 100.0f)) : level->cost;
}

UseResult can_use(const Hero& hero, const world::SkillData& data, const std::string& name)
{
	const world::Skill::Level* const level = find_skill_level(hero, data, name);
	if (!level || !is_active(*level)) return UseResult::Unknown;
	if (hero.cooldowns.contains(formats::to_lower(name))) return UseResult::NotReady;
	return hero.mana >= float(get_cost(hero, data, name)) ? UseResult::Possible : UseResult::NoMana;
}

bool use(Hero& hero, const world::SkillData& data, const std::string& name)
{
	if (can_use(hero, data, name) != UseResult::Possible) return false;
	hero.mana -= float(get_cost(hero, data, name));
	if (const float cooldown = find_skill_level(hero, data, name)->cooldown; cooldown > 0.0f) hero.cooldowns[formats::to_lower(name)] = cooldown;
	return true;
}

float get_cooldown_part(const Hero& hero, const world::SkillData& data, const std::string& name)
{
	const auto left = hero.cooldowns.find(formats::to_lower(name));
	const world::Skill::Level* const level = find_skill_level(hero, data, name);
	if (left == hero.cooldowns.end() || !level || level->cooldown <= 0.0f) return 0.0f;
	return std::clamp(left->second / level->cooldown, 0.0f, 1.0f);
}

void tick_cooldowns(Hero& hero, float seconds)
{
	for (auto& [name, left] : hero.cooldowns) left -= seconds;
	std::erase_if(hero.cooldowns, [](const auto& entry) { return entry.second <= 0.0f; });
}

bool is_dragon_skill(const std::string& name)
{
	const std::string key = formats::to_lower(name);
	return key.starts_with(dragon_start) || std::ranges::contains(lent_skills, std::string_view(key));
}

int get_dragon_points(const Hero& hero, const world::SkillData& data)
{
	// one for each level of the hero, and what others gave
	int points = hero.level + hero.dragon_points;
	for (const auto& [name, level] : hero.skills)
	{
		const world::Skill* const skill = is_dragon_skill(name) ? data.find(name) : nullptr;
		if (skill && skill->place) points -= std::max(level - get_given_level(hero, *skill, name), 0);
	}
	return std::max(points, 0);
}

std::array<std::string, 8> get_slots(const Hero& hero)
{
	std::array<std::string, 8> slots;
	if (!hero.dragon)
	{
		slots = hero.slots;
		// without the item that gave it, a skill is gone
		std::ranges::replace_if(slots, [&](const std::string& name) { return !name.empty() && !name.starts_with(item_slot_start) && get_skill_level(hero, name) == 0; }, std::string());
		return slots;
	}
	for (std::size_t i = 0; i < dragon_slots.size(); i++)
	{
		if (get_skill_level(hero, dragon_slots[i]) > 0) slots[i] = dragon_slots[i];
	}
	return slots;
}
} // namespace rpg
