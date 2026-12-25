#pragma once

#include <string>
#include <string_view>

#include "rpg/hero.hpp"
#include "world/skills.hpp"

namespace rpg
{
// without a trainer
constexpr int max_learned_level = 5;
// in front of the names of items in the slots of a hero
constexpr std::string_view item_slot_start = "item:";

// with the ones that everybody has
void begin_skills(Hero& hero, const world::SkillData& data);
// how far it can be learned with points
int get_skill_cap(const Hero& hero, const std::string& name);
// 0 if the hero doesn't have it
int get_learned_level(const Hero& hero, const std::string& name);
// with what items add; 0 if the hero can't do it
int get_skill_level(const Hero& hero, const std::string& name);
// what the hero's level of it does; null if the hero doesn't have it
const world::Skill::Level* find_skill_level(const Hero& hero, const world::SkillData& data, const std::string& name);

enum class LearnResult
{
	Possible,
	NoPoints,
	LevelTooLow,
	// more would need a trainer
	NoMoreLevels,
	// somebody in the story has to give it first
	NotGiven,
	// the engine can't do it yet
	NotThereYet
};
// whether the engine knows what it does
bool is_supported(const std::string& name);
LearnResult can_learn(const Hero& hero, const world::SkillData& data, const std::string& name);
// for a point; an active one goes to the first free slot
bool learn(Hero& hero, const world::SkillData& data, const std::string& name);
// whether the hero has bought a level of it that can be given back
bool can_unlearn(const Hero& hero, const world::SkillData& data, const std::string& name);
// gives the last level back for its point
bool unlearn(Hero& hero, const world::SkillData& data, const std::string& name);
// what the story teaches; that can't be given back for points
void give_skill_level(Hero& hero, const world::SkillData& data, const std::string& name, int level);
// 0 takes it away
void set_skill_level(Hero& hero, const world::SkillData& data, const std::string& name, int level);

enum class UseResult
{
	Possible,
	Unknown,
	NotReady,
	NoMana
};
UseResult can_use(const Hero& hero, const world::SkillData& data, const std::string& name);
// takes the mana and begins the cooldown
bool use(Hero& hero, const world::SkillData& data, const std::string& name);
int get_cost(const Hero& hero, const world::SkillData& data, const std::string& name);
// from 1 right after it was used to 0
float get_cooldown_part(const Hero& hero, const world::SkillData& data, const std::string& name);
void tick_cooldowns(Hero& hero, float seconds);
// Those that only a dragon can use. It has points of its own for them.
bool is_dragon_skill(const std::string& name);
int get_dragon_points(const Hero& hero, const world::SkillData& data);
// What the number keys use now, by the names in lower case; empty for nothing. All that a dragon has learned are always at the same place.
std::array<std::string, 8> get_slots(const Hero& hero);
} // namespace rpg
