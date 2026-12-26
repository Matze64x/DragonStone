// the windows of GameView in the style of the original: the inventory, containers, trade, quests, dialogs and messages
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <iterator>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>

#include "app/game_view.hpp"
#include "app/stage.hpp"
#include "formats/text.hpp"
#include "rpg/equipment.hpp"

namespace app
{
namespace
{
using Kind = game::PlayerInput::Command::Kind;

constexpr ImU32 bright_color = IM_COL32(255, 244, 214, 255);
constexpr ImU32 text_color = IM_COL32(222, 205, 170, 255);
constexpr ImU32 title_color = IM_COL32(255, 200, 110, 255);
constexpr ImU32 dark_color = IM_COL32(140, 130, 112, 255);
constexpr ImU32 gold_color = IM_COL32(255, 204, 51, 255);
constexpr ImU32 bad_color = IM_COL32(225, 105, 80, 255);
constexpr ImU32 back_color = IM_COL32(6, 6, 9, 245);
constexpr ImU32 line_color = IM_COL32(90, 86, 78, 110);

constexpr float text_size = 28.0f;

// Where one can wear something: on both sides of the character, on the plates that stick out of the frame.
struct WornSlot
{
	const char* name;
	// how the empty one looks
	const char* picture;
	ImVec2 plate;
	// on the plate; half as large if two of them share it
	ImVec2 place;
	bool is_small = false;
	ImVec2 picture_offset;
};
constexpr float left_plate = 70.0f;
constexpr float right_plate = 590.0f;
constexpr float plate_y = 163.0f;
constexpr std::array<WornSlot, 12> worn_slots{{{"Neck", "equipment_I17", {left_plate, plate_y}, {12.0f, 43.0f}, false, {-1.0f, -14.0f}}, {"RingL", "equipment_I13", {left_plate, plate_y + 124.0f}, {68.0f, 53.0f}, true, {14.0f, 37.0f}}, {"RingR", "", {left_plate, plate_y + 124.0f}, {20.0f, 100.0f}, true, {}},
	{"handL", "equipment_IF", {left_plate, plate_y + 248.0f}, {12.0f, 43.0f}, false, {10.0f, 0.0f}}, {"handR", "equipment_I11", {left_plate, plate_y + 372.0f}, {12.0f, 43.0f}, false, {10.0f, 0.0f}}, {"belt", "equipment_IB", {left_plate, plate_y + 496.0f}, {12.0f, 43.0f}, false, {0.0f, 28.0f}},
	{"helmet", "equipment_I15", {right_plate, plate_y}, {15.0f, 42.0f}, false, {16.0f, -8.0f}}, {"torso", "equipment_I9", {right_plate, plate_y + 124.0f}, {15.0f, 42.0f}, false, {-4.0f, 0.0f}}, {"gloves", "equipment_I19", {right_plate, plate_y + 248.0f}, {15.0f, 42.0f}, false, {2.0f, -4.0f}},
	{"pants", "equipment_ID", {right_plate, plate_y + 372.0f}, {15.0f, 42.0f}, false, {17.0f, -10.0f}}, {"feet", "equipment_I1B", {right_plate, plate_y + 496.0f}, {24.0f, 55.0f}, true, {0.0f, 0.0f}}, {"shoulders", "equipment_I1D", {right_plate, plate_y + 496.0f}, {73.0f, 100.0f}, true, {50.0f, 26.0f}}}};

// the armor of a dragon, with the most similar pictures
constexpr std::array<WornSlot, 5> dragon_slots{{{"dragon tail", "equipment_IB", {left_plate, plate_y + 248.0f}, {12.0f, 43.0f}, false, {0.0f, 28.0f}}, {"dragon head", "equipment_I15", {right_plate, plate_y}, {15.0f, 42.0f}, false, {16.0f, -8.0f}}, {"dragon torso", "equipment_I9", {right_plate, plate_y + 124.0f}, {15.0f, 42.0f}, false, {-4.0f, 0.0f}},
	{"dragon claws", "equipment_I19", {right_plate, plate_y + 248.0f}, {15.0f, 42.0f}, false, {2.0f, -4.0f}}, {"dragon legs", "equipment_ID", {right_plate, plate_y + 372.0f}, {15.0f, 42.0f}, false, {17.0f, -10.0f}}}};

// what the tabs above the items show, and their pictures
constexpr std::array<const char*, 6> tab_pictures{"bt_chest_I2F", "bt_chest_I31", "bt_chest_I33", "bt_chest_I35", "inventory_I16", "bt_chest_I37"};

bool belongs_to_tab(const world::ItemPrototype* prototype, std::size_t tab)
{
	if (tab + 1 == tab_pictures.size()) return true;
	if (!prototype) return false;
	switch (tab)
	{
		case 0: return prototype->type == "Weapon";
		case 1: return prototype->type == "Armor" || prototype->type == "DragonArmor";
		case 2: return prototype->type == "Equipment" || prototype->type == "Charm" || prototype->type == "Gem";
		case 3: return prototype->type == "Consumable" || prototype->type == "Ingredient";
		default: return prototype->type == "Readable";
	}
}

void draw_wrapped(ImDrawList& list, ImFont& font, float size, ImVec2& place, float width, ImU32 color, const std::string& text)
{
	if (text.empty()) return;
	list.AddText(&font, size, place, color, text.c_str(), nullptr, width);
	place.y += font.CalcTextSizeA(size, 100000.0f, width, text.c_str()).y;
}
} // namespace

std::string GameView::describe(const world::ItemPrototype::Modifier& modifier)
{
	constexpr std::array<std::pair<std::string_view, const char*>, 27> names{{{"vitality", "vitality"}, {"meleedamagepercentilemods", "% melee damage"}, {"magicdamagepercentilemods", "% magic damage"}, {"strength", "strength"}, {"dexterity", "dexterity"}, {"intelligence", "intelligence"}, {"stamina", "spirit"}, {"hpflatmods", "health"}, {"endflatmods", "mana"}, {"hppercentilemods", "% health"}, {"endpercentilemods", "% mana"}, {"hpregeneration", "health per minute"}, {"endregeneration", "mana per minute"}, {"conditionedbodyflatmods", "conditioned body (burning, poison and bleeding are over sooner)"}, {"conditionedbodypercentilemods", "% conditioned body"}, {"indomitablewillflatmods", "indomitable will (stuns are over sooner)"}, {"indomitablewillpercentilemods", "% indomitable will"}, {"heightenedreflexesflatmods", "% damage of critical hits"}, {"heightenedreflexespercentilemods", "% damage of critical hits"}, {"critchance", "% chance for critical hits"}, {"meleeresistanceflatmods", "armor"}, {"rangedresistanceflatmods", "armor against arrows"}, {"magicresistanceflatmods", "armor against magic"}, {"meleedamageflatmods", "melee damage"}, {"rangeddamageflatmods", "damage with bows"}, {"magicdamageflatmods", "magic damage"}, {"flyingoffence", "damage as a dragon"}}};
	const std::string_view type = modifier.type;
	if (type == "flyingdefence") return std::format("+{:g}% defense as a dragon", modifier.value);
	const auto name = std::ranges::find(names, type, &std::pair<std::string_view, const char*>::first);
	if (name == names.end()) return {};
	const std::string_view text = name->second;
	return std::format("+{:g}{}{}", modifier.value, text.starts_with('%') ? "" : modifier.is_percent ? "% " : " ", text);
}

void GameView::note_hover(std::string id)
{
	if (id != last_hovered && !id.empty()) context.sounds.post("slotRollOver");
	last_hovered = std::move(id);
}

bool GameView::draw_plate_button(ImDrawList& list, const std::string& text, ImVec2 start, float scale)
{
	const GameUi::Picture& picture = context.ui.find("animatedWait_I1C");
	const ImVec2 end(start.x + picture.width * scale, start.y + picture.height * scale);
	const bool is_hovered = is_mouse_in(start, end);
	GameUi::draw(list, picture, start, scale, is_hovered ? IM_COL32_WHITE : IM_COL32(200, 200, 200, 255));
	draw_line(list, *context.ui.title, 27.0f * scale, ImVec2((start.x + end.x) / 2.0f, (start.y + end.y) / 2.0f), is_hovered ? bright_color : text_color, text, Alignment::Middle, (end.x - start.x) * 0.85f);
	return is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

bool GameView::draw_close_button(ImDrawList& list, ImVec2 middle, float radius)
{
	const GameUi::Picture& picture = context.ui.find("battleTower_main_IC");
	const float scale = 2.0f * radius / std::max(picture.width, 1.0f);
	const ImVec2 start(middle.x - radius, middle.y - radius);
	const bool is_hovered = is_mouse_in(start, ImVec2(middle.x + radius, middle.y + radius));
	GameUi::draw(list, picture, start, scale, is_hovered ? IM_COL32_WHITE : IM_COL32(190, 190, 190, 255));
	return is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

void GameView::draw_stack(ImDrawList& list, const rpg::ItemStack& stack, ImVec2 start, float size, bool is_bright)
{
	const world::ItemPrototype* const prototype = game->get_item_data().find(stack.prototype);
	const uint64_t icon = prototype ? find_icon(prototype->icon) : 0;
	const ImVec2 end(start.x + size, start.y + size);
	if (icon != 0) list.AddImage(ImTextureID(icon), start, end, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), is_bright ? IM_COL32_WHITE : IM_COL32(110, 100, 100, 255));
	// the beginning of the name has to do
	else list.AddText(context.ui.text, size * 0.24f, ImVec2(start.x + size * 0.06f, start.y + size * 0.06f), text_color, prototype && !prototype->title.empty() ? prototype->title.c_str() : stack.prototype.c_str(), nullptr, size * 0.88f);
	if (stack.amount <= 1) return;
	const ImVec2 corner(end.x - size * 0.06f, end.y - size * 0.16f);
	const std::string amount = std::to_string(stack.amount);
	draw_line(list, *context.ui.title, size * 0.3f, ImVec2(corner.x + 1.0f, corner.y + 1.0f), IM_COL32(0, 0, 0, 255), amount, Alignment::Right);
	draw_line(list, *context.ui.title, size * 0.3f, corner, bright_color, amount, Alignment::Right);
}

void GameView::draw_item_description(const rpg::ItemStack& stack, const std::string& note)
{
	constexpr float width = 400.0f;
	constexpr float margin = 24.0f;
	const GameUi& ui = context.ui;
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = Stage(screen).scale;
	const world::ItemPrototype* const prototype = game->get_item_data().find(stack.prototype);
	struct Line
	{
		std::string text;
		ImU32 color = text_color;
		bool is_title = false;
	};
	std::vector<Line> lines{{.text = prototype && !prototype->title.empty() ? prototype->title : stack.prototype, .color = title_color, .is_title = true}};
	if (prototype)
	{
		if (prototype->max_damage > 0) lines.push_back({.text = std::format("Damage {} - {}", prototype->min_damage, prototype->max_damage)});
		if (prototype->max_magic_damage > 0) lines.push_back({.text = std::format("Magic damage {} - {}", prototype->min_magic_damage, prototype->max_magic_damage)});
		if (prototype->melee_armor > 0) lines.push_back({.text = std::format("Armor {}", prototype->melee_armor)});
		if (prototype->ranged_armor > 0) lines.push_back({.text = std::format("Armor against arrows {}", prototype->ranged_armor)});
		if (prototype->magic_armor > 0) lines.push_back({.text = std::format("Armor against magic {}", prototype->magic_armor)});
		for (const world::ItemEffect& effect : prototype->effects) lines.push_back({.text = effect.description});
		for (const world::ItemPrototype::Modifier& modifier : prototype->modifiers)
		{
			if (std::string text = describe(modifier); !text.empty()) lines.push_back({.text = std::move(text), .color = bright_color});
		}
		for (const world::ItemPrototype::SkillBoost& boost : prototype->skill_boosts)
		{
			const world::Skill* const skill = game->get_skill_data().find(boost.skill);
			if (skill) lines.push_back({.text = std::format("+{} {}", boost.levels, skill->name), .color = bright_color});
		}
		for (const std::vector<std::string>* const names : {&prototype->enchantments, &stack.enchantments})
		{
			for (const std::string& name : *names)
			{
				const auto effect = game->get_item_data().enchantments.find(name);
				if (effect != game->get_item_data().enchantments.end()) lines.push_back({.text = effect->second.description, .color = IM_COL32(140, 180, 255, 255)});
			}
		}
		for (const std::string& name : stack.charms)
		{
			const world::ItemPrototype* const charm = game->get_item_data().find(name);
			if (!charm) continue;
			for (const world::ItemPrototype::Modifier& modifier : charm->modifiers)
			{
				if (const std::string text = describe(modifier); !text.empty()) lines.push_back({.text = std::format("{} ({})", text, charm->title), .color = IM_COL32(140, 180, 255, 255)});
			}
		}
		if (int(stack.charms.size()) < prototype->charm_slots) lines.push_back({.text = std::format("Room for {} more charms", prototype->charm_slots - int(stack.charms.size())), .color = dark_color});
		if (!prototype->slots.empty() && prototype->min_level > 1) lines.push_back({.text = std::format("From level {}", prototype->min_level), .color = game->get_hero(own_player).level < prototype->min_level ? bad_color : dark_color});
		if (!prototype->description.empty()) lines.push_back({.text = prototype->description, .color = dark_color});
		if (prototype->gold > 0) lines.push_back({.text = std::format("Worth {} gold", prototype->gold), .color = gold_color});
	}
	if (!note.empty()) lines.push_back({.text = note, .color = bright_color});
	const auto get_font = [&](const Line& line) { return line.is_title ? ui.title : ui.text; };
	const auto get_size = [&](const Line& line) { return (line.is_title ? 32.0f : 25.0f) * scale; };
	constexpr float gap = 5.0f;
	const float text_width = (width - 2.0f * margin) * scale;
	float height = 2.0f * margin * scale;
	for (const Line& line : lines) height += get_font(line)->CalcTextSizeA(get_size(line), 100000.0f, text_width, line.text.c_str()).y + gap * scale;

	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const ImVec2 extent(width * scale, height);
	// next to the mouse, on the side with more room
	ImVec2 start(mouse.x + 26.0f * scale, mouse.y + 10.0f * scale);
	if (start.x + extent.x > screen.x) start.x = mouse.x - extent.x - 26.0f * scale;
	start.y = std::clamp(start.y, 14.0f * scale, std::max(screen.y - extent.y - 14.0f * scale, 14.0f * scale));
	const ImVec2 end(start.x + extent.x, start.y + extent.y);
	list.AddRectFilled(start, end, back_color);
	list.AddRect(start, end, line_color, 0.0f, 0, 2.0f * scale);
	// both pictures have a left and a right corner
	const auto draw_corners = [&](const char* name, float y, bool is_below)
	{
		const GameUi::Picture& picture = ui.find(name);
		if (picture.id == 0) return;
		const float size = 0.55f * scale;
		const float half = std::min(picture.width / 2.0f, extent.x / 2.0f / size);
		const float part = half / picture.width;
		const float edge = 14.0f * scale;
		const float top = is_below ? y + edge - picture.height * size : y - edge;
		list.AddImage(ImTextureID(picture.id), ImVec2(start.x - edge, top), ImVec2(start.x - edge + half * size, top + picture.height * size), ImVec2(0.0f, 0.0f), ImVec2(part, 1.0f));
		list.AddImage(ImTextureID(picture.id), ImVec2(end.x + edge - half * size, top), ImVec2(end.x + edge, top + picture.height * size), ImVec2(1.0f - part, 0.0f), ImVec2(1.0f, 1.0f));
	};
	draw_corners("tooltip_IE", start.y, false);
	draw_corners("tooltip_I13", end.y, true);
	ImVec2 place(start.x + margin * scale, start.y + margin * scale);
	for (const Line& line : lines)
	{
		draw_wrapped(list, *get_font(line), get_size(line), place, text_width, line.color, line.text);
		place.y += gap * scale;
	}
}

GameView::Selection GameView::draw_items(ImDrawList& list, ItemList& view, const std::vector<rpg::ItemStack>& stacks, const Grid& grid, float scale, const std::function<bool(const rpg::ItemStack&)>& is_possible)
{
	Selection selection;
	std::vector<std::size_t> numbers;
	for (std::size_t i = 0; i < stacks.size(); i++)
	{
		if (belongs_to_tab(game->get_item_data().find(stacks[i].prototype), view.tab)) numbers.push_back(i);
	}
	const std::size_t columns = grid.columns;
	const std::size_t row_count = (numbers.size() + columns - 1) / columns;
	const std::size_t last_first_row = row_count > grid.rows ? row_count - grid.rows : 0;
	const ImVec2 cell(grid.cell.x * scale, grid.cell.y * scale);
	const ImVec2 end(grid.start.x + cell.x * float(columns), grid.start.y + cell.y * float(grid.rows));
	if (is_mouse_in(grid.start, end) && ImGui::GetIO().MouseWheel != 0.0f) view.first_row = ImGui::GetIO().MouseWheel < 0.0f ? view.first_row + 1 : view.first_row - std::min<std::size_t>(view.first_row, 1);
	view.first_row = std::min(view.first_row, last_first_row);
	if (grid.has_lines)
	{
		for (std::size_t i = 1; i < columns; i++) list.AddLine(ImVec2(grid.start.x + cell.x * float(i), grid.start.y), ImVec2(grid.start.x + cell.x * float(i), end.y), line_color);
		for (std::size_t i = 1; i < grid.rows; i++) list.AddLine(ImVec2(grid.start.x, grid.start.y + cell.y * float(i)), ImVec2(end.x, grid.start.y + cell.y * float(i)), line_color);
	}
	for (std::size_t i = view.first_row * columns; i < std::min(numbers.size(), (view.first_row + grid.rows) * columns); i++)
	{
		const std::size_t number = numbers[i];
		const std::size_t place = i - view.first_row * columns;
		const ImVec2 start(grid.start.x + cell.x * float(place % columns), grid.start.y + cell.y * float(place / columns));
		const ImVec2 cell_end(start.x + cell.x, start.y + cell.y);
		const float size = std::min(cell.x, cell.y) - 6.0f * scale;
		const bool can_be_taken = !is_possible || is_possible(stacks[number]);
		draw_stack(list, stacks[number], ImVec2((start.x + cell_end.x - size) / 2.0f, (start.y + cell_end.y - size) / 2.0f), size, can_be_taken);
		if (!is_mouse_in(start, cell_end)) continue;
		list.AddRect(ImVec2(start.x + 1.0f, start.y + 1.0f), ImVec2(cell_end.x - 1.0f, cell_end.y - 1.0f), title_color, 6.0f * scale, 0, 2.0f * scale);
		selection.hovered = number;
		if (can_be_taken && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) selection.clicked = number;
	}
	if (last_first_row > 0)
	{
		// where one is
		const float height = end.y - grid.start.y;
		const float bar_height = height * float(grid.rows) / float(row_count);
		const float bar_start = grid.start.y + (height - bar_height) * float(view.first_row) / float(last_first_row);
		list.AddRectFilled(ImVec2(end.x + 3.0f * scale, bar_start), ImVec2(end.x + 9.0f * scale, bar_start + bar_height), dark_color, 3.0f * scale);
	}
	return selection;
}

void GameView::draw_tabs(ImDrawList& list, ItemList& view, ImVec2 start, float scale)
{
	constexpr float distance = 110.0f;
	const GameUi& ui = context.ui;
	const GameUi::Picture& plate = ui.find("bt_chest_I2A");
	for (std::size_t i = 0; i < tab_pictures.size(); i++)
	{
		const ImVec2 corner(start.x + distance * float(i) * scale, start.y);
		// the plates lie one over the other
		const bool is_hovered = is_mouse_in(ImVec2(corner.x + 10.0f * scale, corner.y), ImVec2(corner.x + (10.0f + distance) * scale, corner.y + plate.height * scale));
		const bool is_selected = view.tab == i;
		GameUi::draw(list, plate, corner, scale, is_selected ? IM_COL32_WHITE : is_hovered ? IM_COL32(190, 190, 190, 255) : IM_COL32(120, 120, 120, 255));
		const GameUi::Picture& picture = ui.find(tab_pictures[i]);
		GameUi::draw(list, picture, ImVec2(corner.x + (60.0f - picture.width / 2.0f) * scale, corner.y + (35.0f - picture.height / 2.0f) * scale), scale, is_selected || is_hovered ? IM_COL32_WHITE : IM_COL32(150, 150, 150, 255));
		if (!is_hovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) continue;
		context.sounds.post("buttonPressed");
		view = {.tab = i, .first_row = 0};
	}
}

void GameView::draw_inventory()
{
	constexpr ImVec2 stat_circle(1049.0f, 855.0f);
	constexpr float stat_distance = 46.6f;
	const GameUi& ui = context.ui;
	const rpg::Hero& hero = game->get_hero(own_player);
	const world::ItemData& data = game->get_item_data();
	const Stage stage(ImGui::GetIO().DisplaySize, Stage::wide_width);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	std::string hovered;

	// The character itself is in the world behind the hole of the frame. The plates come out from under it.
	const GameUi::Picture& left = ui.find("equipment_I7");
	const GameUi::Picture& right = ui.find("equipment_I2D");
	const rpg::ItemStack* described = nullptr;
	if (!game->knows_dragon(own_player)) shows_dragon_items = false;
	for (const WornSlot& slot : shows_dragon_items ? std::span<const WornSlot>(dragon_slots) : std::span<const WornSlot>(worn_slots))
	{
		const auto stack = hero.inventory.get_worn().find(slot.name);
		const bool is_left = slot.plate.x == left_plate;
		// the second one on a plate comes after the first one
		const bool is_first = !slot.is_small || std::string_view(slot.name) == "RingL" || std::string_view(slot.name) == "feet";
		if (is_first) GameUi::draw(list, is_left ? right : left, stage.at(slot.plate.x, slot.plate.y), scale);
		const float size = (slot.is_small ? 48.0f : 98.0f) * scale;
		const ImVec2 start = stage.at(slot.plate.x + slot.place.x, slot.plate.y + slot.place.y);
		const ImVec2 end(start.x + size, start.y + size);
		const bool is_hovered = is_mouse_in(start, end);
		if (stack != hero.inventory.get_worn().end())
		{
			draw_stack(list, stack->second, start, size, true);
			if (is_hovered)
			{
				described = &stack->second;
				hovered = slot.name;
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					input.command = {.kind = Kind::TakeOff, .number = 0, .slot = slot.name};
					context.sounds.post("slotPressed");
				}
			}
		}
		else if (*slot.picture != '\0') GameUi::draw(list, ui.find(slot.picture), stage.at(slot.plate.x + 16.4f + slot.picture_offset.x, slot.plate.y + 54.0f + slot.picture_offset.y), scale);
		if (is_hovered) list.AddRect(start, end, title_color, 6.0f * scale, 0, 2.0f * scale);
	}
	GameUi::draw(list, ui.find("equipment_I2A"), stage.at(-64.0f, 0.0f), scale);
	GameUi::draw(list, ui.find("inventory_I22"), stage.at(754.8f, 0.0f), scale);
	GameUi::draw(list, ui.find("equipment_I4D"), stage.at(29.5f, 877.0f), scale);
	// what is in the hands; there is room for two more pairs
	float weapon_x = 118.0f;
	for (const char* const hand : {"handR", "handL"})
	{
		if (shows_dragon_items) break;
		const auto stack = hero.inventory.get_worn().find(hand);
		if (stack != hero.inventory.get_worn().end()) draw_stack(list, stack->second, stage.at(weapon_x, 940.0f), 66.0f * scale, true);
		weapon_x += 36.0f;
	}

	const auto write = [&](float x, float y, ImU32 color, const std::string& text, Alignment alignment = Alignment::Left, float max_width = 0.0f) { draw_line(list, *ui.text, text_size * scale, stage.at(x, y), color, text, alignment, max_width * scale); };
	draw_line(list, *ui.title, 34.0f * scale, stage.at(410.0f, 104.0f), title_color, shows_dragon_items ? "Dragon" : "Character", Alignment::Middle);
	if (game->knows_dragon(own_player))
	{
		const bool is_over = is_mouse_in(stage.at(310.0f, 122.0f), stage.at(510.0f, 152.0f));
		draw_line(list, *ui.text, text_size * scale, stage.at(410.0f, 136.0f), is_over ? bright_color : title_color, shows_dragon_items ? "To the character" : "To the dragon", Alignment::Middle);
		if (is_over) hovered = "form";
		if (is_over && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			shows_dragon_items = !shows_dragon_items;
			context.sounds.post("buttonPressed");
		}
	}
	write(814.0f, 690.0f, bright_color, std::format("Level {}", hero.level));
	write(1510.0f, 690.0f, text_color, std::format("{} of {} experience", hero.experience, rpg::get_needed_experience(hero.level + 1)), Alignment::Right);
	GameUi::draw(list, ui.find("inventory_I44"), stage.at(1470.0f, 778.0f), scale * 0.55f);
	write(1462.0f, 797.0f, gold_color, std::format("{}", hero.gold), Alignment::Right);

	const rpg::Stats current = rpg::get_stats(hero);
	const std::array<std::pair<const char*, int>, 5> stats{{{"Vitality", current.vitality}, {"Strength", current.strength}, {"Dexterity", current.dexterity}, {"Intelligence", current.intelligence}, {"Spirit", current.spirit}}};
	const std::array<int, 5> own_stats{hero.stats.vitality, hero.stats.strength, hero.stats.dexterity, hero.stats.intelligence, hero.stats.spirit};
	for (std::size_t i = 0; i < stats.size(); i++)
	{
		const float y = stat_circle.y + stat_distance * float(i);
		write(786.0f, y, text_color, stats[i].first);
		// green if something helps at the moment
		write(1012.0f, y, stats[i].second > own_stats[i] ? IM_COL32(140, 225, 130, 255) : bright_color, std::to_string(stats[i].second), Alignment::Right);
		const int change = draw_arrows(list, stage.at(stat_circle.x, y - 1.0f), 15.0f * scale, scale * 0.62f, own_stats[i] > 0, hero.stat_points > 0);
		if (change == 0) continue;
		input.command = {.kind = change > 0 ? Kind::RaiseStat : Kind::LowerStat, .number = uint32_t(i), .slot = {}};
		context.sounds.post(change > 0 ? "StatUp" : "StatDown");
	}
	const rpg::Range damage = rpg::get_damage(hero, data);
	const rpg::Armor armor = rpg::get_armor(hero, data);
	std::vector<std::pair<std::string, std::string>> values{{"Health", std::format("{} / {}", int(std::ceil(hero.health)), rpg::get_max_health(hero))}, {"Mana", std::format("{} / {}", int(hero.mana), rpg::get_max_mana(hero))}, {"Damage", std::format("{} - {}", damage.min, damage.max)}, {"Armor", std::to_string(armor.melee)}, {"Points for stats", std::to_string(hero.stat_points)}, {std::format("Points for skills ({})", context.keys.get_name(KeyAction::Skills)), std::to_string(hero.skill_points)}};
	for (std::size_t i = 0; i < values.size(); i++)
	{
		const float y = 850.0f + 39.0f * float(i);
		const bool is_open = i >= 4 && values[i].second != "0";
		write(1145.0f, y, is_open ? title_color : dark_color, values[i].first);
		write(1510.0f, y, is_open ? title_color : bright_color, values[i].second, Alignment::Right);
	}

	std::string note;
	const std::vector<rpg::ItemStack>& bag = hero.inventory.get_bag();
	draw_tabs(list, bag_view, stage.at(766.0f, 97.0f), scale);
	const Selection selection = draw_items(list, bag_view, bag, {.start = stage.at(800.0f, 173.0f), .cell = {71.0f, 68.5f}, .columns = 10, .rows = 7}, scale, {});
	if (selection.hovered)
	{
		described = &bag[*selection.hovered];
		hovered = std::format("bag{}", *selection.hovered);
		for (uint32_t i = 0; i < hero.slots.size() && game->can_be_in_slot(described->prototype); i++)
		{
			if (context.keys.was_pressed(KeyAction(std::size_t(KeyAction::Skill1) + i))) input.command = {.kind = Kind::SetSlot, .number = i, .slot = std::string(rpg::item_slot_start) + described->prototype};
		}
		if (game->can_drop(*described))
		{
			note = "Right click: put it down, for anybody to take";
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) input.command = {.kind = Kind::Drop, .number = uint32_t(*selection.hovered), .slot = {}};
		}
	}
	std::optional<std::size_t> used = selection.clicked;
	if (used && game->can_be_in_slot(bag[*used].prototype))
	{
		// it may be on the way to a slot of the bar
		dragged = std::string(rpg::item_slot_start) + formats::to_lower(bag[*used].prototype);
		drag_start = ImGui::GetIO().MousePos;
		used.reset();
	}
	constexpr float max_click_distance = 8.0f;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	if (!dragged.empty() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && std::hypot(mouse.x - drag_start.x, mouse.y - drag_start.y) < max_click_distance)
	{
		const auto stack = std::ranges::find_if(bag, [&](const rpg::ItemStack& candidate) { return dragged.substr(rpg::item_slot_start.size()) == formats::to_lower(candidate.prototype); });
		if (stack != bag.end()) used = std::size_t(stack - bag.begin());
		dragged.clear();
	}
	if (used)
	{
		const world::ItemPrototype* const prototype = data.find(bag[*used].prototype);
		if (prototype && !prototype->slots.empty()) shows_dragon_items = prototype->type == "DragonArmor";
		input.command = {.kind = Kind::Wear, .number = uint32_t(*used), .slot = {}};
		context.sounds.post("slotPressed");
		open_book(bag[*used]);
	}
	// the red one is a part of the frame
	if (is_mouse_in(stage.at(1536.0f, 60.0f), stage.at(1576.0f, 100.0f)) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) open_window(Window::None);
	note_hover(std::move(hovered));
	if (described) draw_item_description(*described, note);
}

void GameView::open_book(const rpg::ItemStack& stack)
{
	const world::ItemPrototype* const prototype = game->get_item_data().find(stack.prototype);
	if (!prototype || prototype->book.empty()) return;
	Book next{.title = prototype->title, .pages = world::load_book(files, prototype->book), .is_scroll = formats::to_lower(prototype->model_file).contains("scroll")};
	if (!next.pages.empty()) book = std::move(next);
}

void GameView::draw_book()
{
	constexpr ImU32 ink_color = IM_COL32(48, 30, 16, 255);
	constexpr ImU32 title_ink_color = IM_COL32(110, 40, 15, 255);
	// The places for the text: both sides of the book, or the whole letter.
	struct Side
	{
		ImVec2 start;
		ImVec2 size;
	};
	const std::vector<Side> places = book->is_scroll ? std::vector<Side>{{{512.0f, 170.0f}, {552.0f, 760.0f}}} : std::vector<Side>{{{326.0f, 225.0f}, {425.0f, 700.0f}}, {{862.0f, 225.0f}, {425.0f, 700.0f}}};
	const GameUi& ui = context.ui;
	const Stage stage(ImGui::GetIO().DisplaySize);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	list.AddRectFilled(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 130));
	if (book->is_scroll) GameUi::draw(list, ui.find("scroll_I3"), stage.at(420.0f, 80.0f), scale);
	else GameUi::draw(list, ui.find("book_IE"), stage.at(0.0f, 0.0f), scale);

	// The lines are broken anew in every frame, as that depends on the size of the window. Each page of the book begins on a new side.
	const float size = 28.0f * scale;
	const float title_size = 36.0f * scale;
	const float width = places.front().size.x * scale;
	const float height = places.front().size.y * scale;
	const float title_height = ui.title->CalcTextSizeA(title_size, 100000.0f, width, book->title.c_str()).y + 18.0f * scale;
	std::vector<std::string> sides;
	for (const std::string& page : book->pages)
	{
		float left = 0.0f;
		const char* position = page.data();
		const char* const end = page.data() + page.size();
		while (position < end)
		{
			if (left < size)
			{
				left = height - (sides.empty() ? title_height : 0.0f);
				sides.emplace_back();
			}
			const char* const text_end = std::find(position, end, '\n');
			const char* line_end = position == text_end ? text_end : ui.text->CalcWordWrapPositionA(size / ui.text->FontSize, position, text_end, width);
			if (line_end == position && position < text_end) line_end = position + 1;
			sides.back().append(position, line_end).push_back('\n');
			left -= size;
			position = line_end;
			// the space or the end of the line, at which it was broken
			if (position < end && (*position == '\n' || *position == ' ')) position++;
		}
	}
	const std::size_t count = places.size();
	const std::size_t last = sides.empty() ? 0 : (sides.size() - 1) / count * count;
	const auto draw_arrow = [&](const char* name, float x, bool is_possible)
	{
		const GameUi::Picture& picture = ui.find(name);
		const ImVec2 start = stage.at(x, 583.0f);
		if (!is_possible) return false;
		const bool is_hovered = is_mouse_in(start, ImVec2(start.x + picture.width * scale, start.y + picture.height * scale));
		GameUi::draw(list, picture, start, scale, is_hovered ? IM_COL32_WHITE : IM_COL32(190, 190, 190, 255));
		return is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	};
	const std::size_t old_side = std::min(book->side, last);
	book->side = old_side;
	if (draw_arrow("book_I25", book->is_scroll ? 380.0f : 140.0f, book->side > 0) || (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && book->side > 0)) book->side -= count;
	else if (draw_arrow("book_I29", book->is_scroll ? 1172.0f : 1412.0f, book->side < last) || (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && book->side < last)) book->side += count;
	for (std::size_t i = 0; i < count && old_side + i < sides.size(); i++)
	{
		ImVec2 place = stage.at(places[i].start.x, places[i].start.y);
		if (old_side + i == 0)
		{
			ImVec2 title_place = place;
			draw_wrapped(list, *ui.title, title_size, title_place, width, title_ink_color, book->title);
			place.y += title_height;
		}
		list.AddText(ui.text, size, place, ink_color, sides[old_side + i].c_str());
		if (sides.size() > 1) draw_line(list, *ui.text, 24.0f * scale, stage.at(places[i].start.x + places[i].size.x / 2.0f, places[i].start.y + places[i].size.y + 22.0f), title_ink_color, std::to_string(old_side + i + 1), Alignment::Middle);
	}
	const ImVec2 corner = book->is_scroll ? ImVec2(1140.0f, 120.0f) : ImVec2(1448.0f, 168.0f);
	if (draw_close_button(list, stage.at(corner.x, corner.y), 16.0f * scale)) book.reset();
}

bool GameView::place_inventory_camera()
{
	// what the frame leaves open, on its stage
	constexpr ImVec2 hole(401.0f, 500.0f);
	const bool is_dragon = game->is_dragon(own_player);
	// the face counts while the hero is made
	const float distance = creation ? 2.0f : is_dragon ? 14.0f : 3.7f;
	constexpr float angle_of_view = 60.0f;
	const float middle_height = creation ? 1.4f : is_dragon ? 1.9f : 0.98f;
	// as FlyCamera makes the vertical one out of it
	const float slope = std::tan(glm::radians(angle_of_view) / 2.0f) * 0.75f;
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	if (screen.x <= 0.0f || screen.y <= 0.0f) return false;
	const ImVec2 middle = Stage(screen, Stage::wide_width).at(hole.x, hole.y);
	const glm::vec3 body = shown_position + glm::vec3(0.0f, 0.0f, middle_height);
	// from the front, or as near to that as something in the way allows
	float best_yaw = shown_yaw;
	float best_distance = 0.0f;
	for (const float turn : {0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 1.6f, -1.6f, 2.4f, -2.4f, 3.14f})
	{
		constexpr float radius = 0.2f;
		const float yaw = shown_yaw + turn;
		const glm::vec3 way(std::sin(yaw), std::cos(yaw), 0.0f);
		const float free_distance = game->get_collision()->cast_sphere(body, radius, way, distance).value_or(distance);
		if (free_distance <= best_distance + 0.05f) continue;
		best_distance = free_distance;
		best_yaw = yaw;
		if (free_distance >= distance) break;
	}
	const glm::vec3 way(std::sin(best_yaw), std::cos(best_yaw), 0.0f);
	camera.yaw = best_yaw + std::acos(-1.0f);
	camera.pitch = 0.0f;
	const glm::vec3 right(std::cos(camera.yaw), -std::sin(camera.yaw), 0.0f);
	const float half_height = distance * slope;
	const float side = (middle.x / screen.x * 2.0f - 1.0f) * half_height * screen.x / screen.y;
	const float up = (1.0f - middle.y / screen.y * 2.0f) * half_height;
	camera.position = body + way * distance - right * side - glm::vec3(0.0f, 0.0f, up);
	field_of_view = angle_of_view;
	return true;
}

void GameView::draw_container()
{
	constexpr ImVec2 corner(344.1f, 304.5f);
	const GameUi& ui = context.ui;
	const Stage stage(ImGui::GetIO().DisplaySize);
	const float scale = stage.scale;
	const std::vector<rpg::ItemStack>& contents = *game->get_open_container(own_player);
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	GameUi::draw(list, ui.find("chest_I8"), stage.at(corner.x, corner.y - 21.0f), scale);
	draw_line(list, *ui.title, 32.0f * scale, stage.at(corner.x + 455.0f, corner.y + 90.0f), title_color, "Contents", Alignment::Middle);
	const Selection selection = draw_items(list, container_view, contents, {.start = stage.at(corner.x + 126.0f, corner.y + 120.3f), .cell = {72.0f, 69.2f}, .columns = 9, .rows = 6, .has_lines = false}, scale, {});
	if (selection.clicked) input.command = {.kind = Kind::Take, .number = uint32_t(*selection.clicked), .slot = contents[*selection.clicked].prototype};
	if (draw_plate_button(list, std::format("Take all ({})", context.keys.get_name(KeyAction::TakeAll)), stage.at(corner.x + 340.0f, corner.y + 585.0f), scale)) input.command = {.kind = Kind::TakeAll, .number = 0, .slot = {}};
	if (draw_close_button(list, stage.at(corner.x + 790.0f, corner.y + 90.0f), 14.0f * scale)) input.command = {.kind = Kind::CloseContainer, .number = 0, .slot = {}};
	note_hover(selection.hovered ? std::format("container{}", *selection.hovered) : std::string());
	if (selection.hovered) draw_item_description(contents[*selection.hovered], {});
}

void GameView::draw_trade()
{
	const GameUi& ui = context.ui;
	const game::Game::Trade trade = *game->get_trade(own_player);
	const rpg::Hero& hero = game->get_hero(own_player);
	const Stage stage(ImGui::GetIO().DisplaySize, Stage::wide_width);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	list.AddRectFilled(stage.at(80.0f, 240.0f), stage.at(1520.0f, 1100.0f), back_color);
	GameUi::draw(list, ui.find("bt_chest_I46"), stage.at(-70.0f, 0.0f), scale);
	draw_line(list, *ui.title, 32.0f * scale, stage.at(800.0f, 24.0f), title_color, "Trade", Alignment::Middle);
	std::string hovered;
	const auto draw_side = [&](float x, const std::string& title, int gold, ItemList& view, const std::vector<rpg::ItemStack>& stacks, Kind kind)
	{
		const auto get_price = [&](const rpg::ItemStack& stack) { return kind == Kind::Buy ? game->get_buying_price(own_player, stack) : game->get_selling_price(stack); };
		const int purse = kind == Kind::Buy ? hero.gold : trade.gold;
		draw_line(list, *ui.text, 30.0f * scale, stage.at(x + 8.0f, 140.0f), bright_color, title, Alignment::Left, 420.0f * scale);
		draw_line(list, *ui.text, 30.0f * scale, stage.at(x + 600.0f, 140.0f), gold_color, std::format("{} gold", gold), Alignment::Right);
		draw_tabs(list, view, stage.at(x - 20.0f, 170.0f), scale);
		const Selection selection = draw_items(list, view, stacks, {.start = stage.at(x, 262.0f), .cell = {71.5f, 69.0f}, .columns = 9, .rows = 12}, scale, [&](const rpg::ItemStack& stack) { return get_price(stack) > 0 && get_price(stack) <= purse; });
		if (selection.clicked) input.command = {.kind = kind, .number = uint32_t(*selection.clicked), .slot = {}};
		if (!selection.hovered) return;
		hovered = std::format("{}{}", title, *selection.hovered);
		const int price = get_price(stacks[*selection.hovered]);
		const char* const action = kind == Kind::Buy ? "buy" : "sell";
		draw_item_description(stacks[*selection.hovered], price <= 0 ? std::string(kind == Kind::Buy ? "It isn't for sale." : "Nobody buys it.") : price > purse ? std::format("{} for {} gold, which is too much", kind == Kind::Buy ? "Sold" : "Bought", price) : std::format("Click to {} it for {} gold", action, price));
	};
	draw_side(99.0f, trade.title, trade.gold, trader_view, *trade.goods, Kind::Buy);
	draw_side(859.0f, "You", hero.gold, bag_view, hero.inventory.get_bag(), Kind::Sell);
	note_hover(std::move(hovered));
	if (is_mouse_in(stage.at(1518.0f, 36.0f), stage.at(1556.0f, 76.0f)) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) input.command = {.kind = Kind::CloseTrade, .number = 0, .slot = {}};
}

void GameView::draw_quests()
{
	constexpr float list_x = 90.0f;
	constexpr float list_width = 520.0f;
	constexpr float text_x = 670.0f;
	constexpr float top = 200.0f;
	constexpr float bottom = 1070.0f;
	constexpr float row_height = 46.0f;
	const GameUi& ui = context.ui;
	const Stage stage(ImGui::GetIO().DisplaySize, Stage::wide_width);
	const float scale = stage.scale;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	GameUi::draw(list, ui.find("questLog_I53"), stage.at(-100.0f, 0.0f), scale);
	draw_line(list, *ui.title, 38.0f * scale, stage.at(800.0f, 130.0f), title_color, "Quests", Alignment::Middle);
	std::vector<game::Game::QuestEntry> quests = game->get_quests();
	std::ranges::reverse(quests);
	const auto is_over = [](const game::Game::QuestEntry& entry) { return entry.status && entry.status->kind != world::Quest::Kind::Accepted && entry.status->kind != world::Quest::Kind::Completed; };
	// those that one can still do something about come first
	std::ranges::stable_partition(quests, [&](const game::Game::QuestEntry& entry) { return !is_over(entry); });
	if (quests.empty())
	{
		draw_line(list, *ui.text, 32.0f * scale, stage.at(800.0f, 600.0f), dark_color, "There are no quests yet.", Alignment::Middle);
		return;
	}
	const std::size_t row_count = std::size_t((bottom - top) / row_height);
	const std::size_t last_first = quests.size() > row_count ? quests.size() - row_count : 0;
	if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0.0f) first_quest = wheel < 0.0f ? first_quest + 1 : first_quest - std::min<std::size_t>(first_quest, 1);
	first_quest = std::min(first_quest, last_first);
	if (std::ranges::none_of(quests, [&](const game::Game::QuestEntry& entry) { return entry.quest->name == selected_quest; })) selected_quest = quests.front().quest->name;
	std::string hovered;
	for (std::size_t i = first_quest; i < std::min(first_quest + row_count, quests.size()); i++)
	{
		const game::Game::QuestEntry& entry = quests[i];
		const float y = top + row_height * float(i - first_quest);
		const ImVec2 start = stage.at(list_x, y);
		const ImVec2 end = stage.at(list_x + list_width, y + row_height);
		const bool is_selected = entry.quest->name == selected_quest;
		const bool is_hovered = is_mouse_in(start, end);
		if (is_selected) list.AddRectFilled(start, end, IM_COL32(250, 150, 70, 60), 4.0f * scale);
		else if (is_hovered) list.AddRectFilled(start, end, IM_COL32(250, 150, 70, 25), 4.0f * scale);
		// main quests have a mark, as in the original
		if (entry.quest->is_main) list.AddCircleFilled(stage.at(list_x + 14.0f, y + row_height / 2.0f), 6.0f * scale, is_over(entry) ? dark_color : gold_color);
		draw_line(list, *ui.text, text_size * scale, stage.at(list_x + 32.0f, y + row_height / 2.0f), is_over(entry) ? dark_color : is_selected ? bright_color : text_color, entry.quest->name, Alignment::Left, (list_width - 40.0f) * scale);
		if (is_hovered) hovered = entry.quest->name;
		if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			selected_quest = entry.quest->name;
			context.sounds.post("slotPressed");
		}
	}
	note_hover(std::move(hovered));
	list.AddLine(stage.at(640.0f, top), stage.at(640.0f, bottom), line_color, 2.0f * scale);
	const game::Game::QuestEntry& entry = *std::ranges::find_if(quests, [&](const game::Game::QuestEntry& other) { return other.quest->name == selected_quest; });
	const float width = (1500.0f - text_x) * scale;
	ImVec2 place = stage.at(text_x, top);
	draw_wrapped(list, *ui.title, 40.0f * scale, place, width, title_color, entry.quest->name);
	if (!entry.status) return;
	const char* const state = entry.status->kind == world::Quest::Kind::Accepted ? "Open" : entry.status->kind == world::Quest::Kind::Completed ? "Done, but not reported yet" : entry.status->kind == world::Quest::Kind::Closed ? "Closed" : "Failed";
	draw_wrapped(list, *ui.text, 26.0f * scale, place, width, dark_color, state);
	place.y += 14.0f * scale;
	draw_wrapped(list, *ui.text, 30.0f * scale, place, width, bright_color, entry.status->summary);
	place.y += 14.0f * scale;
	if (entry.status->description != entry.status->summary) draw_wrapped(list, *ui.text, 30.0f * scale, place, width, text_color, entry.status->description);
}

void GameView::draw_dialog()
{
	const game::DialogPlayer* const dialog = game->get_dialog();
	if (!dialog) return;
	constexpr float frame_height = 300.0f;
	constexpr float text_x = 330.0f;
	const GameUi& ui = context.ui;
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / Stage::height;
	const float top = screen.y - frame_height * scale;
	const world::Dialog::Line& line = dialog->get_line();
	const std::vector<std::size_t>& choices = dialog->get_choices();
	const std::optional<std::string> chooser = find_chooser();
	// there is only something to see
	if (choices.empty() && line.text.empty()) return;
	list.AddRectFilled(ImVec2(0.0f, top + 8.0f * scale), screen, back_color);
	const GameUi::Picture& middle = ui.find("dialog_IB");
	const GameUi::Picture& right = ui.find("dialog_I11");
	if (middle.id != 0) list.AddImage(ImTextureID(middle.id), ImVec2(300.0f * scale, top + 3.0f * scale), ImVec2(screen.x - 100.0f * scale, top + (3.0f + middle.height) * scale));
	GameUi::draw(list, right, ImVec2(screen.x - right.width * scale, top + 5.0f * scale), scale);
	GameUi::draw(list, ui.find("dialog_IE"), ImVec2(0.0f, top), scale);
	const float width = screen.x - (text_x + 70.0f) * scale;
	const ImVec2 start(text_x * scale, top + 46.0f * scale);
	const float bottom = screen.y - 14.0f * scale;
	draw_line(list, *ui.text, 27.0f * scale, ImVec2(146.0f * scale, top + 50.0f * scale), bright_color, choices.empty() ? line.speaker : chooser ? *chooser + " chooses" : "Player", Alignment::Middle, 205.0f * scale);
	// long ones become smaller until there is room for them
	const auto fit = [&](const auto& get_height)
	{
		float size = 33.0f * scale;
		while (size > 16.0f * scale && get_height(size) > bottom - start.y) size *= 0.94f;
		return size;
	};
	const auto measure = [&](float size, const std::string& text) { return ui.text->CalcTextSizeA(size, 100000.0f, width, text.c_str()).y; };
	if (choices.empty())
	{
		ImVec2 place = start;
		draw_wrapped(list, *ui.text, fit([&](float size) { return measure(size, line.text); }), place, width, bright_color, line.text);
		return;
	}
	const auto get_text = [&](std::size_t i)
	{
		const world::Dialog::Line& choice = dialog->get_dialog().lines[choices[i]];
		return std::format("{}. {}", i + 1, choice.reads_mind ? "[Read their mind]" : choice.text);
	};
	constexpr float gap = 0.3f;
	const float size = fit([&](float candidate)
	{
		float height = 0.0f;
		for (std::size_t i = 0; i < choices.size(); i++) height += measure(candidate, get_text(i)) + candidate * gap;
		return height;
	});
	ImVec2 place = start;
	for (std::size_t i = 0; i < choices.size(); i++)
	{
		const std::string text = get_text(i);
		const ImVec2 end(place.x + width, place.y + measure(size, text) + size * gap);
		const bool is_hovered = !chooser && is_mouse_in(place, end);
		if (is_hovered) list.AddRectFilled(ImVec2(place.x - 10.0f * scale, place.y), end, IM_COL32(250, 150, 70, 45), 4.0f * scale);
		if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) input.choice = uint32_t(i);
		draw_wrapped(list, *ui.text, size, place, width, is_hovered ? bright_color : chooser ? dark_color : text_color, text);
		place.y += size * gap;
	}
}

void GameView::draw_message()
{
	const std::optional<game::Message>& message = game->get_message(own_player);
	if (!message || !message->reward) chosen_rewards.clear();
	if (!message) return;
	if (message->reward) return draw_reward(*message->reward);
	// the frame, and what is free in it
	constexpr float enlargement = 1.75f;
	constexpr ImVec2 inner_start(44.0f, 106.0f);
	constexpr ImVec2 inner_end(442.0f, 248.0f);
	const GameUi& ui = context.ui;
	const GameUi::Picture& frame = ui.find("animatedWait_I19");
	const Stage stage(ImGui::GetIO().DisplaySize);
	const float scale = stage.scale;
	const float size = scale * enlargement;
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const ImVec2 corner = stage.at((Stage::width - frame.width * enlargement) / 2.0f, 260.0f);
	GameUi::draw(list, frame, corner, size);
	const ImVec2 start(corner.x + inner_start.x * size, corner.y + inner_start.y * size);
	const ImVec2 end(corner.x + inner_end.x * size, corner.y + inner_end.y * size);
	float font_size = 32.0f * scale;
	while (font_size > 14.0f * scale && ui.text->CalcTextSizeA(font_size, 100000.0f, end.x - start.x, message->text.c_str()).y > end.y - start.y) font_size *= 0.94f;
	ImVec2 place = start;
	draw_wrapped(list, *ui.text, font_size, place, end.x - start.x, bright_color, message->text);
	// two next to each other below, or all of them one below the other
	const GameUi::Picture& plate = ui.find("animatedWait_I1C");
	const float below = corner.y + (frame.height + 4.0f) * size;
	const std::optional<std::string> chooser = find_chooser();
	if (chooser) return draw_line(list, *ui.title, 30.0f * scale, ImVec2(stage.at(800.0f, 0.0f).x, below + 24.0f * scale), text_color, *chooser + " chooses", Alignment::Middle);
	const std::size_t count = message->buttons.size();
	const float plate_scale = scale * (count > 2 ? 2.2f : 1.15f);
	for (std::size_t i = 0; i < count; i++)
	{
		const float width = plate.width * plate_scale;
		const float x = count > 2 ? stage.at(800.0f, 0.0f).x - width / 2.0f : stage.at(800.0f, 0.0f).x + (float(i) - float(count) / 2.0f) * (width + 16.0f * scale) + 8.0f * scale;
		const float height = plate.height * (count > 2 ? 1.0f : 1.15f) * scale;
		const ImVec2 button_start(x, count > 2 ? below + float(i) * (height + 6.0f * scale) : below);
		const ImVec2 button_end(x + width, button_start.y + height);
		const bool is_hovered = is_mouse_in(button_start, button_end);
		if (plate.id != 0) list.AddImage(ImTextureID(plate.id), button_start, button_end, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), is_hovered ? IM_COL32_WHITE : IM_COL32(195, 195, 195, 255));
		draw_line(list, *ui.title, 28.0f * scale, ImVec2((button_start.x + button_end.x) / 2.0f, (button_start.y + button_end.y) / 2.0f), is_hovered ? bright_color : text_color, std::format("{}. {}", i + 1, message->buttons[i]), Alignment::Middle, width * 0.88f);
		if (!is_hovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) continue;
		input.choice = uint32_t(i);
		context.sounds.post("buttonPressed");
	}
}

void GameView::draw_reward(const game::Reward& reward)
{
	constexpr float enlargement = 1.25f;
	constexpr ImVec2 frame_size(640.0f, 748.0f);
	// both grids have three rows of three
	constexpr std::size_t columns = 3;
	constexpr std::size_t max_shown = columns * columns;
	constexpr ImVec2 cell(73.3f, 68.6f);
	constexpr ImVec2 offered_start(208.0f, 194.0f);
	constexpr ImVec2 chosen_start(208.0f, 477.0f);
	const GameUi& ui = context.ui;
	const Stage stage(ImGui::GetIO().DisplaySize);
	const float scale = stage.scale * enlargement;
	const ImVec2 corner = stage.at((Stage::width - frame_size.x * enlargement) / 2.0f, 110.0f);
	const auto place = [&](float x, float y) { return ImVec2(corner.x + x * scale, corner.y + y * scale); };
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const bool has_choices = !reward.choices.empty();
	std::erase_if(chosen_rewards, [&](uint32_t number) { return number >= reward.choices.size(); });
	list.AddRectFilled(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 90));
	GameUi::draw(list, ui.find("questReward_IA"), corner, scale);
	std::string hovered;
	const rpg::ItemStack* described = nullptr;
	std::string note;
	// returns whether it was clicked
	const auto draw_cell = [&](ImVec2 grid, std::size_t index, const std::vector<rpg::ItemStack>& stacks, int experience, const std::string& id, bool can_click)
	{
		const ImVec2 start = place(grid.x + cell.x * float(index % columns), grid.y + cell.y * float(index / columns));
		const ImVec2 end(start.x + cell.x * scale, start.y + cell.y * scale);
		const float size = 60.0f * scale;
		const bool is_hovered = is_mouse_in(start, end);
		list.AddRectFilled(start, end, is_hovered ? IM_COL32(95, 78, 45, 150) : IM_COL32(0, 0, 0, 110));
		if (!stacks.empty()) draw_stack(list, stacks.front(), ImVec2((start.x + end.x - size) / 2.0f, (start.y + end.y - size) / 2.0f), size, true);
		else
		{
			draw_line(list, *ui.title, 24.0f * scale, ImVec2((start.x + end.x) / 2.0f, start.y + 26.0f * scale), title_color, std::format("+{}", experience), Alignment::Middle, cell.x * 0.9f * scale);
			draw_line(list, *ui.text, 15.0f * scale, ImVec2((start.x + end.x) / 2.0f, start.y + 47.0f * scale), text_color, "experience", Alignment::Middle, cell.x * 0.9f * scale);
		}
		if (!is_hovered) return false;
		hovered = id;
		if (!stacks.empty()) described = &stacks.front();
		// what else comes with it
		note.clear();
		for (std::size_t i = 1; i < stacks.size(); i++) note += (i == 1 ? "With " : ", ") + game->get_title(stacks[i]);
		return can_click && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	};
	for (const ImVec2 grid : {offered_start, chosen_start}) list.AddRectFilled(place(grid.x, grid.y), place(grid.x + cell.x * float(columns), grid.y + cell.y * float(columns)), IM_COL32(16, 15, 17, 235));
	std::optional<uint32_t> clicked;
	for (uint32_t i = 0, index = 0; i < reward.choices.size() && index < max_shown; i++)
	{
		if (std::ranges::contains(chosen_rewards, i)) continue;
		if (draw_cell(offered_start, index++, reward.choices[i].stacks, reward.choices[i].experience, std::format("offered{}", i), true)) clicked = i;
	}
	std::size_t index = 0;
	for (const rpg::ItemStack& gift : reward.gifts)
	{
		if (index >= max_shown) break;
		draw_cell(chosen_start, index, {gift}, 0, std::format("gift{}", index), false);
		// the copy is gone
		if (described && hovered == std::format("gift{}", index)) described = &gift;
		index++;
	}
	for (const uint32_t i : chosen_rewards)
	{
		if (index >= max_shown) break;
		if (draw_cell(chosen_start, index++, reward.choices[i].stacks, reward.choices[i].experience, std::format("chosen{}", i), true)) clicked = i;
	}
	for (const ImVec2 grid : {offered_start, chosen_start}) GameUi::draw(list, ui.find("questReward_IF"), place(grid.x - 41.0f, grid.y - 13.0f), scale);
	GameUi::draw(list, ui.find("questReward_I12"), corner, scale);

	const float middle = frame_size.x / 2.0f;
	draw_line(list, *ui.title, 27.0f * scale, place(middle, 78.0f), title_color, reward.quest.empty() ? "Your reward" : reward.quest, Alignment::Middle, 370.0f * scale);
	std::string values = reward.experience > 0 ? std::format("{} experience", reward.experience) : std::string();
	if (reward.gold > 0) values += std::format("{}{} gold", values.empty() ? "" : ", ", reward.gold);
	if (!values.empty()) draw_line(list, *ui.text, 22.0f * scale, place(middle, has_choices ? 139.0f : 152.0f), gold_color, "You get " + values, Alignment::Middle, 380.0f * scale);
	const std::string offer = std::format("You may also choose {} of these:", reward.left);
	if (has_choices) draw_line(list, *ui.text, 21.0f * scale, place(middle, values.empty() ? 152.0f : 166.0f), bright_color, offer, Alignment::Middle, 380.0f * scale);
	else draw_line(list, *ui.text, 21.0f * scale, place(middle, 295.0f), dark_color, "There is nothing to choose.", Alignment::Middle, 200.0f * scale);
	const bool is_complete = int(chosen_rewards.size()) == reward.left;
	draw_line(list, *ui.text, 21.0f * scale, place(middle, 443.0f), bright_color, has_choices ? std::format("Yours: {} of {} chosen", chosen_rewards.size(), reward.left) : "Yours", Alignment::Middle, 380.0f * scale);

	if (clicked)
	{
		if (std::erase(chosen_rewards, *clicked) == 0)
		{
			// a full hand changes the last one
			if (int(chosen_rewards.size()) >= reward.left) chosen_rewards.pop_back();
			chosen_rewards.push_back(*clicked);
		}
		context.sounds.post("slotPressed");
	}
	const GameUi::Picture& plate = ui.find("animatedWait_I1C");
	// one in the middle, or two next to each other
	const auto draw_button = [&](float shift, const char* text, bool is_possible)
	{
		const ImVec2 start = place(middle + shift * (plate.width + 6.0f) - plate.width / 2.0f, 700.0f);
		const ImVec2 end(start.x + plate.width * scale, start.y + plate.height * scale);
		const bool is_hovered = is_possible && is_mouse_in(start, end);
		GameUi::draw(list, plate, start, scale, is_hovered ? IM_COL32_WHITE : is_possible ? IM_COL32(200, 200, 200, 255) : IM_COL32(95, 95, 95, 255));
		draw_line(list, *ui.title, 22.0f * scale, ImVec2((start.x + end.x) / 2.0f, (start.y + end.y) / 2.0f), is_hovered ? bright_color : is_possible ? text_color : dark_color, text, Alignment::Middle);
		if (is_hovered) hovered = text;
		return is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	};
	if (draw_button(has_choices ? -0.5f : 0.0f, "Accept", is_complete))
	{
		if (has_choices)
		{
			uint32_t bits = 0;
			for (const uint32_t number : chosen_rewards) bits |= 1u << number;
			input.command = {.kind = Kind::TakeRewards, .number = bits, .slot = {}};
		}
		else input.choice = 0;
		context.sounds.post("buttonPressed");
	}
	if (has_choices && draw_button(0.5f, "Reset", !chosen_rewards.empty()))
	{
		chosen_rewards.clear();
		context.sounds.post("buttonPressed");
	}
	note_hover(std::move(hovered));
	if (described) draw_item_description(*described, note);
}

void GameView::draw_hero_bars()
{
	constexpr ImU32 health_color = IM_COL32(185, 30, 25, 255);
	constexpr ImU32 mana_color = IM_COL32(40, 80, 200, 255);
	const GameUi& ui = context.ui;
	const rpg::Hero& hero = game->get_hero(own_player);
	ImDrawList& list = *ImGui::GetBackgroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float scale = screen.y / Stage::height;
	const GameUi::Picture& frame = ui.find("hud_I3C");
	const ImVec2 corner((screen.x - frame.width * scale) / 2.0f, screen.y - 141.0f * scale);
	// they are behind the holes of the frame
	const auto draw_bar = [&](float x, float y, float width, float height, float part, ImU32 color, const std::string& text)
	{
		const ImVec2 start(corner.x + x * scale, corner.y + y * scale);
		const ImVec2 end(start.x + width * scale, start.y + height * scale);
		list.AddRectFilled(start, end, IM_COL32(12, 12, 14, 255));
		list.AddRectFilled(start, ImVec2(start.x + (end.x - start.x) * std::clamp(part, 0.0f, 1.0f), end.y), color);
		if (!text.empty()) draw_line(list, *ui.title, 19.0f * scale, ImVec2((start.x + end.x) / 2.0f, (start.y + end.y) / 2.0f), bright_color, text, Alignment::Middle);
	};
	const int max_health = rpg::get_max_health(hero);
	const int max_mana = rpg::get_max_mana(hero);
	const float level_start = float(rpg::get_needed_experience(hero.level));
	draw_bar(140.0f, 2.0f, 358.0f, 14.0f, (float(hero.experience) - level_start) / std::max(float(rpg::get_needed_experience(hero.level + 1)) - level_start, 1.0f), IM_COL32(200, 150, 50, 255), {});
	draw_bar(50.0f, 25.0f, 236.0f, 28.0f, hero.health / float(max_health), health_color, std::format("{} / {}", int(std::ceil(hero.health)), max_health));
	draw_bar(355.0f, 25.0f, 236.0f, 28.0f, hero.mana / float(max_mana), mana_color, std::format("{} / {}", int(hero.mana), max_mana));
	GameUi::draw(list, frame, corner, scale);
	// how many things there are that help
	const auto count = [&](bool (*restores)(const world::ItemPrototype&))
	{
		int sum = 0;
		for (const rpg::ItemStack& stack : hero.inventory.get_bag())
		{
			const world::ItemPrototype* const prototype = game->get_item_data().find(stack.prototype);
			if (prototype && restores(*prototype)) sum += stack.amount;
		}
		return sum;
	};
	const float y = corner.y + 40.0f * scale;
	if (const int amount = count(rpg::restores_health); amount > 0) draw_line(list, *ui.text, 25.0f * scale, ImVec2(corner.x - 8.0f * scale, y), text_color, std::format("{}: {}", context.keys.get_name(KeyAction::Health), amount), Alignment::Right);
	if (const int amount = count(rpg::restores_mana); amount > 0) draw_line(list, *ui.text, 25.0f * scale, ImVec2(corner.x + (frame.width + 8.0f) * scale, y), text_color, std::format("{}: {}", context.keys.get_name(KeyAction::Mana), amount));
	// what works at the moment
	std::string names;
	std::string_view last_source;
	for (const rpg::ActiveEffect& effect : hero.effects)
	{
		// a skill may have several
		if (!effect.source.empty() && effect.source == last_source) continue;
		last_source = effect.source;
		names += std::format("{}{} {:.0f} s", names.empty() ? "" : ", ", !effect.source.empty() ? effect.source : effect.type == "mmr" ? "armor" : effect.type, std::ceil(effect.seconds));
	}
	draw_line(list, *ui.text, 25.0f * scale, ImVec2(screen.x / 2.0f, corner.y - 18.0f * scale), text_color, names, Alignment::Middle);
}
} // namespace app
