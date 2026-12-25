#include "world/item_data.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <tuple>
#include <utility>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
std::string get_text(const formats::XmlElement& element, std::string_view name)
{
	return std::string(element.find_attribute(name).value_or(""));
}

// some texts have "\n" where a new line begins
std::string break_lines(std::string text)
{
	for (std::size_t position = text.find("\\n"); position != std::string::npos; position = text.find("\\n", position + 1)) text.replace(position, 2, "\n");
	return text;
}

std::string get_key(const formats::XmlElement& element, std::string_view name)
{
	return formats::to_lower(element.find_attribute(name).value_or(""));
}

int get_integer(const formats::XmlElement& element, std::string_view name, int fallback = 0)
{
	const std::optional<std::string_view> value = element.find_attribute(name);
	return value && !value->empty() ? int(parse_float(*value)) : fallback;
}

std::optional<formats::XmlDocument> read(const formats::GameFiles& files, Episode episode, std::string_view name)
{
	return read_xml(files, std::format("{}/{}.xml", get_episode_directory(episode), name));
}

// calls the function with every element of this name, however deep it is
template<class Function>
void visit(const formats::XmlElement& parent, std::string_view name, const Function& function, int depth = 0)
{
	constexpr int max_depth = 6;
	if (depth > max_depth) return;
	for (const formats::XmlElement child : parent.get_children())
	{
		if (child.has_name(name)) function(child);
		else visit(child, name, function, depth + 1);
	}
}

struct Visual
{
	std::string model_file;
	std::string mesh;
	std::string icon;
};

std::unordered_map<std::string, Visual> read_visuals(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, Visual> visuals;
	const std::optional<formats::XmlDocument> document = read(files, episode, "rpgstats_itemvisualprototypes");
	if (!document) return visuals;
	for (const formats::XmlElement group : document->get_root().get_children())
	{
		for (const formats::XmlElement source : group.get_children())
		{
			const std::string folder = formats::normalize_path(get_text(source, "Folder"));
			const std::string file = formats::normalize_path(get_text(source, "NifFileName"));
			Visual visual{.model_file = {}, .mesh = get_text(source, "ModelManagerName"), .icon = get_text(source, "SkillHUDVisualID")};
			// some have a directory of their own
			for (const std::string& path : {std::format("win32/items/{}/{}.item", folder, file), std::format("win32/items/{}/{}/{}.item", folder, file, file)})
			{
				if (visual.model_file.empty() && !file.empty() && files.find(path)) visual.model_file = path;
			}
			// the same piece exists for men and women
			if (visual.mesh.starts_with("M_") || visual.mesh.starts_with("F_")) visual.mesh.erase(0, 2);
			visuals.try_emplace(get_key(source, "UUID"), std::move(visual));
		}
	}
	return visuals;
}

// a child of a list whose only attribute is the value
int get_value(const std::optional<formats::XmlElement>& list, std::string_view name)
{
	const std::optional<formats::XmlElement> child = list ? list->find_child(name) : std::nullopt;
	return child ? get_integer(*child, "value") : 0;
}

// by the name in lower case
std::unordered_map<std::string, ItemEffect> read_effects(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, ItemEffect> effects;
	const std::optional<formats::XmlDocument> document = read(files, episode, "rpgstats_itemenchantments");
	if (!document) return effects;
	visit(document->get_root(), "enchantment", [&](const formats::XmlElement& source)
	{
		ItemEffect effect{.type = get_key(source, "EnchantmentType"), .value = parse_float(source.find_attribute("Value").value_or("0")), .seconds = get_integer(source, "Duration"), .description = get_text(source, "Description"), .chance = float(get_integer(source, "Chance", 100)), .title = get_text(source, "Name"), .item_type = get_key(source, "AffectedItemType"), .min_level = get_integer(source, "MinLvL")};
		// the text has places for the numbers
		for (const auto& [place, number] : {std::pair("[1]", effect.value), std::pair("[2]", float(effect.seconds)), std::pair("[3]", effect.chance)})
		{
			if (const std::size_t position = effect.description.find(place); position != std::string::npos) effect.description.replace(position, 3, std::format("{:g}", number));
		}
		effects.try_emplace(get_key(source, "EnchantmentUUID"), std::move(effect));
	});
	return effects;
}

ItemPrototype read_prototype(const formats::XmlElement& source)
{
	ItemPrototype prototype{.name = get_text(source, "UUID"), .type = get_text(source, "ItemType"), .sub_type = get_text(source, "ItemSubType"), .title = get_text(source, "Name"), .description = break_lines(get_text(source, "FlavourText")), .model_file = {}, .mesh = {}, .icon = {}, .sound_tag = get_text(source, "SoundTag"), .slots = {}};
	prototype.can_pick_up = get_integer(source, "CanPickUp") != 0;
	prototype.book = get_text(source, "BookContentUUID");
	prototype.can_be_used = get_integer(source, "CanInteract") != 0;
	prototype.can_walk_through = get_integer(source, "CanWalkThrough") != 0;
	prototype.charm_slots = get_integer(source, "NumberOfCharmSlots");
	prototype.parameters = get_key(source, "DefaultFunctionParameter");
	prototype.gold = get_integer(source, "GoldValue");
	prototype.min_level = get_integer(source, "MinLevel");
	prototype.max_level = get_integer(source, "MaxLevel");
	prototype.treasure = get_key(source, "TreasureID");
	prototype.inventory = get_key(source, "InventoryPrototype");
	const std::optional<formats::XmlElement> weapon = source.find_child("weaponstats");
	prototype.min_damage = get_value(weapon, "MinimumMeleeDamage");
	prototype.max_damage = get_value(weapon, "MaximumMeleeDamage");
	prototype.min_magic_damage = get_value(weapon, "MinimumMagicDamage");
	prototype.max_magic_damage = get_value(weapon, "MaximumMagicDamage");
	const std::optional<formats::XmlElement> armor = source.find_child("armorstats");
	prototype.melee_armor = get_value(armor, "MeleeArmorRating");
	prototype.ranged_armor = get_value(armor, "RangedArmorRating");
	prototype.magic_armor = get_value(armor, "MagicArmorRating");
	if (const std::optional<formats::XmlElement> slots = source.find_child("preferredslots"))
	{
		for (const formats::XmlElement slot : slots->get_children()) prototype.slots.push_back(get_text(slot, "PreferredSlot"));
	}
	if (const std::optional<formats::XmlElement> transformers = source.find_child("transformers"))
	{
		for (const formats::XmlElement transformer : transformers->get_children())
		{
			const std::optional<formats::XmlElement> modifiers = transformer.find_child("modifiers");
			if (!modifiers) continue;
			for (const formats::XmlElement modifier : modifiers->get_children()) prototype.modifiers.push_back({.type = get_key(modifier, "Type"), .value = float(get_integer(modifier, "Value")), .is_percent = get_integer(modifier, "Percentile") != 0});
		}
	}
	if (const std::optional<formats::XmlElement> skills = source.find_child("SkillList"))
	{
		for (const formats::XmlElement skill : skills->get_children()) prototype.skill_boosts.push_back({.skill = get_key(skill, "Name"), .levels = get_integer(skill, "Level")});
	}
	return prototype;
}

void read_rewards(const formats::XmlElement& root, ItemData& data)
{
	visit(root, "Rewards", [&](const formats::XmlElement& list)
	{
		for (const formats::XmlElement source : list.get_children())
		{
			Reward reward{.parts = {}, .choice_count = get_integer(source, "nbchoices"), .choices = {}};
			for (const formats::XmlElement child : source.get_children())
			{
				const Reward::Part part{.item = get_key(child, "Item"), .treasure = get_key(child, "TreasureTableUUID"), .amount = get_integer(child, "Amount", 1), .gold = get_integer(child, "GoldReward"), .experience = get_integer(child, "XPReward")};
				(get_integer(child, "Choice") != 0 ? reward.choices : reward.parts).push_back(part);
			}
			data.rewards.try_emplace(get_key(source, "name"), std::move(reward));
		}
	});
}
} // namespace

const ItemPrototype* ItemData::find(std::string_view name) const
{
	const auto prototype = prototypes.find(formats::to_lower(name));
	return prototype == prototypes.end() ? nullptr : &prototype->second;
}

std::unordered_map<std::string, ItemPrototype> load_item_prototypes(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, ItemPrototype> prototypes;
	const std::optional<formats::XmlDocument> document = read(files, episode, "rpgstats_itemprototypes");
	if (!document) return prototypes;
	const std::unordered_map<std::string, Visual> visuals = read_visuals(files, episode);
	const std::unordered_map<std::string, ItemEffect> effects = read_effects(files, episode);
	for (const formats::XmlElement group : document->get_root().get_children())
	{
		for (const formats::XmlElement source : group.get_children())
		{
			if (!source.find_attribute("UUID")) continue;
			ItemPrototype prototype = read_prototype(source);
			if (const auto visual = visuals.find(get_key(source, "VisualUUID")); visual != visuals.end())
			{
				prototype.model_file = visual->second.model_file;
				prototype.mesh = visual->second.mesh;
				prototype.icon = visual->second.icon;
			}
			// recipes have what they make, but that doesn't do anything
			visit(source, "Enchantment", [&](const formats::XmlElement& enchantment)
			{
				const auto effect = effects.find(get_key(enchantment, "Name"));
				if (effect == effects.end()) return;
				if (prototype.type == "Consumable") prototype.effects.push_back(effect->second);
				else if (!prototype.slots.empty()) prototype.enchantments.push_back(effect->first);
			});
			prototypes.try_emplace(formats::to_lower(prototype.name), std::move(prototype));
		}
	}
	// the names are in a file of their own
	if (const std::optional<formats::XmlDocument> names = read(files, episode, "rpgstats_itemprototypenames"))
	{
		visit(names->get_root(), "name", [&](const formats::XmlElement& name)
		{
			if (const auto prototype = prototypes.find(get_key(name, "UUID")); prototype != prototypes.end()) prototype->second.title = get_text(name, "Name");
		});
	}
	return prototypes;
}

ItemData load_item_data(const formats::GameFiles& files, Episode episode)
{
	ItemData data{.prototypes = load_item_prototypes(files, episode), .inventories = {}, .treasures = {}, .groups = {}, .rewards = {}, .enchantments = read_effects(files, episode), .formulas = {}, .lessons = {}};
	if (const std::optional<formats::XmlDocument> document = read(files, episode, "rpgstats_inventoryprototypes"))
	{
		visit(document->get_root(), "inventory", [&](const formats::XmlElement& source)
		{
			std::vector<InventoryEntry>& entries = data.inventories[get_key(source, "UUID")];
			// A is the amount, E whether it is worn
			visit(source, "prototypeslot", [&](const formats::XmlElement& slot) { entries.push_back({.prototype = get_key(slot, "ItemUUID"), .amount = std::max(get_integer(slot, "A", 1), 1), .is_worn = get_integer(slot, "E") != 0}); });
		});
	}
	if (const std::optional<formats::XmlDocument> document = read(files, episode, "rpgstats_treasures"))
	{
		visit(document->get_root(), "treasure", [&](const formats::XmlElement& source)
		{
			Treasure treasure{.min_amount = get_integer(source, "MinAmount", 1), .max_amount = get_integer(source, "MaxAmount", 1), .entries = {}};
			visit(source, "group", [&](const formats::XmlElement& group) { treasure.entries.push_back({.group = get_key(group, "Group"), .frequency = get_integer(group, "Frequency")}); });
			data.treasures.try_emplace(get_key(source, "TreasureTableID"), std::move(treasure));
		});
	}
	if (const std::optional<formats::XmlDocument> document = read(files, episode, "rpgstats_itemtypegroups"))
	{
		visit(document->get_root(), "group", [&](const formats::XmlElement& source)
		{
			std::vector<std::string>& items = data.groups[get_key(source, "UUID")];
			visit(source, "itemtype", [&](const formats::XmlElement& item) { items.push_back(get_key(item, "TypeName")); });
		});
	}
	if (const std::optional<formats::XmlDocument> document = read(files, episode, "rpgstats_questprototypes")) read_rewards(document->get_root(), data);
	if (const std::optional<formats::XmlDocument> document = read(files, episode, "rpgstats_itemformulas"))
	{
		// what a potion does tells which formula makes it
		std::unordered_map<std::string, std::string> potions;
		if (const std::optional<formats::XmlDocument> items = read(files, episode, "rpgstats_itemprototypes"))
		{
			visit(items->get_root(), "item", [&](const formats::XmlElement& source)
			{
				const std::optional<formats::XmlElement> list = source.find_child("EnchantmentList");
				if (!list || get_text(source, "ItemType") != "Consumable") return;
				for (const formats::XmlElement enchantment : list->get_children()) potions.try_emplace(get_key(enchantment, "Name"), get_key(source, "UUID"));
			});
		}
		visit(document->get_root(), "Formula", [&](const formats::XmlElement& source)
		{
			Formula formula;
			visit(source, "Ingredient", [&](const formats::XmlElement& ingredient) { formula.ingredients.push_back({.item = get_key(ingredient, "IngredientPrototype"), .amount = std::max(get_integer(ingredient, "IngredientAmount", 1), 1)}); });
			if (const std::optional<formats::XmlElement> enchantment = source.find_child("Enchantment")) formula.enchantment = get_key(*enchantment, "UUID");
			const auto known = data.enchantments.find(formula.enchantment);
			if (known == data.enchantments.end()) return;
			const auto potion = potions.find(formula.enchantment);
			if (known->second.item_type == "potions" && potion != potions.end()) formula.potion = potion->second;
			data.formulas.try_emplace(get_key(source, "Name"), std::move(formula));
		});
	}
	if (const std::optional<formats::XmlDocument> document = read(files, episode, "rpgstats_skilltrainerlists"))
	{
		visit(document->get_root(), "Trainer", [&](const formats::XmlElement& source)
		{
			std::vector<Lesson>& lessons = data.lessons[get_key(source, "UUID")];
			visit(source, "Skill", [&](const formats::XmlElement& skill) { lessons.push_back({.skill = get_key(skill, "Skill"), .max_level = get_integer(skill, "NewMaxLevel"), .gold = get_integer(skill, "GoldCost"), .required_level = get_integer(skill, "RequiredLevel"), .is_available = get_text(skill, "Available") == "True"}); });
			std::ranges::sort(lessons, [](const Lesson& a, const Lesson& b) { return std::tie(a.skill, a.max_level) < std::tie(b.skill, b.max_level); });
		});
	}
	return data;
}

std::vector<std::string> load_book(const formats::GameFiles& files, std::string_view name)
{
	std::vector<std::string> pages;
	const std::optional<formats::XmlDocument> document = read_xml(files, std::format("Books/English/Win32/{}.xml", name));
	const std::optional<formats::XmlElement> list = document ? document->get_root().find_child("std_vector") : std::nullopt;
	if (!list) return pages;
	for (const formats::XmlElement page : list->get_children())
	{
		const std::optional<formats::XmlElement> source = page.find_child("Text");
		if (!source) continue;
		// the ends of lines are written with two characters
		std::string text;
		const std::string_view raw = source->get_text();
		for (std::size_t i = 0; i < raw.size(); i++)
		{
			const bool is_line_end = raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == 'n';
			text += is_line_end ? '\n' : raw[i];
			if (is_line_end) i++;
		}
		if (!text.empty()) pages.push_back(std::move(text));
	}
	return pages;
}
} // namespace world
