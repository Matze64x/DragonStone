#include "app/cheat_window.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>

#include "formats/text.hpp"
#include "world/level.hpp"

namespace app
{
namespace
{
constexpr float list_height = 11.0f;

struct Region
{
	std::string_view name;
	const char* title;
};

// in the order of the story; the others come after them
constexpr std::array<Region, 15> regions{{{"004_Tutorial", "Farglow (tutorial)"}, {"BrokenValley_2", "Broken Valley"}, {"Banditcamp", "Bandit camp"}, {"MaxosTemple", "Maxos' Temple"}, {"001_BattleTower_Beach", "Sentinel Island"}, {"001_BattleTower_Beach_2", "Sentinel Island, later"}, {"DZ1", "Orobas Fjords"}, {"006_BrokenValley_3", "Broken Valley, burnt"}, {"RiverTown_FF", "River Town fortress"},
	{"Damians_Fortress_1", "Flying fortress of Stone"}, {"Damians_Fortress_2", "Flying fortress of Raze"}, {"Damians_Fortress_3", "Flying fortress of Keara"}, {"003_Aleroth_City", "Aleroth"}, {"Exp_AlerothCity", "Aleroth"}, {"Exp_DamianFortress", "Damian's fortress"}}};

bool matches(std::string_view text, const std::array<char, 64>& filter)
{
	return formats::to_lower(text).contains(formats::to_lower(filter.data()));
}

// a list with a field to search in it
void draw_filter(const char* name, std::array<char, 64>& filter)
{
	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint(name, "Search", filter.data(), filter.size());
}
} // namespace

CheatWindow::MouseGuard::MouseGuard(bool is_active) : position(ImGui::GetIO().MousePos)
{
	constexpr float nowhere = -std::numeric_limits<float>::max();
	if (is_active) ImGui::GetIO().MousePos = ImVec2(nowhere, nowhere);
}

CheatWindow::MouseGuard CheatWindow::guard_mouse() const
{
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	return MouseGuard(opened && mouse.x >= corner.x && mouse.y >= corner.y && mouse.x < end.x && mouse.y < end.y);
}

void CheatWindow::find_levels()
{
	if (!levels.empty()) return;
	const auto get_rank = [](const std::string& directory) { return std::ranges::find(regions, std::string_view(world::split_level(directory).region), &Region::name) - regions.begin(); };
	std::vector<std::string> directories = world::find_levels(files);
	std::ranges::sort(directories, {}, [&](const std::string& directory) { return std::tuple(world::get_episode(directory), world::split_level(directory).part != "Main", get_rank(directory), directory); });
	for (const std::string& directory : directories)
	{
		const world::LevelName name = world::split_level(directory);
		const auto region = std::ranges::find(regions, std::string_view(name.region), &Region::name);
		const std::string title = region == regions.end() ? name.region : std::string(region->title);
		levels.push_back({.directory = directory, .title = name.part == "Main" ? title : title + " / " + name.part, .episode = world::get_episode(directory)});
	}
	for (const world::Episode episode : {world::Episode::EgoDraconis, world::Episode::FlamesOfVengeance}) triggers.emplace(episode, world::load_triggers(files, episode));
}

void CheatWindow::draw_travel(const game::Game* game, Requests& requests)
{
	if (levels.empty()) return;
	draw_filter("##levels", level_filter);
	const float line = ImGui::GetTextLineHeightWithSpacing();
	if (ImGui::BeginListBox("##level", ImVec2(-1.0f, line * list_height)))
	{
		std::optional<world::Episode> last;
		for (std::size_t i = 0; i < levels.size(); i++)
		{
			if (!matches(levels[i].title, level_filter) && !matches(levels[i].directory, level_filter)) continue;
			if (last != levels[i].episode) ImGui::SeparatorText(levels[i].episode == world::Episode::EgoDraconis ? "Divinity II" : "Flames of Vengeance");
			last = levels[i].episode;
			ImGui::PushID(int(i));
			if (ImGui::Selectable(levels[i].title.c_str(), i == level))
			{
				level = i;
				place.clear();
			}
			ImGui::PopID();
		}
		ImGui::EndListBox();
	}
	const Level& chosen = levels[level];
	const std::string directory = formats::to_lower(chosen.directory);
	const std::unordered_map<std::string, world::Point>& points = triggers.at(chosen.episode).points;
	// those in this level, in a fixed order
	std::map<std::string, const world::Point*> places;
	const world::Point* usual = nullptr;
	for (const auto& [name, point] : points)
	{
		if (formats::to_lower(point.level_directory) == directory) places.emplace(name, &point);
	}
	for (const auto& [name, point] : places)
	{
		if (!usual || (point->is_beginning && !usual->is_beginning)) usual = point;
	}
	ImGui::Text("Where in %s:", chosen.title.c_str());
	draw_filter("##places", place_filter);
	bool goes = false;
	if (ImGui::BeginListBox("##place", ImVec2(-1.0f, line * list_height * 0.7f)))
	{
		if (ImGui::Selectable("The usual place", place.empty(), ImGuiSelectableFlags_AllowDoubleClick))
		{
			place.clear();
			goes = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
		}
		for (const auto& [name, point] : places)
		{
			if (!matches(name, place_filter)) continue;
			if (!ImGui::Selectable(name.c_str(), name == place, ImGuiSelectableFlags_AllowDoubleClick)) continue;
			place = name;
			goes = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
		}
		ImGui::EndListBox();
	}
	goes = ImGui::Button(game ? "Go there" : "Begin a new game there") || goes;
	if (goes)
	{
		const auto found = places.find(place);
		const world::Point* const point = found == places.end() ? usual : found->second;
		game::LevelRequest request{.level_directory = chosen.directory};
		if (point) request = {.level_directory = chosen.directory, .position = point->position, .yaw = std::atan2(point->direction.x, point->direction.y)};
		requests.travel = Travel{.episode = chosen.episode, .place = std::move(request)};
	}
	if (game) ImGui::TextWrapped("Your hero comes along. What the story would have done before isn't done.");
}

void CheatWindow::draw_hero(game::Game& game)
{
	const rpg::Hero& hero = game.get_hero(0);
	if (hero_level == 0) hero_level = hero.level;
	ImGui::Text("Level %d, %d stat points, %d skill points, %d gold", hero.level, hero.stat_points, hero.skill_points, hero.gold);
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
	ImGui::SliderInt("##hero level", &hero_level, 1, rpg::max_level, "%d", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SameLine();
	if (ImGui::Button("Set the level")) game.set_hero_level(hero_level);
	if (ImGui::Button("Equipment for this level")) game.equip_hero();
	ImGui::SameLine();
	if (ImGui::Button("All skills")) game.teach_all_skills();
	if (ImGui::Button("+10 stat points")) game.add_to_hero(10, 0, 0);
	ImGui::SameLine();
	if (ImGui::Button("+10 skill points")) game.add_to_hero(0, 10, 0);
	ImGui::SameLine();
	if (ImGui::Button("+10000 gold")) game.add_to_hero(0, 0, 10000);
	if (ImGui::Button("Heal")) game.heal_hero();
	ImGui::SeparatorText("While playing");
	game::Cheats& cheats = game.get_cheats();
	ImGui::Checkbox("Nothing hurts me", &cheats.is_invulnerable);
	ImGui::Checkbox("Skills are free and always ready", &cheats.has_free_skills);
	ImGui::Checkbox("Every blow kills", &cheats.kills_at_once);
}

void CheatWindow::draw_items(game::Game& game)
{
	constexpr std::size_t max_count = 300;
	draw_filter("##items", item_filter);
	const std::unordered_map<std::string, world::ItemPrototype>& prototypes = game.get_item_data().prototypes;
	std::vector<std::pair<std::string, std::string>> found;
	for (const auto& [name, prototype] : prototypes)
	{
		if (prototype.can_pick_up && !prototype.title.empty() && (matches(prototype.title, item_filter) || matches(name, item_filter))) found.emplace_back(prototype.title, name);
	}
	std::ranges::sort(found);
	bool gives = false;
	if (ImGui::BeginListBox("##item", ImVec2(-1.0f, ImGui::GetTextLineHeightWithSpacing() * list_height * 1.5f)))
	{
		for (const auto& [title, name] : std::span(found).first(std::min(found.size(), max_count)))
		{
			const std::string text = std::format("{}  (level {})##{}", title, prototypes.at(name).min_level, name);
			if (!ImGui::Selectable(text.c_str(), name == item, ImGuiSelectableFlags_AllowDoubleClick)) continue;
			item = name;
			gives = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
		}
		ImGui::EndListBox();
	}
	if (found.size() > max_count) ImGui::Text("The first %d of %d", int(max_count), int(found.size()));
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
	ImGui::InputInt("##amount", &item_amount);
	item_amount = std::clamp(item_amount, 1, 1000);
	ImGui::SameLine();
	ImGui::BeginDisabled(!prototypes.contains(item));
	gives = ImGui::Button("Give") || gives;
	ImGui::EndDisabled();
	if (gives && prototypes.contains(item)) game.give(item, item_amount);
}

void CheatWindow::draw_story(game::Game& game)
{
	if (command_episode != game.get_episode()) commands = game.list_story_commands();
	command_episode = game.get_episode();
	ImGui::TextWrapped("What the makers of the original could type to get to a scene. Most only work in the right level, and some leave the story in a mess: save before.");
	draw_filter("##commands", command_filter);
	bool sends = false;
	if (ImGui::BeginListBox("##command", ImVec2(-1.0f, ImGui::GetTextLineHeightWithSpacing() * list_height * 1.5f)))
	{
		for (const std::string& name : commands)
		{
			if (!matches(name, command_filter)) continue;
			// some only differ in the case, which ImGui doesn't mind
			if (!ImGui::Selectable(name.c_str(), name == command, ImGuiSelectableFlags_AllowDoubleClick)) continue;
			command = name;
			sends = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
		}
		ImGui::EndListBox();
	}
	ImGui::BeginDisabled(command.empty());
	sends = ImGui::Button("Do it") || sends;
	ImGui::EndDisabled();
	if (sends) game.send_story_command(command);
}

void CheatWindow::draw_world(game::Game& game, std::span<const std::string> lightings, std::size_t current_lighting, Requests& requests)
{
	game::Cheats& cheats = game.get_cheats();
	ImGui::Checkbox("Fly through everything", &cheats.is_flying);
	ImGui::Checkbox("Become a dragon anywhere", &cheats.is_dragon_allowed);
	ImGui::Checkbox("Show spells and explosions as in the original", &has_original_effects);
	ImGui::TextWrapped("Forwards goes where you look. Walking (instead of running) is slow.");
	if (ImGui::Button("Kill all enemies within 40 m")) game.kill_enemies(40.0f);
	if (ImGui::Button("Show all places on the map")) game.show_all_markers();
	using Workshop = game::Game::Workshop;
	for (const auto& [name, kind] : {std::pair("Training", Workshop::Kind::Training), std::pair("Alchemy", Workshop::Kind::Alchemy), std::pair("Enchanting", Workshop::Kind::Enchanting), std::pair("Necromancy", Workshop::Kind::Necromancy)})
	{
		if (ImGui::Button(name)) game.open_workshop(kind);
		ImGui::SameLine();
	}
	ImGui::NewLine();
	if (ImGui::Button("Get all recipes, ingredients and charms")) game.give_ingredients();
	ImGui::SameLine();
	if (ImGui::Button("Get a creature")) game.give_creature();
	const sim::Simulation* const simulation = game.get_simulation();
	if (!simulation) return;
	const sim::PlayerState& state = simulation->get_player(0);
	ImGui::SeparatorText("Position");
	ImGui::Text("At %.1f, %.1f, %.1f", double(state.position.x), double(state.position.y), double(state.position.z));
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
	ImGui::InputFloat3("##coordinates", coordinates.data(), "%.1f");
	ImGui::SameLine();
	if (ImGui::Button("Go") && std::ranges::all_of(coordinates, [](float value) { return std::isfinite(value); })) game.get_simulation()->move_player(0, {coordinates[0], coordinates[1], coordinates[2]}, state.yaw);
	ImGui::SameLine();
	if (ImGui::Button("Take these")) coordinates = {state.position.x, state.position.y, state.position.z};
	if (lightings.empty()) return;
	ImGui::SeparatorText("Light");
	for (std::size_t i = 0; i < lightings.size(); i++)
	{
		if (ImGui::RadioButton(lightings[i].c_str(), i == current_lighting)) requests.lighting = i;
	}
}

CheatWindow::Requests CheatWindow::draw(const GameUi& ui, const std::string& key, game::Game* game, std::span<const std::string> lightings, std::size_t current_lighting)
{
	Requests requests;
	if (!opened) return requests;
	find_levels();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	const float font_size = std::max(screen.y / 48.0f, 14.0f);
	const ImVec2 size(std::min(font_size * 30.0f, screen.x * 0.9f), screen.y * 0.82f);
	ImGui::SetNextWindowPos(ImVec2(screen.x * 0.02f, screen.y * 0.03f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(size, ImGuiCond_FirstUseEver);
	const std::string title = std::format("Cheats ({} closes this)###cheats", key);
	if (ImGui::Begin(title.c_str(), &opened, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse))
	{
		ImGui::SetWindowFontScale(font_size / ui.text->FontSize);
		if (ImGui::BeginTabBar("tabs"))
		{
			if (ImGui::BeginTabItem("Levels"))
			{
				draw_travel(game, requests);
				ImGui::EndTabItem();
			}
			// there is nobody before the first level
			if (game && game->get_simulation())
			{
				if (ImGui::BeginTabItem("Hero"))
				{
					draw_hero(*game);
					ImGui::EndTabItem();
				}
				if (ImGui::BeginTabItem("Items"))
				{
					draw_items(*game);
					ImGui::EndTabItem();
				}
				if (ImGui::BeginTabItem("World"))
				{
					draw_world(*game, lightings, current_lighting, requests);
					ImGui::EndTabItem();
				}
				if (ImGui::BeginTabItem("Story"))
				{
					draw_story(*game);
					ImGui::EndTabItem();
				}
			}
			ImGui::EndTabBar();
		}
		if (game) ImGui::TextWrapped("Games with cheats aren't saved automatically.");
	}
	corner = ImGui::GetWindowPos();
	end = ImVec2(corner.x + ImGui::GetWindowWidth(), corner.y + ImGui::GetWindowHeight());
	ImGui::End();
	return requests;
}
} // namespace app
