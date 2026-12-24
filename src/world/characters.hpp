#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "formats/game_files.hpp"
#include "world/episode.hpp"

namespace world
{
// What a kind of character can do in a fight. src/rpg has the rules.
struct CombatValues
{
	int level = 1;
	float vitality = 0.0f;
	float strength = 0.0f;
	float dexterity = 0.0f;
	float intelligence = 0.0f;
	// on top of what the level and the vitality give
	float extra_health = 0.0f;
	float extra_health_percent = 0.0f;
	// per second
	float regeneration = 0.0f;
	float critical_chance = 0.0f;
	int min_melee_damage = 0;
	int max_melee_damage = 0;
	int min_ranged_damage = 0;
	int max_ranged_damage = 0;
	int min_magic_damage = 0;
	int max_magic_damage = 0;
	int melee_armor = 0;
	int ranged_armor = 0;
	int magic_armor = 0;
	// how far it can shoot, in meters
	float range = 25.0f;
	// it can strike while it stands, or while it runs
	bool strikes_standing = false;
	bool strikes_running = false;
	// how much room it takes among those that attack the same one
	int slots = 2;
	// what whoever kills it gets
	int experience = 0;
	// among the treasures of the items' data; may be empty
	std::string treasure;
};

// what those that fly shoot with; the others have weapons
struct FlightWeapon
{
	// how many one after the other; without any, it shoots like the others
	int count = 0;
	// between them, in seconds
	float interval = 0.15f;
	// in meters
	float range = 60.0f;
	// in meters per second
	float speed = 60.0f;
	float seconds = 3.0f;
	float damage = 0.0f;
	// how far they miss at most, in degrees
	float deviation = 0.0f;
	// the others leave those alone who don't fly
	bool can_target_ground = true;
	// how far away it can still be seen, in meters
	float max_distance = 400.0f;
};

// what is only true for towers, huts and the like, which count as characters that don't move
struct Building
{
	float health = 1.0f;
	// the kind of character that comes out of it, in lower case; may be empty
	std::string spawned;
	// in seconds
	float spawn_interval = 3.0f;
	// how many of them there are at once
	int max_spawned = 0;
	// that it cares about, in meters
	float influence_range = 0.0f;
	// the name of the effect when it falls apart
	std::string end_look;
	// The part that shoots turns to its enemy, in radians per second; 0 if it doesn't do so. It is this high, and the shots begin there, seen from it while it looks along the second axis.
	float turn_speed = 0.0f;
	float pitch_speed = 0.0f;
	float min_pitch = 0.0f;
	float max_pitch = 0.0f;
	float turret_height = 0.0f;
	glm::vec3 muzzle{0.0f};
	// it hits at once, with a beam
	bool has_laser = false;
};

// how strong a skill of a character is, if that doesn't only depend on its weapon
struct SkillPower
{
	int level = 1;
	// with the weapon, instead of something that flies
	bool is_blow = false;
	// a factor for the damage of the weapon, and what comes on top of that
	float strength = 0.0f;
	float damage = 0.0f;
	// everybody that near is hit as well
	float radius = 0.0f;
	// in percent
	float stun_chance = 0.0f;
	// whoever has less than this part of its health left dies at once
	float deadly_part = 0.0f;
};

// Somebody in a level: people, animals and monsters.
struct Character
{
	std::string name;
	std::string level_directory;
	// what kind of character it is
	std::string prototype;
	// for the player; may be empty
	std::string title;
	// empty if it can't be seen
	std::string model_file;
	// that tells what it does, among the game's scripts
	std::string script;
	// that begins when a player talks to it; may be empty
	std::string dialog;
	// what it teaches, among the lessons of the items' data; may be empty
	std::string lessons;
	// by their names in lower case, in the order in which scripts ask for them
	std::vector<std::pair<std::string, SkillPower>> skill_powers;
	// what it has, among the inventories of the items' data
	std::string inventory;
	// that decides who are its friends
	std::string faction;
	CombatValues combat;
	// What the names of its sounds begin with, and the banks that have them. See docs/formats/sounds.md.
	std::string sound_tag;
	std::vector<std::string> sound_banks;
	// names of effects, any of which may be empty
	struct Effects
	{
		// when it is hit weakly, strongly and very strongly, and by a critical blow besides
		std::array<std::string, 3> blood;
		std::string spark;
		// what it throws and where that ends, without magic and with it
		std::string shot;
		std::string shot_impact;
		std::string spell;
		std::string spell_impact;
	};
	Effects effects;
	// what the names of the sounds of its weapons end with; may be empty
	std::string weapon_sound;
	// The ending of the animations for its weapon, such as "1h"; empty if it isn't known. Its meshes by the slot of the model, while it fights and while it doesn't. Whoever knows the
	// items fills them in.
	std::string weapon;
	std::map<std::string, std::string> held_weapons;
	std::map<std::string, std::string> stowed_weapons;
	// of the feet, in meters
	glm::vec3 position{0.0f};
	// that it looks in, of length 1
	glm::vec3 direction{0.0f, 1.0f, 0.0f};
	// in meters per second
	float walking_speed = 1.0f;
	float running_speed = 6.0f;
	// how far it sees, in meters
	float sight = 30.0f;
	// of the capsule that it needs room for
	float radius = 0.4f;
	float height = 1.8f;
	bool flies = false;
	FlightWeapon flight_weapon;
	std::optional<Building> building;
	// it stays where it is, even in the air
	bool is_fixed = false;
	// it can't be seen from further away
	float max_distance = 70.0f;
};

// Those of all levels by their names in lower case, as the story moves some of them to other levels.
std::unordered_map<std::string, Character> load_all_characters(const formats::GameFiles& files, Episode episode);
// One of each kind, by its name in lower case, as the story lets some of them appear. They have no names and places.
std::unordered_map<std::string, Character> load_character_prototypes(const formats::GameFiles& files, Episode episode);
// Those that are in a level at the beginning; the problems get what is missing.
std::vector<Character> load_characters(const formats::GameFiles& files, Episode episode, std::string_view level_directory, std::vector<std::string>& problems);
} // namespace world
