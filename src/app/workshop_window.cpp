// the windows of trainers, alchemists and enchanters, a part of GameView's interface
#include <algorithm>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/game_view.hpp"
#include "app/stage.hpp"
#include "rpg/crafting.hpp"
#include "rpg/creature.hpp"

namespace app
{
namespace
{
using Kind = game::PlayerInput::Command::Kind;

constexpr ImU32 bright_color = IM_COL32(255, 244, 214, 255);
constexpr ImU32 text_color = IM_COL32(222, 205, 170, 255);
constexpr ImU32 title_color = IM_COL32(255, 200, 110, 255);
constexpr ImU32 dark_color = IM_COL32(140, 130, 112, 255);
constexpr ImU32 good_color = IM_COL32(140, 225, 130, 255);
constexpr ImU32 bad_color = IM_COL32(225, 105, 80, 255);
constexpr ImU32 line_color = IM_COL32(90, 86, 78, 110);

// on the stage
constexpr float left = 110.0f;
constexpr float right = 1490.0f;
constexpr float top = 230.0f;
constexpr float bottom = 1060.0f;
constexpr float row_height = 58.0f;

const std::string& get_title(const world::ItemData& data, const std::string& name)
{
	const world::ItemPrototype* const prototype = data.find(name);
	return prototype && !prototype->title.empty() ? prototype->title : name;
}
} // namespace

void GameView::draw_workshop_list(const std::vector<WorkshopRow>& rows, std::size_t& selected, std::size_t& first, float x, float width)
{
	const Stage stage(ImGui::GetIO().DisplaySize, Stage::wide_width);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const std::size_t row_count = std::size_t((bottom - top) / row_height);
	const std::size_t last_first = rows.size() > row_count ? rows.size() - row_count : 0;
	const float wheel = ImGui::GetIO().MouseWheel;
	if (wheel != 0.0f && is_mouse_in(stage.at(x, top), stage.at(x + width, bottom))) first = wheel < 0.0f ? first + 1 : first - std::min<std::size_t>(first, 1);
	first = std::min(first, last_first);
	selected = std::min(selected, rows.empty() ? 0 : rows.size() - 1);
	for (std::size_t i = first; i < std::min(first + row_count, rows.size()); i++)
	{
		const WorkshopRow& row = rows[i];
		const float y = top + row_height * float(i - first);
		const ImVec2 start = stage.at(x, y);
		const ImVec2 end = stage.at(x + width, y + row_height - 4.0f);
		const bool is_hovered = is_mouse_in(start, end);
		if (i == selected || is_hovered) list.AddRectFilled(start, end, i == selected ? IM_COL32(250, 150, 70, 60) : IM_COL32(250, 150, 70, 25), 4.0f * scale);
		const float size = 46.0f * scale;
		const ImVec2 picture(start.x + 4.0f * scale, start.y + 4.0f * scale);
		if (row.stack) draw_stack(list, *row.stack, picture, size, row.is_possible);
		else if (!row.skill.empty()) draw_skill_icon(list, row.skill, ImVec2(picture.x + size / 2.0f, picture.y + size / 2.0f), size / 2.0f, row.is_possible);
		draw_line(list, *context.ui.text, 27.0f * scale, stage.at(x + 64.0f, y + row_height / 2.0f - 2.0f), row.is_possible ? i == selected ? bright_color : text_color : dark_color, row.title, Alignment::Left, (width - 74.0f) * scale);
		if (!is_hovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) continue;
		selected = i;
		context.sounds.post("slotPressed");
	}
	if (last_first == 0) return;
	// where one is
	const float bar = (bottom - top) * float(row_count) / float(rows.size());
	const float bar_start = top + (bottom - top - bar) * float(first) / float(last_first);
	list.AddRectFilled(stage.at(x + width + 4.0f, bar_start), stage.at(x + width + 10.0f, bar_start + bar), dark_color, 3.0f * scale);
}

void GameView::draw_workshop()
{
	const game::Game::Workshop& workshop = *game->get_workshop(own_player);
	const GameUi& ui = context.ui;
	const rpg::Hero& hero = game->get_hero(own_player);
	const world::ItemData& data = game->get_item_data();
	const Stage stage(ImGui::GetIO().DisplaySize, Stage::wide_width);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	list.AddRectFilled(stage.at(left - 40.0f, 110.0f), stage.at(right + 40.0f, bottom + 40.0f), IM_COL32(12, 12, 15, 240), 8.0f * scale);
	list.AddRect(stage.at(left - 40.0f, 110.0f), stage.at(right + 40.0f, bottom + 40.0f), IM_COL32(120, 100, 70, 255), 8.0f * scale, 0, 2.0f * scale);
	// where the details are; enchanting needs two lists
	const bool has_two_lists = workshop.kind == game::Game::Workshop::Kind::Enchanting;
	const float middle = has_two_lists ? 1030.0f : 760.0f;
	list.AddLine(stage.at(middle - 25.0f, top), stage.at(middle - 25.0f, bottom), line_color, 2.0f * scale);
	using Workshop = game::Game::Workshop;
	draw_line(list, *ui.title, 44.0f * scale, stage.at((left + right) / 2.0f, 155.0f), title_color, workshop.kind == Workshop::Kind::Training ? "Training" : workshop.kind == Workshop::Kind::Alchemy ? "Alchemy" : workshop.kind == Workshop::Kind::Necromancy ? "Necromancy" : "Enchanting", Alignment::Middle);
	draw_line(list, *ui.text, 28.0f * scale, stage.at(right, 195.0f), title_color, std::format("{} gold", hero.gold), Alignment::Right);
	if (draw_close_button(list, stage.at(right + 10.0f, 150.0f), 18.0f * scale)) input.command = {.kind = Kind::CloseWorkshop, .number = 0, .slot = {}};

	float y = top + 20.0f;
	const float text_width = (right - middle) * scale;
	const auto write = [&](ImU32 color, const std::string& text, float size = 27.0f, bool is_title = false)
	{
		ImFont& font = is_title ? *ui.title : *ui.text;
		const ImVec2 extent = font.CalcTextSizeA(size * scale, 100000.0f, text_width, text.c_str());
		list.AddText(&font, size * scale, stage.at(middle, y), color, text.c_str(), nullptr, text_width);
		y += extent.y / scale + 8.0f;
	};
	const auto draw_button = [&](const std::string& text, bool is_possible)
	{
		const ImVec2 start = stage.at(middle, y + 10.0f);
		const ImVec2 end = stage.at(middle + 330.0f, y + 66.0f);
		const bool is_hovered = is_possible && is_mouse_in(start, end);
		list.AddRectFilled(start, end, is_hovered ? IM_COL32(120, 80, 40, 255) : IM_COL32(50, 42, 34, 255), 5.0f * scale);
		list.AddRect(start, end, is_possible ? title_color : dark_color, 5.0f * scale, 0, 1.5f * scale);
		draw_line(list, *ui.title, 31.0f * scale, stage.at(middle + 165.0f, y + 38.0f), is_hovered ? bright_color : is_possible ? title_color : dark_color, text, Alignment::Middle);
		y += 80.0f;
		return is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	};
	const auto write_ingredients = [&](const world::Formula& formula)
	{
		write(dark_color, "It needs:");
		for (const world::Formula::Ingredient& ingredient : formula.ingredients)
		{
			const int count = hero.inventory.count(ingredient.item);
			write(count >= ingredient.amount ? good_color : bad_color, std::format("{} {} (you have {})", ingredient.amount, get_title(data, ingredient.item), count));
		}
	};
	// a stack only for its picture
	const auto make_row = [&](const std::string& item, std::string title, bool is_possible) { return WorkshopRow{.title = std::move(title), .stack = rpg::ItemStack{.prototype = item, .name = {}, .amount = 1}, .skill = {}, .is_possible = is_possible}; };

	std::vector<WorkshopRow> rows;
	if (workshop.kind == Workshop::Kind::Training)
	{
		const std::vector<world::Lesson> lessons = game->get_lessons(own_player);
		// what the hero knows already isn't interesting anymore
		std::vector<std::size_t> numbers;
		for (std::size_t i = 0; i < lessons.size(); i++)
		{
			const rpg::LessonResult result = rpg::can_take_lesson(hero, lessons[i]);
			if (result == rpg::LessonResult::Known) continue;
			numbers.push_back(i);
			rows.push_back({.title = std::format("{} up to level {}", game->get_skill_data().find(lessons[i].skill)->name, lessons[i].max_level), .stack = std::nullopt, .skill = lessons[i].skill, .is_possible = result == rpg::LessonResult::Possible});
		}
		draw_workshop_list(rows, workshop_rows[0], workshop_first[0], left, middle - left - 60.0f);
		if (rows.empty()) return write(dark_color, "There is nothing left to learn here.");
		const std::size_t number = numbers[workshop_rows[0]];
		const world::Lesson& lesson = lessons[number];
		const world::Skill& skill = *game->get_skill_data().find(lesson.skill);
		write(title_color, skill.name, 38.0f, true);
		write(text_color, std::format("You will be able to raise this skill up to level {} with your points. Now you can reach level {}.", lesson.max_level, rpg::get_skill_cap(hero, lesson.skill)));
		if (const std::size_t level = std::size_t(lesson.max_level); level >= 1 && level <= skill.levels.size() && !skill.levels[level - 1].description.empty()) write(dark_color, std::format("Level {}: {}", level, skill.levels[level - 1].description));
		write(hero.level >= lesson.required_level ? good_color : bad_color, std::format("From level {}", lesson.required_level));
		write(hero.gold >= lesson.gold ? good_color : bad_color, std::format("{} gold", lesson.gold));
		if (draw_button("Learn", rpg::can_take_lesson(hero, lesson) == rpg::LessonResult::Possible)) input.command = {.kind = Kind::TakeLesson, .number = uint32_t(number), .slot = {}};
		return;
	}
	if (workshop.kind == Workshop::Kind::Alchemy)
	{
		std::vector<std::string> formulas = game->get_formulas(own_player, true);
		std::ranges::sort(formulas, {}, [&](const std::string& name) { return get_title(data, data.formulas.at(name).potion); });
		for (const std::string& name : formulas) rows.push_back(make_row(data.formulas.at(name).potion, get_title(data, data.formulas.at(name).potion), rpg::has_ingredients(hero, data.formulas.at(name))));
		draw_workshop_list(rows, workshop_rows[0], workshop_first[0], left, middle - left - 60.0f);
		if (rows.empty()) return write(dark_color, "You don't have any recipes for potions.");
		const std::string& name = formulas[workshop_rows[0]];
		const world::Formula& formula = data.formulas.at(name);
		write(title_color, get_title(data, formula.potion), 38.0f, true);
		write(text_color, data.enchantments.at(formula.enchantment).description);
		write(dark_color, std::format("You have {} of them.", hero.inventory.count(formula.potion)));
		write_ingredients(formula);
		if (draw_button("Brew", rpg::has_ingredients(hero, formula))) input.command = {.kind = Kind::Brew, .number = 0, .slot = name};
		return;
	}

	if (workshop.kind == Workshop::Kind::Necromancy)
	{
		const std::map<std::string, std::string> limbs = rpg::get_limbs(hero);
		// first what the creature has now
		std::vector<std::string> names;
		for (const auto& [part, limb] : limbs)
		{
			names.push_back(limb);
			rows.push_back(make_row(limb, get_title(data, limb) + " (now)", true));
		}
		const std::size_t own_count = names.size();
		for (const rpg::ItemStack& stack : hero.inventory.get_bag())
		{
			const world::ItemPrototype* const prototype = data.find(stack.prototype);
			if (!prototype || prototype->type != "Limb") continue;
			names.push_back(stack.prototype);
			rows.push_back(make_row(stack.prototype, prototype->min_level > 1 ? std::format("{} (level {})", get_title(data, stack.prototype), prototype->min_level) : get_title(data, stack.prototype), !rpg::find_limb_obstacle(hero, data, stack.prototype)));
		}
		draw_workshop_list(rows, workshop_rows[0], workshop_first[0], left, middle - left - 60.0f);
		const std::string& name = names[workshop_rows[0]];
		const auto write_limb = [&](const std::string& item)
		{
			const world::ItemPrototype* const limb = data.find(item);
			if (!limb) return;
			bool does_something = !limb->parameters.empty();
			for (const world::ItemPrototype::Modifier& modifier : limb->modifiers)
			{
				const std::string text = describe(modifier);
				if (text.empty()) continue;
				write(text_color, text);
				does_something = true;
			}
			if (!does_something) write(dark_color, "Only the look changes in this version yet.");
			const std::string& parameters = limb->parameters;
			if (parameters.contains("mage")) write(text_color, "The creature fights with magic.");
			else if (parameters.contains("ranger")) write(text_color, "The creature throws fireballs.");
			else if (parameters.contains("brute")) write(text_color, "The creature rushes at its enemies.");
			else if (parameters.contains("normal")) write(text_color, "The creature strikes with its claws.");
		};
		write(title_color, get_title(data, name), 38.0f, true);
		write_limb(name);
		const world::ItemPrototype* const chosen = data.find(name);
		if (workshop_rows[0] < own_count || !chosen || chosen->slots.empty()) return;
		if (const auto old = limbs.find(chosen->slots.front()); old != limbs.end())
		{
			y += 12.0f;
			write(dark_color, std::format("Instead of: {}", get_title(data, old->second)));
			write_limb(old->second);
		}
		const std::optional<std::string> obstacle = rpg::find_limb_obstacle(hero, data, name);
		if (obstacle) write(bad_color, *obstacle);
		if (draw_button("Attach", !obstacle)) input.command = {.kind = Kind::AttachLimb, .number = 0, .slot = name};
		return;
	}

	// what can be enchanted: first what the hero wears
	std::vector<std::pair<std::string, std::size_t>> places;
	const auto add_item = [&](const rpg::ItemStack& stack, const std::string& slot, std::size_t number)
	{
		const world::ItemPrototype* const prototype = data.find(stack.prototype);
		if (!prototype || (rpg::get_enchantment_slots(*prototype) == 0 && prototype->charm_slots == 0)) return;
		places.emplace_back(slot, number);
		rows.push_back({.title = get_title(data, stack.prototype) + (slot.empty() ? "" : " (worn)"), .stack = stack, .skill = {}, .is_possible = true});
	};
	for (const auto& [slot, stack] : hero.inventory.get_worn()) add_item(stack, slot, 0);
	for (std::size_t i = 0; i < hero.inventory.get_bag().size(); i++) add_item(hero.inventory.get_bag()[i], {}, i);
	constexpr float item_width = 420.0f;
	constexpr float additions_x = 555.0f;
	constexpr float additions_width = 430.0f;
	draw_workshop_list(rows, workshop_rows[0], workshop_first[0], left, item_width);
	if (rows.empty()) return write(dark_color, "You have nothing that can be enchanted.");
	const auto [slot, number] = places[workshop_rows[0]];
	const rpg::ItemStack& stack = *rpg::find_stack(hero, slot, number);
	const world::ItemPrototype& prototype = *data.find(stack.prototype);
	write(title_color, get_title(data, stack.prototype), 38.0f, true);
	write(dark_color, std::format("{} of {} enchantments, {} of {} charms", prototype.enchantments.size() + stack.enchantments.size(), rpg::get_enchantment_slots(prototype), stack.charms.size(), prototype.charm_slots));
	for (const std::vector<std::string>* const names : {&prototype.enchantments, &stack.enchantments})
	{
		for (const std::string& name : *names)
		{
			if (const auto effect = data.enchantments.find(name); effect != data.enchantments.end()) write(good_color, effect->second.description, 24.0f);
		}
	}
	for (const std::string& charm : stack.charms) write(good_color, get_title(data, charm), 24.0f);
	// Only what fits to it, and the best first. Whatever is missing is told below.
	std::vector<std::string> additions;
	for (const rpg::ItemStack& other : hero.inventory.get_bag())
	{
		const world::ItemPrototype* const charm = data.find(other.prototype);
		if (charm && charm->type == "Charm" && prototype.charm_slots > 0) additions.push_back(other.prototype);
	}
	std::ranges::sort(additions, {}, [&](const std::string& name) { return get_title(data, name); });
	const std::string type = prototype.type == "Weapon" ? "weapon" : prototype.type == "Armor" ? "armor" : "jewelry";
	std::vector<std::string> formulas = game->get_formulas(own_player, false);
	std::erase_if(formulas, [&](const std::string& name) { return data.enchantments.at(data.formulas.at(name).enchantment).item_type != type; });
	std::ranges::stable_sort(formulas, [&](const std::string& a, const std::string& b) { return rpg::has_ingredients(hero, data.formulas.at(a)) > rpg::has_ingredients(hero, data.formulas.at(b)); });
	additions.insert(additions.end(), formulas.begin(), formulas.end());
	if (additions.empty()) return write(dark_color, "You don't have any formulas or charms for this.");
	std::vector<WorkshopRow> choices;
	for (const std::string& name : additions)
	{
		const auto formula = data.formulas.find(name);
		const bool is_possible = !rpg::find_enchanting_obstacle(hero, data, stack, name);
		if (formula == data.formulas.end()) choices.push_back(make_row(name, get_title(data, name), is_possible));
		else
		{
			const world::ItemEffect& effect = data.enchantments.at(formula->second.enchantment);
			choices.push_back(make_row(name, effect.min_level > 1 ? std::format("{} (level {})", effect.title, effect.min_level) : effect.title, is_possible));
		}
	}
	draw_workshop_list(choices, workshop_rows[1], workshop_first[1], additions_x, additions_width);
	const std::string& addition = additions[workshop_rows[1]];
	const auto formula = data.formulas.find(addition);
	const world::ItemEffect* const effect = formula == data.formulas.end() ? nullptr : &data.enchantments.at(formula->second.enchantment);
	y += 16.0f;
	write(title_color, effect ? effect->title : get_title(data, addition), 32.0f, true);
	if (!effect)
	{
		for (const world::ItemPrototype::Modifier& modifier : data.find(addition)->modifiers)
		{
			const std::string text = describe(modifier);
			write(text.empty() ? dark_color : text_color, text.empty() ? "This charm doesn't do anything in this version yet." : text);
		}
	}
	if (effect)
	{
		write(text_color, effect->description);
		write_ingredients(formula->second);
	}
	const std::optional<std::string> obstacle = rpg::find_enchanting_obstacle(hero, data, stack, addition);
	if (obstacle) write(bad_color, *obstacle);
	if (draw_button(effect ? "Enchant" : "Put it in", !obstacle)) input.command = {.kind = Kind::Enchant, .number = uint32_t(number), .slot = addition, .target = slot};
}
} // namespace app
