#include "rpg/skills.hpp"

#include <algorithm>
#include <cmath>

#include "formats/text.hpp"

namespace rpg
{
namespace
{
constexpr const char* cheap_skills = "fatigue consumption";

void put_into_slot(Hero& hero, const std::string& name)
{
	if (std::ranges::contains(hero.slots, name)) return;
	const auto free = std::ranges::find(hero.slots, std::string());
	if (free != hero.slots.end()) *free = name;
}
} // namespace

void begin_skills(Hero& hero, const world::SkillData& data)
{
	for (const auto& [name, skill] : data.skills)
	{
		if (skill.first_level > 0 && skill.place) hero.skills[name] = skill.first_level;
	}
}

int get_skill_level(const Hero& hero, const std::string& name)
{
	const auto level = hero.skills.find(formats::to_lower(name));
	return level == hero.skills.end() ? 0 : level->second;
}

const world::Skill::Level* find_skill_level(const Hero& hero, const world::SkillData& data, const std::string& name)
{
	const world::Skill* const skill = data.find(name);
	const int level = get_skill_level(hero, name);
	return skill && level >= 1 && level <= int(skill->levels.size()) ? &skill->levels[std::size_t(level - 1)] : nullptr;
}

LearnResult can_learn(const Hero& hero, const world::SkillData& data, const std::string& name)
{
	const world::Skill* const skill = data.find(name);
	const int level = get_skill_level(hero, name);
	if (!skill || !skill->place || level >= std::min(int(skill->levels.size()), max_learned_level)) return LearnResult::NoMoreLevels;
	if (hero.level < skill->levels[std::size_t(level)].required_level) return LearnResult::LevelTooLow;
	return hero.skill_points > 0 ? LearnResult::Possible : LearnResult::NoPoints;
}

bool learn(Hero& hero, const world::SkillData& data, const std::string& name)
{
	if (can_learn(hero, data, name) != LearnResult::Possible) return false;
	hero.skill_points--;
	set_skill_level(hero, data, name, get_skill_level(hero, name) + 1);
	return true;
}

void set_skill_level(Hero& hero, const world::SkillData& data, const std::string& name, int level)
{
	const world::Skill* const skill = data.find(name);
	if (!skill) return;
	const std::string key = formats::to_lower(name);
	level = std::clamp(level, 0, int(skill->levels.size()));
	if (level > 0)
	{
		hero.skills[key] = level;
		if (skill->levels.front().cost > 0) put_into_slot(hero, key);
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
	if (!level || level->cost <= 0) return UseResult::Unknown;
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
} // namespace rpg
