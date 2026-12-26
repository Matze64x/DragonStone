#include "app/join_view.hpp"

#include <format>
#include <random>
#include <stdexcept>
#include <utility>

#include <imgui.h>
#include <spdlog/spdlog.h>

#include "app/product.hpp"
#include "app/stage.hpp"
#include "game/save_version.hpp"
#include "game/visitors.hpp"

namespace app
{
net::Rules make_rules(const formats::GameFiles& files)
{
	// FNV-1a of what is in the archives; reading everything would take minutes
	uint64_t hash = 14695981039346656037ull;
	const auto add = [&](uint64_t value) { hash = (hash ^ value) * 1099511628211ull; };
	for (const formats::GameFiles::Entry& entry : files.get_entries())
	{
		for (const char letter : entry.name) add(uint8_t(letter));
		add(entry.stored_byte_size);
		add(entry.unpacked_byte_size);
	}
	return {.version = std::format("{}/{}", product_version, game::save_version), .files = hash};
}

JoinView::JoinView(const formats::GameFiles& files, MenuContext& context, const std::string& address, const std::filesystem::path& save) : context(context)
{
	try
	{
		if (save.empty())
		{
			is_new_hero = own_save.is_only_hero = true;
			own_save.heroes.emplace_back();
		}
		else own_save = game::read_save(read_file(save));
		if (game::Game::is_intro(own_save.episode, own_save.place.level_directory))
		{
			error = "This hero has to leave Farglow first, where the story begins";
			has_ended = true;
			return;
		}
		if (context.settings.player_key == 0)
		{
			std::random_device random;
			context.settings.player_key = uint64_t(random()) << 32 | random();
			context.save_settings();
		}
		shared = std::make_unique<coop::SharedGame>(make_rules(files), context.settings.player_name, address, game::prepare_visit(own_save.heroes.at(0), world::load_item_data(files, own_save.episode)), context.settings.player_key);
	}
	catch (const std::exception& e)
	{
		spdlog::warn("{}: {}", save.string(), e.what());
		error = "The hero can't be read";
		has_ended = true;
	}
}

void JoinView::update(const vkte::EventHandler&, float)
{
	if (has_ended || result) return;
	if (context.keys.was_pressed(KeyAction::Menu))
	{
		has_ended = true;
		return;
	}
	shared->update(nullptr);
	if (shared->is_closed())
	{
		error = shared->get_error();
		has_ended = true;
	}
	else if (std::optional<game::Snapshot> snapshot = shared->take_snapshot()) result = std::make_shared<JoinedGame>(JoinedGame{.shared = std::move(shared), .snapshot = std::move(*snapshot), .own_save = std::move(own_save), .is_new_hero = is_new_hero});
}

void JoinView::draw_overlay()
{
	constexpr ImU32 text_color = IM_COL32(222, 205, 170, 255);
	if (!shared) return draw_loading_screen(context.ui);
	ImDrawList& list = *ImGui::GetForegroundDrawList();
	const Stage stage(ImGui::GetIO().DisplaySize);
	list.AddRectFilled(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, IM_COL32(10, 10, 12, 255));
	draw_line(list, *context.ui.title, 48.0f * stage.scale, stage.at(Stage::width / 2.0f, 560.0f), text_color, shared->get_waiting_text(), Alignment::Middle);
	draw_line(list, *context.ui.text, 30.0f * stage.scale, stage.at(Stage::width / 2.0f, 640.0f), text_color, context.keys.get_name(KeyAction::Menu) + " goes back to the menu", Alignment::Middle);
}
} // namespace app
