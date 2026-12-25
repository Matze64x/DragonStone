#include "app/game_ui.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <spdlog/spdlog.h>

#include "formats/dds.hpp"
#include "formats/gfx_font.hpp"

namespace app
{
namespace
{
const std::string directory = "GUI/Win32/";

// of the windows in the game
constexpr std::array window_pictures{"questReward_IA", "questReward_IF", "questReward_I12", "bt_necromancer_I29", "bt_necromancer_I2B", "hudSlotsPopup_I6", "hudSlotsPopup_ID", "hudSlotsPopup_I11", "hudSlotsPopup_I19", "hudSlotsPopup_I1E", "hudSlotsPopup_I21", "equipment_I7", "equipment_I9", "equipment_IB", "equipment_ID", "equipment_IF", "equipment_I11", "equipment_I13", "equipment_I15", "equipment_I17", "equipment_I19", "equipment_I1B", "equipment_I1D", "equipment_I2A", "equipment_I2D", "equipment_I4D", "inventory_I16", "inventory_I22", "inventory_I44",
	"bt_chest_I2A", "bt_chest_I2F", "bt_chest_I31", "bt_chest_I33", "bt_chest_I35", "bt_chest_I37", "bt_chest_I46", "chest_I8", "battleTower_main_IC", "animatedWait_I19", "animatedWait_I1C", "tooltip_IE", "tooltip_I13", "questLog_I53", "dialog_IB", "dialog_IE", "dialog_I11", "hud_I3C", "hud_I47", "hud_I4A", "hud_I4C", "book_IE", "book_I25", "book_I29", "scroll_I3", "menuOverview_ID", "characterCreation_I75", "mainMap_I33", "bt_disenchant_I1C", "bt_alchemistGarden_I5"};

GameUi::Picture load_picture(const formats::GameFiles& files, render::Renderer& renderer, const std::string& name)
{
	const formats::GameFiles::Entry* const entry = files.find(directory + name + ".dds");
	try
	{
		if (!entry) throw std::runtime_error("The game has no such picture");
		model::Texture texture{.name = name, .pixels = std::make_shared<const formats::NifPixels>(formats::read_dds(files.read(*entry))), .repeats_u = false, .repeats_v = false};
		const formats::NifPixels::Level& level = texture.pixels->levels[0];
		return {.id = renderer.add_picture(texture), .width = float(level.width), .height = float(level.height)};
	}
	catch (const std::exception& e)
	{
		spdlog::warn("{}: {}", name, e.what());
		return {};
	}
}

std::vector<formats::GfxFont> load_fonts(const formats::GameFiles& files)
{
	const formats::GameFiles::Entry* const entry = files.find(directory + "fonts_en.gfx");
	try
	{
		if (entry) return formats::read_gfx_fonts(files.read(*entry));
		spdlog::warn("The game has no fonts");
	}
	catch (const std::exception& e)
	{
		spdlog::warn("The fonts: {}", e.what());
	}
	return {};
}

// the one with this name that has the most letters
ImFont* add_font(render::Renderer& renderer, const std::vector<formats::GfxFont>& fonts, std::string_view name, bool is_bold, float size)
{
	const formats::GfxFont* best = nullptr;
	for (const formats::GfxFont& font : fonts)
	{
		if (font.name.starts_with(name) && font.is_bold == is_bold && (!best || font.glyphs.size() > best->glyphs.size())) best = &font;
	}
	return best ? renderer.add_font(formats::write_truetype(*best), size) : ImGui::GetIO().Fonts->AddFontDefault();
}
} // namespace

GameUi GameUi::load(const formats::GameFiles& files, render::Renderer& renderer)
{
	// they are drawn in all sizes, but smaller ones look better
	constexpr float text_size = 34.0f;
	constexpr float title_size = 52.0f;
	GameUi ui;
	const std::vector<formats::GfxFont> fonts = load_fonts(files);
	ui.text = add_font(renderer, fonts, "High Tower", false, text_size);
	ui.title = add_font(renderer, fonts, "Goudy", true, title_size);
	ui.backdrop = load_picture(files, renderer, "mainMenu_IA");
	ui.strip = load_picture(files, renderer, "mainMenu_ID");
	ui.logo = load_picture(files, renderer, "mainMenu_I1E");
	ui.corners = load_picture(files, renderer, "mainMenu_I11");
	ui.crest = load_picture(files, renderer, "mainMenu_I16");
	ui.pillar = load_picture(files, renderer, "mainMenu_I19");
	ui.pillar_edge = load_picture(files, renderer, "mainMenu_I1B");
	ui.button = load_picture(files, renderer, "controlMapping_I3");
	ui.loading_frame = load_picture(files, renderer, "loadingScreen_I9");
	ui.skill_frame = load_picture(files, renderer, "skillTree_I3");
	ui.skill_bar = load_picture(files, renderer, "hudSlots_I1");
	for (const char* const name : window_pictures) ui.pictures.emplace(name, load_picture(files, renderer, name));
	return ui;
}

const GameUi::Picture& GameUi::find(const std::string& name) const
{
	static const Picture none;
	const auto picture = pictures.find(name);
	return picture == pictures.end() ? none : picture->second;
}

void GameUi::draw(ImDrawList& list, const Picture& picture, ImVec2 start, float scale, ImU32 color, bool is_mirrored)
{
	if (picture.id == 0) return;
	const float left = is_mirrored ? 1.0f : 0.0f;
	list.AddImage(ImTextureID(picture.id), start, ImVec2(start.x + picture.width * scale, start.y + picture.height * scale), ImVec2(left, 0.0f), ImVec2(1.0f - left, 1.0f), color);
}
} // namespace app
