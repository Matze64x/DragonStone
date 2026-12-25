// what players do with things, and what they get for quests
#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <map>
#include <utility>

#include "formats/text.hpp"
#include "game/game.hpp"
#include "game/visitors.hpp"
#include "rpg/equipment.hpp"
#include "rpg/treasure.hpp"

namespace game
{
namespace
{
constexpr const char* player_name = "player";
constexpr const char* player_object = "CHARACTER_Player";
constexpr const char* gold_prototype = "it_gold";
} // namespace

void Game::begin_hero()
{
	rpg::Hero& hero = own_hero();
	if (const auto start = item_data.inventories.find(player_name); start != item_data.inventories.end())
	{
		for (const world::InventoryEntry& entry : start->second)
		{
			hero.inventory.add({.prototype = entry.prototype, .name = {}, .amount = entry.amount}, item_data);
			if (entry.is_worn) hero.inventory.wear(hero.inventory.get_bag().size() - 1, item_data);
		}
	}
	rpg::begin_skills(hero, skill_data);
	hero.health = float(rpg::get_max_health(hero));
	hero.mana = float(rpg::get_max_mana(hero));
}

void Game::set_hero_look(HeroLook look)
{
	rpg::Hero& hero = own_hero();
	hero.is_female = look.is_female;
	hero.head = std::move(look.head);
	hero.hair = std::move(look.hair);
	hero.voice = std::move(look.voice);
	own().outfit_version++;
}

void Game::begin_experienced()
{
	constexpr int first_gold = 5000;
	rpg::Hero& hero = own_hero();
	if (hero.level < experienced_level) set_hero_level(experienced_level);
	hero.gold = std::max(hero.gold, first_gold);
	equip_hero();
}

void Game::begin_as(const world::HeroPreset& preset)
{
	begin_experienced();
	rpg::Hero& hero = own_hero();
	// they have all points spent
	hero.stats = {.vitality = preset.vitality, .strength = preset.strength, .dexterity = preset.dexterity, .intelligence = preset.intelligence, .spirit = preset.spirit};
	hero.stat_points = 0;
	hero.skill_points = 0;
	for (const auto& [name, level_of_skill] : preset.skills) rpg::set_skill_level(hero, skill_data, name, level_of_skill);
	const char* const weapon = preset.name == "ranger" ? "WeaponBow" : preset.name == "warrior" ? "WeaponSword2H" : "";
	const std::vector<rpg::ItemStack>& bag = hero.inventory.get_bag();
	const auto found = std::ranges::find_if(bag, [&](const rpg::ItemStack& stack) { const world::ItemPrototype* const item = item_data.find(stack.prototype); return item && item->sub_type == weapon; });
	if (found != bag.end()) hero.inventory.wear(std::size_t(found - bag.begin()), item_data);
	own().outfit_version++;
	heal_hero();
}

std::string Game::get_weapon_sound(std::size_t player) const
{
	return rpg::get_weapon_sound(heroes.at(player).inventory, item_data);
}

void Game::add_item_sound(const std::string& prototype, std::string_view what, const std::string& item)
{
	const world::ItemPrototype* const source = item_data.find(prototype);
	if (source && !source->sound_tag.empty()) add_sound({.kind = Sound::Kind::Event, .name = std::format("{}_{}", source->sound_tag, what), .other_name = {}, .object = item, .is_item = !item.empty()});
}

model::Outfit Game::get_outfit(std::size_t player, bool holds_weapons) const
{
	const rpg::Inventory& inventory = heroes.at(player).inventory;
	if (is_dragon(player)) return rpg::get_dragon_meshes(inventory, item_data);
	model::Outfit outfit = rpg::get_worn_meshes(inventory, item_data, holds_weapons);
	const rpg::Hero& hero = heroes.at(player);
	if (!hero.head.empty()) outfit.try_emplace("head", hero.head);
	// below a helmet, there is no hair
	if (!hero.hair.empty()) outfit.try_emplace("helmet", hero.hair);
	return outfit;
}

std::string Game::get_title(const rpg::ItemStack& stack) const
{
	const world::ItemPrototype* const prototype = item_data.find(stack.prototype);
	const std::string title = prototype && !prototype->title.empty() ? prototype->title : stack.prototype;
	return stack.amount > 1 ? std::format("{} {}", stack.amount, title) : title;
}

const std::vector<rpg::ItemStack>* Game::get_open_container(std::size_t player) const
{
	const std::optional<std::string>& container = sessions.at(player).open_container;
	return container ? find_contents(player, *container) : nullptr;
}

const std::vector<rpg::ItemStack>* Game::find_contents(std::size_t player, const std::string& container) const
{
	// that is the same for everybody
	if (const auto bag = dropped_bags.find(container); bag != dropped_bags.end()) return &bag->second.contents;
	if (player == 0)
	{
		const auto record = item_records.find(container);
		return record == item_records.end() ? nullptr : &record->second.contents;
	}
	const auto contents = sessions.at(player).contents.find(container);
	return contents == sessions.at(player).contents.end() ? nullptr : &contents->second;
}

std::vector<rpg::ItemStack>* Game::find_contents(std::size_t player, const std::string& container)
{
	// that is the same for everybody
	if (const auto bag = dropped_bags.find(container); bag != dropped_bags.end()) return &bag->second.contents;
	if (player == 0)
	{
		const auto record = item_records.find(container);
		return record == item_records.end() ? nullptr : &record->second.contents;
	}
	const auto contents = sessions.at(player).contents.find(container);
	return contents == sessions.at(player).contents.end() ? nullptr : &contents->second;
}

std::size_t Game::find_holder(const rpg::ItemStack& stack) const
{
	const world::ItemPrototype* const prototype = item_data.find(stack.prototype);
	return prototype && (prototype->type == "QuestItem" || prototype->type == "Key") ? 0 : acting;
}

void Game::take_story_items(const std::string& container)
{
	if (acting == 0) return;
	std::vector<std::string> names;
	if (const auto record = item_records.find(container); record != item_records.end())
	{
		for (const rpg::ItemStack& stack : record->second.contents)
		{
			if (!stack.name.empty()) names.push_back(stack.name);
		}
	}
	// that takes them out of the record
	for (const std::string& name : names) give_item(name, player_name);
}

void Game::use_item(const world::Item& item)
{
	if (item.belongs_to_story) raise("CharacterItemUsed", {std::string(player_object), "ITEM_" + item.id});
	// the rules may have taken it away
	if (!is_item_visible(item)) return;
	const auto record = item_records.find(item.id);
	const bool is_locked = record != item_records.end() && record->second.is_locked ? *record->second.is_locked : item.is_locked;
	if (is_locked && !unlock(item))
	{
		if (item.lock_level == 0) return show_notice("It is locked.");
		if (rpg::get_skill_level(own_hero(), "lockpick") < item.lock_level) return show_notice(std::format("It is locked. To pick the lock, you need level {} of that skill.", item.lock_level));
		item_records[item.id].is_locked = false;
		show_notice("You have picked the lock.");
	}
	if (!item.trap.empty()) trigger_trap(item.trap);
	if (const auto shrine = std::ranges::find(map_data.shrines, item.id, &world::Shrine::item); shrine != map_data.shrines.end()) return use_shrine(*shrine, glm::vec3(get_item_transform(item)[3]));
	if (item.type == "Door") return use_door(item);
	if (item.type == "Ladder") return climb(item);
	if (item.type == "Container") return open(item);
	if (!item.can_pick_up) return;
	steal_from(item.owner);
	// which key it is matters as well
	if (item.belongs_to_story || !item.key.empty()) return give_item(item.id, player_name);
	item_records[item.id].owner = player_name;
	visibility_version++;
	receive({.prototype = formats::to_lower(item.prototype), .name = {}, .amount = 1});
}

void Game::switch_weapons()
{
	if (is_dead(acting) || is_dragon(acting) || dialog || cutscene || camera_shot || message) return;
	rpg::Hero& hero = own_hero();
	const std::map<std::string, rpg::ItemStack> before = hero.inventory.get_worn();
	rpg::switch_weapons(hero, item_data);
	own().outfit_version++;
	tell_equipment(before);
	std::string names;
	for (const char* const slot : {"handR", "handL"})
	{
		const auto weapon = hero.inventory.get_worn().find(slot);
		if (weapon == hero.inventory.get_worn().end()) continue;
		names += (names.empty() ? "" : ", ") + get_title(weapon->second);
		if (std::string(slot) == "handR") add_item_sound(weapon->second.prototype, "ItemEquipSucces");
	}
	show_notice(std::format("Weapons {}: {}", hero.has_second_weapons ? "II" : "I", names.empty() ? "none yet, put some on" : names));
}

bool Game::unlock(const world::Item& item)
{
	const auto key = std::ranges::find_if(known_items, [&](const auto& known)
	{
		if (item.key.empty() || known.second.key != item.key) return false;
		// the story itself looks after quest items that open something
		const world::ItemPrototype* const prototype = item_data.find(known.second.prototype);
		if (!prototype || prototype->type != "Key") return false;
		const auto record = item_records.find(known.first);
		return record != item_records.end() && record->second.owner == player_name;
	});
	if (key == known_items.end()) return false;
	const std::string title = get_title({.prototype = key->second.prototype, .name = {}, .amount = 1});
	item_records[item.id].is_locked = false;
	// those from older saved games have no name
	const auto has_key = [&](const rpg::Hero& hero) { return std::ranges::contains(hero.inventory.get_bag(), key->first, &rpg::ItemStack::name); };
	if (std::ranges::none_of(heroes, has_key)) heroes.front().inventory.remove(key->second.prototype, 1);
	give_item(key->first, "nobody");
	show_notice(std::format("Unlocked with: {}", title));
	return true;
}

void Game::use_door(const world::Item& door)
{
	if (door.destination.empty())
	{
		// it stays open
		add_item_sound(door.prototype, "opening", door.id);
		set_door_open(door.id, true);
		return;
	}
	const world::Point* const point = find_point(door.destination);
	// a few lead nowhere in the original's files
	if (!point) return show_notice("The way is blocked.");
	if (!is_here(point->level_directory)) show_door_marker(door.id);
	// the story may have sent the player elsewhere already
	go_to(*point);
}

void Game::show_door_marker(const std::string& door)
{
	if (const world::Marker* const marker = map_data.find_marker(world::get_marker_name(door))) known_markers.insert(marker->name);
}

void Game::go_to(const world::Point& point)
{
	const float yaw = std::atan2(point.direction.x, point.direction.y);
	if (is_here(point.level_directory)) simulation->move_player(acting, point.position + glm::vec3(0.0f, 0.0f, 0.1f), yaw);
	else ask_to_leave({.place = {.level_directory = point.level_directory, .position = point.position, .yaw = yaw}});
}

void Game::ask_to_leave(Departure next)
{
	constexpr uint64_t patience_ticks = 30 * sim::ticks_per_second;
	if (level_request) return;
	if (departure)
	{
		// the same way is as good as a yes
		if (departure->place.level_directory == next.place.level_directory && departure->uses_dragon_stone == next.uses_dragon_stone) return answer_departure(true);
		if (departure->player != acting) return show_notice("Somebody already wants to go elsewhere.");
	}
	departure = std::move(next);
	departure->player = acting;
	departure->position = own_state().position;
	departure->end_tick = tick_count + patience_ticks;
	departure->has_agreed.assign(heroes.size(), false);
	departure->has_agreed[acting] = true;
	tick_departure();
}

void Game::answer_departure(bool agrees)
{
	if (!departure) return;
	if (agrees)
	{
		departure->has_agreed[acting] = true;
		return;
	}
	const bool is_own = departure->player == acting;
	departure.reset();
	for_everyone([&] { show_notice(is_own ? "Everybody stays here." : "Somebody wants to stay here."); });
}

void Game::tick_departure()
{
	constexpr float max_distance = 8.0f;
	if (!departure || level_request) return;
	bool is_agreed = true;
	for (std::size_t i = 0; i < heroes.size(); i++)
	{
		const bool is_close = !simulation->is_fighting(i) && glm::distance(simulation->get_player(i).position, departure->position) < max_distance;
		is_agreed = is_agreed && (departure->has_agreed[i] || is_close);
	}
	// nobody is taken out of a scene
	if (is_agreed && !dialog && !cutscene && !camera_shot && !message)
	{
		if (departure->uses_dragon_stone) dragon_stone_return = std::move(departure->stone_return);
		level_request = std::move(departure->place);
		departure.reset();
	}
	else if (tick_count >= departure->end_tick && !is_agreed)
	{
		departure.reset();
		for_everyone([&] { show_notice("Not everybody wants to leave yet."); });
	}
}

void Game::use_shrine(const world::Shrine& shrine, glm::vec3 position)
{
	if (closed_shrines.contains(shrine.item)) return show_notice("The shrine has no power.");
	known_markers.insert(shrine.marker);
	own().open_shrine = &shrine;
	own().open_shrine_position = position;
	if (get_destinations(acting).empty())
	{
		own().open_shrine = nullptr;
		show_notice("You don't know any other shrine yet.");
	}
}

std::vector<const world::Shrine*> Game::get_destinations(std::size_t player) const
{
	std::vector<const world::Shrine*> destinations;
	for (const world::Shrine& shrine : map_data.shrines)
	{
		if (&shrine != sessions.at(player).open_shrine && known_markers.contains(shrine.marker) && !closed_shrines.contains(shrine.item)) destinations.push_back(&shrine);
	}
	return destinations;
}

ItemRecord& Game::fill_container(const world::Item& container)
{
	ItemRecord& record = item_records[container.id];
	if (record.has_treasure) return record;
	record.has_treasure = true;
	if (const auto inventory = item_data.inventories.find(container.inventory); inventory != item_data.inventories.end())
	{
		for (const world::InventoryEntry& entry : inventory->second) record.contents.push_back({.prototype = entry.prototype, .name = {}, .amount = entry.amount});
	}
	const std::vector<rpg::ItemStack> usual = record.contents;
	for (rpg::ItemStack& stack : rpg::roll_treasure(item_data, container.treasure, heroes.front().level, random)) record.contents.push_back(std::move(stack));
	for (std::size_t i = 1; i < heroes.size(); i++)
	{
		std::vector<rpg::ItemStack>& contents = sessions[i].contents[container.id];
		contents = usual;
		std::erase_if(contents, [](const rpg::ItemStack& stack) { return !stack.name.empty(); });
		contents.append_range(rpg::roll_treasure(item_data, container.treasure, heroes[i].level, random));
	}
	return record;
}

void Game::place_breakables()
{
	std::vector<sim::Breakable> breakables;
	for (std::size_t i = 0; i < level->items.size(); i++)
	{
		const world::Item& item = level->items[i];
		if (item.debris_file.empty() || !level->item_models[i] || !is_item_visible(item)) continue;
		const model::Model& model = level->models[*level->item_models[i]];
		const model::Bounds bounds = model::find_bounds(model, model.place_nodes(model.get_poses()));
		const glm::vec3 size = bounds.max - bounds.min;
		breakables.push_back({.name = item.id, .middle = glm::vec3(get_item_transform(item) * glm::vec4((bounds.min + bounds.max) / 2.0f, 1.0f)), .radius = std::max(std::max(size.x, size.y), size.z) / 2.0f});
	}
	simulation->get_characters()->set_breakables(std::move(breakables));
}

void Game::destroy_container(const std::string& id)
{
	const auto item = std::ranges::find(level->items, id, &world::Item::id);
	if (item == level->items.end() || !is_item_visible(*item)) return;
	ItemRecord& record = fill_container(*item);
	record.is_destroyed = true;
	record.animation_tick = tick_count;
	visibility_version++;
	collision->set_solid("item/" + id, false);
	const glm::mat4 transform = get_item_transform(*item);
	add_effect({.name = item->debris_file, .position = glm::vec3(transform[3]), .yaw = std::atan2(-transform[0].y, transform[0].x)});
	if (!item->pieces_file.empty())
	{
		// others may stand below it, but they may break as well
		constexpr float max_depth = 6.0f;
		const glm::vec3 middle = glm::vec3(transform[3]) + glm::vec3(0.0f, 0.0f, 0.3f);
		const std::optional<float> depth = collision->cast_ray(middle, glm::vec3(0.0f, 0.0f, -1.0f), max_depth);
		add_effect({.name = item->pieces_file, .position = glm::vec3(transform[3]), .yaw = std::atan2(-transform[0].y, transform[0].x), .ground = middle.z - depth.value_or(0.3f)});
	}
	add_item_sound(item->prototype, "ItemDestruct", id);
	if (item->belongs_to_story) raise("ItemDestroyed", {"ITEM_" + item->name});
}

bool Game::has_remains(std::size_t player, const world::Item& item) const
{
	constexpr uint64_t settling_ticks = sim::ticks_per_second;
	const auto record = item_records.find(item.id);
	return record != item_records.end() && record->second.is_destroyed && tick_count >= record->second.animation_tick + settling_ticks && find_contents(player, item.id) && !find_contents(player, item.id)->empty();
}

void Game::open(const world::Item& container)
{
	const ItemRecord& record = fill_container(container);
	take_story_items(container.id);
	const std::vector<rpg::ItemStack>* const contents = find_contents(acting, container.id);
	if (!contents || contents->empty()) return show_notice("It is empty.");
	own().open_container = container.id;
	if (!record.is_destroyed && level->find_animation(std::size_t(&container - level->items.data()), "opening") && record.animation != "opening") play_animation(container.id, "opening");
	add_item_sound(container.prototype, "Open", container.id);
	own().open_container_position = glm::vec3(container.transform[3]);
}

void Game::run_command(const PlayerInput::Command& command)
{
	using Kind = PlayerInput::Command::Kind;
	rpg::Hero& hero = own_hero();
	switch (command.kind)
	{
		case Kind::Take:
		case Kind::TakeAll:
		{
			if (!own().open_container) return;
			const auto source = std::ranges::find(level->items, *own().open_container, &world::Item::id);
			const std::string owner = source == level->items.end() ? std::string() : source->owner;
			std::vector<rpg::ItemStack>* const all = find_contents(acting, *own().open_container);
			if (!all) return;
			std::vector<rpg::ItemStack>& contents = *all;
			std::vector<rpg::ItemStack> taken;
			if (command.kind == Kind::TakeAll) taken = std::exchange(contents, {});
			else if (command.number < contents.size() && (command.slot.empty() || contents[command.number].prototype == command.slot))
			{
				taken.push_back(contents[command.number]);
				contents.erase(contents.begin() + command.number);
			}
			if (contents.empty()) own().open_container.reset();
			clear_empty_bags();
			for (rpg::ItemStack& stack : taken)
			{
				// it has belonged to the players all the time
				if (const auto known = item_records.find(stack.name); !stack.name.empty() && known != item_records.end() && known->second.owner == player_name)
				{
					show_notice("+ " + get_title(stack));
					add_item_sound(stack.prototype, "AddItemToInventory");
					hero.inventory.add(std::move(stack), item_data);
				}
				else if (!stack.name.empty()) give_item(stack.name, player_name);
				else receive(std::move(stack));
			}
			steal_from(owner);
			break;
		}
		case Kind::CloseContainer: own().open_container.reset(); break;
		case Kind::CloseShrine: own().open_shrine = nullptr; break;
		case Kind::Agree: answer_departure(true); break;
		case Kind::Decline: answer_departure(false); break;
		case Kind::ChangeForm:
			if (dialog || cutscene || camera_shot || message) return;
			if (const std::optional<std::string> obstacle = find_dragon_obstacle()) return show_notice(*obstacle);
			change_form();
			break;
		case Kind::Travel:
		{
			const std::vector<const world::Shrine*> destinations = get_destinations(acting);
			if (!own().open_shrine || command.number >= destinations.size()) return;
			own().open_shrine = nullptr;
			if (const world::Point* const point = find_point(destinations[command.number]->point)) go_to(*point);
			add_player_effect("Teleport_In");
			break;
		}
		case Kind::Wear:
		{
			const std::vector<rpg::ItemStack>& bag = hero.inventory.get_bag();
			const world::ItemPrototype* const prototype = command.number < bag.size() ? item_data.find(bag[command.number].prototype) : nullptr;
			if (prototype && formats::to_lower(prototype->name) == "it_unique_crystal_skull") call_creature();
			else if (prototype && formats::to_lower(prototype->name) == "it_unique_dragonstone") use_dragon_stone();
			else if (prototype && rpg::can_consume(*prototype)) consume(command.number);
			else if (prototype && !prototype->book.empty())
			{
				// whoever plays sees what is in it, but the story may want to know
				const std::string name = bag[command.number].prototype;
				add_item_sound(name, "ActionOnItemInInventory");
				raise("CharacterItemPrototypeUsed", {std::string(player_object), "ITEMPROTOTYPE_" + name});
			}
			else
			{
				const std::string worn = prototype ? bag[command.number].prototype : std::string();
				const std::map<std::string, rpg::ItemStack> before = hero.inventory.get_worn();
				if (!hero.inventory.wear(command.number, item_data)) break;
				own().outfit_version++;
				tell_equipment(before);
				add_item_sound(worn, "ItemEquipSucces");
			}
			break;
		}
		case Kind::SwitchWeapons: switch_weapons(); break;
		case Kind::RestoreHealth:
		case Kind::RestoreMana:
		{
			const bool is_health = command.kind == Kind::RestoreHealth;
			if (is_dead(acting)) return;
			if (const std::optional<std::size_t> number = is_health ? rpg::find_health_item(hero, item_data) : rpg::find_mana_item(hero, item_data)) consume(*number);
			else if (is_health ? hero.health < float(rpg::get_max_health(hero)) - 1.0f : hero.mana < float(rpg::get_max_mana(hero)) - 1.0f) show_notice(is_health ? "You have nothing that heals you." : "You have nothing that gives back mana.");
			break;
		}
		case Kind::TakeOff:
		{
			const std::map<std::string, rpg::ItemStack> before = hero.inventory.get_worn();
			hero.inventory.take_off(command.slot, item_data);
			own().outfit_version++;
			tell_equipment(before);
			break;
		}
		case Kind::Drop: return drop(command.number);
		case Kind::TakeRewards:
		{
			std::optional<Message>& shown = own().message;
			if (!shown || !shown->reward || shown->reward->choices.empty() || own().offers.empty()) return;
			const uint32_t possible = shown->reward->choices.size() >= 32 ? ~0u : (1u << shown->reward->choices.size()) - 1;
			if (std::popcount(command.number & possible) != shown->reward->left) return;
			shown.reset();
			if (!own().next_messages.empty())
			{
				shown = std::move(own().next_messages.front());
				own().next_messages.pop_front();
			}
			return take_offer(command.number & possible);
		}
		case Kind::Buy: return buy(command.number);
		case Kind::Sell: return sell(command.number);
		case Kind::CloseTrade:
			if (!own().trader) return;
			own().trader.reset();
			raise("EngineTradeWindowClosed", {std::string("ENGINE_Divinity")});
			break;
		case Kind::TakeLesson:
		case Kind::Brew:
		case Kind::Enchant:
		case Kind::AttachLimb:
		case Kind::CloseWorkshop: return run_workshop_command(command);
		case Kind::CallCreature:
			if (dialog || cutscene || camera_shot || message) return;
			return call_creature();
		case Kind::Learn: rpg::learn(hero, skill_data, command.slot); break;
		case Kind::Unlearn: rpg::unlearn(hero, skill_data, command.slot); break;
		case Kind::SetSlot:
		{
			const std::string name = formats::to_lower(command.slot);
			const bool is_item = name.starts_with(rpg::item_slot_start);
			if (command.number >= hero.slots.size() || rpg::is_dragon_skill(name)) return;
			if (is_item ? !can_be_in_slot(name.substr(rpg::item_slot_start.size())) : !name.empty() && rpg::get_skill_level(hero, name) == 0) return;
			// it changes places with the one that was there
			std::ranges::replace(hero.slots, name, name.empty() ? std::string() : hero.slots[command.number]);
			hero.slots[command.number] = name;
			break;
		}
		case Kind::RaiseStat:
		case Kind::LowerStat:
		{
			rpg::Stats& stats = hero.stats;
			int* const all[] = {&stats.vitality, &stats.strength, &stats.dexterity, &stats.intelligence, &stats.spirit};
			if (command.number >= std::size(all)) return;
			int& stat = *all[command.number];
			const bool is_raised = command.kind == Kind::RaiseStat;
			// everybody begins with one of each
			if (is_raised ? hero.stat_points <= 0 : stat <= 1) return;
			hero.stat_points += is_raised ? -1 : 1;
			stat += is_raised ? 1 : -1;
			hero.health = std::min(hero.health, float(rpg::get_max_health(hero)));
			hero.mana = std::min(hero.mana, float(rpg::get_max_mana(hero)));
			break;
		}
	}
}

bool Game::can_be_in_slot(const std::string& prototype) const
{
	const world::ItemPrototype* const item = item_data.find(prototype);
	const std::string name = item ? formats::to_lower(item->name) : std::string();
	return item && (rpg::can_consume(*item) || name == "it_unique_crystal_skull" || name == "it_unique_dragonstone");
}

bool Game::can_drop(const rpg::ItemStack& stack) const
{
	const world::ItemPrototype* const prototype = item_data.find(stack.prototype);
	return prototype && !is_from_elsewhere(stack) && prototype->type != "QuestItem" && prototype->type != "Key" && !formats::to_lower(prototype->name).starts_with("it_unique_");
}

void Game::drop(std::size_t number)
{
	constexpr float distance = 0.8f;
	constexpr float bag_radius = 0.2f;
	// what is put down at the same place comes into the same bag
	constexpr float max_bag_distance = 1.5f;
	rpg::Hero& hero = own_hero();
	const sim::PlayerState& state = own_state();
	if (number >= hero.inventory.get_bag().size() || is_dead(acting) || is_dragon(acting) || dialog || cutscene || camera_shot || message) return;
	if (!state.is_on_ground) return show_notice("You can't put anything down here.");
	if (!can_drop(hero.inventory.get_bag()[number])) return show_notice("You will still need that.");
	const glm::vec3 chest = state.position + glm::vec3(0.0f, 0.0f, 0.8f);
	const glm::vec3 view(std::sin(state.yaw), std::cos(state.yaw), 0.0f);
	const glm::vec3 place = chest + view * std::max(collision->cast_sphere(chest, bag_radius, view, distance).value_or(distance) - 0.1f, 0.0f);
	const std::optional<float> depth = collision->cast_ray(place, glm::vec3(0.0f, 0.0f, -1.0f), 2.0f);
	const glm::vec3 position = depth ? place - glm::vec3(0.0f, 0.0f, *depth) : state.position;
	rpg::ItemStack stack = hero.inventory.take(number);
	show_notice("- " + get_title(stack));
	add_item_sound(stack.prototype, "MoveItemFromInventoryToWorld");
	if (stack.name.empty()) raise("CharacterItemPrototypeRemovedFromInventory", {std::string(player_object), "ITEMPROTOTYPE_" + stack.prototype, int32_t(stack.amount)});
	const auto near = std::ranges::find_if(dropped_bags, [&](const auto& entry) { return is_here(entry.second.level_directory) && glm::distance(entry.second.position, position) < max_bag_distance; });
	DroppedBag& bag = near == dropped_bags.end() ? dropped_bags[std::format("dropped/{}", ++created_count)] : near->second;
	if (near == dropped_bags.end())
	{
		bag.level_directory = level_name;
		bag.position = position;
	}
	bag.contents.push_back(std::move(stack));
}

void Game::clear_empty_bags()
{
	std::erase_if(dropped_bags, [&](const auto& entry)
	{
		if (!entry.second.contents.empty()) return false;
		for (Session& session : sessions)
		{
			if (session.open_container == entry.first) session.open_container.reset();
		}
		return true;
	});
}

void Game::consume(std::size_t number)
{
	rpg::Hero& hero = own_hero();
	if (number >= hero.inventory.get_bag().size() || is_dead(acting)) return;
	const rpg::ItemStack stack = hero.inventory.get_bag()[number];
	const world::ItemPrototype* const prototype = item_data.find(stack.prototype);
	if (!prototype || !rpg::can_consume(*prototype)) return;
	rpg::consume(hero, *prototype);
	add_item_sound(stack.prototype, "ConsumeItem");
	if (const world::Skill::Level* const efficiency = rpg::find_skill_level(hero, skill_data, "potion efficiency"))
	{
		for (rpg::ActiveEffect& effect : hero.effects)
		{
			if (std::ranges::contains(prototype->effects, effect.type, &world::ItemEffect::type) && effect.seconds == effect.duration) effect.value *= 1.0f + efficiency->get(1) / 100.0f;
		}
	}
	show_notice("- " + get_title({.prototype = stack.prototype, .name = {}, .amount = 1}));
	if (stack.name.empty() || is_from_elsewhere(stack))
	{
		rpg::ItemStack rest = hero.inventory.take(number);
		rest.amount--;
		if (rest.amount > 0) hero.inventory.add(std::move(rest), item_data);
		raise("CharacterItemPrototypeRemovedFromInventory", {std::string(player_object), "ITEMPROTOTYPE_" + stack.prototype, int32_t(1)});
	}
	// one that the story knows is gone everywhere
	else give_item(stack.name, "nobody");
	raise("CharacterItemPrototypeUsed", {std::string(player_object), "ITEMPROTOTYPE_" + stack.prototype});
}

CharacterRecord& Game::stock_trader(const std::string& name)
{
	CharacterRecord& record = character_records[name];
	// what the story gave to it
	for (const auto& [item, item_record] : item_records)
	{
		const auto known = item_record.owner == name ? known_items.find(item) : known_items.end();
		const world::ItemPrototype* const prototype = known == known_items.end() ? nullptr : item_data.find(known->second.prototype);
		if (!prototype || prototype->type == "QuestItem" || std::ranges::contains(record.goods, item, &rpg::ItemStack::name)) continue;
		record.goods.push_back({.prototype = known->second.prototype, .name = item, .amount = 1});
	}
	const auto source = all_characters.find(name);
	if (record.has_inventory || source == all_characters.end()) return record;
	record.has_inventory = true;
	record.gold = 0;
	const auto inventory = item_data.inventories.find(source->second.inventory);
	if (inventory == item_data.inventories.end()) return record;
	for (const world::InventoryEntry& entry : inventory->second)
	{
		// what it wears isn't for sale
		if (entry.prototype == gold_prototype) record.gold += entry.amount;
		else if (!entry.is_worn) record.goods.push_back({.prototype = entry.prototype, .name = {}, .amount = entry.amount});
	}
	return record;
}

std::optional<Game::Trade> Game::get_trade(std::size_t player) const
{
	const std::optional<std::string>& trader = sessions.at(player).trader;
	const auto record = trader ? character_records.find(*trader) : character_records.end();
	if (record == character_records.end()) return std::nullopt;
	const auto source = all_characters.find(*trader);
	return Trade{.title = source == all_characters.end() ? *trader : source->second.title, .goods = &record->second.goods, .gold = record->second.gold};
}

int Game::get_buying_price(std::size_t player, const rpg::ItemStack& stack) const
{
	// somebody who likes the players very much sells for half
	constexpr float discount_per_opinion = 0.005f;
	const world::ItemPrototype* const prototype = item_data.find(stack.prototype);
	const std::optional<std::string>& trader = sessions.at(player).trader;
	const auto record = trader ? character_records.find(*trader) : character_records.end();
	if (!prototype || record == character_records.end()) return 0;
	return std::max(int(std::lround(float(prototype->gold) * (1.0f - float(record->second.opinion) * discount_per_opinion))), 1);
}

int Game::get_selling_price(const rpg::ItemStack& stack) const
{
	constexpr int part = 4;
	const world::ItemPrototype* const prototype = item_data.find(stack.prototype);
	// the story needs those with a name
	if (!prototype || prototype->type == "QuestItem" || !stack.name.empty()) return 0;
	return prototype->gold / part;
}

void Game::buy(std::size_t number)
{
	if (!own().trader) return;
	CharacterRecord& record = character_records[*own().trader];
	rpg::Hero& hero = own_hero();
	if (number >= record.goods.size()) return;
	rpg::ItemStack& stack = record.goods[number];
	const int price = get_buying_price(acting, stack);
	if (price <= 0 || hero.gold < price) return;
	hero.gold -= price;
	record.gold += price;
	rpg::ItemStack bought = stack;
	bought.amount = 1;
	if (--stack.amount <= 0) record.goods.erase(record.goods.begin() + std::ptrdiff_t(number));
	if (!bought.name.empty()) give_item(bought.name, player_name);
	else receive(std::move(bought));
}

void Game::sell(std::size_t number)
{
	rpg::Hero& hero = own_hero();
	if (!own().trader || number >= hero.inventory.get_bag().size()) return;
	CharacterRecord& record = character_records[*own().trader];
	rpg::ItemStack stack = hero.inventory.get_bag()[number];
	const int price = get_selling_price(stack);
	if (price <= 0 || record.gold < price) return;
	// one of them
	rpg::ItemStack rest = hero.inventory.take(number);
	rest.amount--;
	hero.inventory.add(std::move(rest), item_data);
	hero.gold += price;
	record.gold -= price;
	stack.amount = 1;
	raise("CharacterItemPrototypeRemovedFromInventory", {std::string(player_object), "ITEMPROTOTYPE_" + stack.prototype, int32_t(1)});
	const auto same = std::ranges::find_if(record.goods, [&](const rpg::ItemStack& other) { return other.name.empty() && other.prototype == stack.prototype && other.enchantments == stack.enchantments && other.charms == stack.charms; });
	if (same != record.goods.end()) same->amount++;
	else record.goods.push_back(std::move(stack));
}

void Game::receive(rpg::ItemStack stack)
{
	const std::size_t holder = find_holder(stack);
	if (holder != acting) show_notice("+ " + get_title(stack));
	const ActingGuard guard(*this, holder);
	rpg::Hero& hero = own_hero();
	const std::string prototype = stack.prototype;
	const std::string name = stack.name;
	const int amount = stack.amount;
	show_notice("+ " + get_title(stack));
	if (prototype == gold_prototype)
	{
		hero.gold += amount;
		add_sound({.kind = Sound::Kind::Event, .name = "GoldReceived", .other_name = {}, .object = {}});
		return;
	}
	hero.inventory.add(std::move(stack), item_data);
	add_item_sound(prototype, "AddItemToInventory");
	if (!name.empty()) raise("CharacterItemAddedToInventory", {std::string(player_object), "ITEM_" + name});
	// how many came, as the rules count them themselves
	raise("CharacterItemPrototypeAddedToInventory", {std::string(player_object), "ITEMPROTOTYPE_" + prototype, int32_t(amount)});
}

void Game::lose(const std::string& prototype, int amount)
{
	int lost = own_hero().inventory.remove(prototype, amount);
	if (lost > 0) own().outfit_version++;
	// what the group has counts together
	for (std::size_t i = 0; i < heroes.size() && lost < amount; i++)
	{
		const int more = heroes[i].inventory.remove(prototype, amount - lost);
		if (more > 0) sessions[i].outfit_version++;
		lost += more;
	}
	if (lost == 0) return;
	raise("CharacterItemPrototypeRemovedFromInventory", {std::string(player_object), "ITEMPROTOTYPE_" + prototype, int32_t(lost)});
}

void Game::give_item(const std::string& item, const std::string& owner)
{
	ItemRecord& record = item_records[item];
	const std::string last_owner = std::exchange(record.owner, owner);
	if (last_owner == owner) return;
	visibility_version++;
	if (collision) collision->set_solid("item/" + item, owner.empty());
	const auto known = known_items.find(item);
	const rpg::ItemStack stack{.prototype = known == known_items.end() ? item : known->second.prototype, .name = item, .amount = 1};
	if (last_owner == player_name)
	{
		for (std::size_t i = 0; i < heroes.size(); i++)
		{
			if (heroes[i].inventory.remove_named(item)) sessions[i].outfit_version++;
		}
		for (auto& [id, bag] : dropped_bags) std::erase_if(bag.contents, [&](const rpg::ItemStack& other) { return other.name == item; });
		clear_empty_bags();
		raise("CharacterItemRemovedFromInventory", {std::string(player_object), "ITEM_" + item});
	}
	else if (const auto seller = character_records.find(last_owner); seller != character_records.end()) std::erase_if(seller->second.goods, [&](const rpg::ItemStack& other) { return other.name == item; });
	else if (const auto container = item_records.find(last_owner); container != item_records.end()) std::erase_if(container->second.contents, [&](const rpg::ItemStack& other) { return other.name == item; });
	if (owner == player_name) receive(stack);
	else if (known_items.contains(owner)) item_records[owner].contents.push_back(stack);
	else if (const auto character = character_records.find(owner); character != character_records.end() && character->second.is_dead) leave_belongings(owner);
}

void Game::give_experience(int64_t amount)
{
	rpg::Hero& hero = own_hero();
	if (const world::Skill::Level* const wisdom = rpg::find_skill_level(hero, skill_data, "wisdom")) amount += int64_t(double(amount) * double(wisdom->get(1)) / 100.0);
	if (rpg::add_experience(hero, amount) == 0) return;
	add_sound({.kind = Sound::Kind::Event, .name = "Level_Up", .other_name = {}, .object = {}});
	add_player_effect("LevelUp");
	show_notice(std::format("You have reached level {}. You can raise {} stats ([INVENTORY_TOGGLE]) and {} skills ([SKILLTREE_TOGGLE]).", hero.level, hero.stat_points, hero.skill_points));
}

void Game::give_reward(const std::string& name, const std::string& quest)
{
	const auto source = item_data.rewards.find(formats::to_lower(name));
	if (source == item_data.rewards.end()) return;
	const auto unpack = [&](const world::Reward::Part& part)
	{
		std::vector<rpg::ItemStack> stacks = part.treasure.empty() ? std::vector<rpg::ItemStack>() : rpg::roll_treasure(item_data, part.treasure, own_hero().level, random);
		if (!part.item.empty()) stacks.push_back({.prototype = part.item, .name = {}, .amount = part.amount});
		return stacks;
	};
	Reward reward{.quest = quest, .gifts = {}, .choices = {}, .left = source->second.choice_count};
	for (const world::Reward::Part& part : source->second.parts)
	{
		reward.experience += part.experience;
		reward.gold += part.gold;
		for (rpg::ItemStack& stack : unpack(part)) reward.gifts.push_back(std::move(stack));
	}
	for (const world::Reward::Part& part : source->second.choices)
	{
		Reward::Choice choice{.stacks = unpack(part), .experience = part.experience};
		if (part.gold > 0) choice.stacks.push_back({.prototype = gold_prototype, .name = {}, .amount = part.gold});
		// some treasures have nothing for this level, and more can't be told apart by a command
		constexpr std::size_t max_count = 32;
		if ((!choice.stacks.empty() || choice.experience > 0) && reward.choices.size() < max_count) reward.choices.push_back(std::move(choice));
	}
	reward.left = std::min(std::max(reward.left, 0), int(reward.choices.size()));
	if (reward.left == 0) reward.choices.clear();
	for (const rpg::ItemStack& stack : reward.gifts) receive(stack);
	if (reward.gold > 0) receive({.prototype = gold_prototype, .name = {}, .amount = reward.gold});
	give_experience(reward.experience);
	if (!reward.choices.empty())
	{
		own().offers.push_back(std::move(reward));
		if (own().offers.size() == 1) show_offer();
	}
	else if (!reward.gifts.empty() || reward.gold > 0 || reward.experience > 0) show_own_message({.text = {}, .buttons = {"OK"}, .name = {}, .reward = std::move(reward)});
}

void Game::show_offer()
{
	const Reward& offer = own().offers.front();
	Message next{.text = std::format("Choose your reward ({} left):", offer.left), .buttons = {}, .name = {}, .reward = offer};
	for (const Reward::Choice& choice : offer.choices)
	{
		std::string& button = next.buttons.emplace_back();
		for (const rpg::ItemStack& stack : choice.stacks) button += (button.empty() ? "" : ", ") + get_title(stack);
		if (choice.experience > 0) button = std::format("{} experience", choice.experience);
	}
	show_own_message(std::move(next));
}

void Game::take_offer(uint32_t choices)
{
	std::deque<Reward>& offers = own().offers;
	if (offers.empty()) return;
	Reward& offer = offers.front();
	std::vector<Reward::Choice> taken;
	for (std::size_t i = offer.choices.size(); i-- > 0;)
	{
		if ((choices >> i & 1u) == 0 || offer.left <= 0) continue;
		taken.push_back(std::move(offer.choices[i]));
		offer.choices.erase(offer.choices.begin() + std::ptrdiff_t(i));
		offer.left--;
	}
	if (offer.left <= 0 || offer.choices.empty())
	{
		offers.pop_front();
		// the story only counts one
		if (acting == 0) raise("EngineQuestRewardClosed", {std::string("ENGINE_Divinity")});
	}
	if (!offers.empty()) show_offer();
	for (const Reward::Choice& choice : taken)
	{
		for (const rpg::ItemStack& stack : choice.stacks) receive(stack);
		give_experience(choice.experience);
	}
}
} // namespace game
