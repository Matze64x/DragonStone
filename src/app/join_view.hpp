#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "app/menu_screen.hpp"
#include "app/viewer.hpp"
#include "coop/shared_game.hpp"
#include "game/records.hpp"

namespace app
{
// what somebody gets who has joined the game of others
struct JoinedGame
{
	std::unique_ptr<coop::SharedGame> shared;
	game::Snapshot snapshot;
	// where the hero comes from; its story waits there until the hero is back
	game::SaveData own_save;
	// the player still has to choose how it looks
	bool is_new_hero = false;
};

// what has to be the same on all machines
net::Rules make_rules(const formats::GameFiles& files);

// Waits until the player is in the game of others.
class JoinView : public Viewer
{
public:
	// without a saved game, with a new hero
	JoinView(const formats::GameFiles& files, MenuContext& context, const std::string& address, const std::filesystem::path& save);

	void update(const vkte::EventHandler& event_handler, float seconds) override;
	render::View get_view(vk::Extent2D) const override { return {}; }
	void draw_debug_ui() override {}
	void draw_overlay() override;
	bool is_over() const override { return result || has_ended; }
	// null if it didn't work out
	const std::shared_ptr<JoinedGame>& get_result() const { return result; }
	// why; empty if the player didn't want to anymore
	const std::string& get_error() const { return error; }

private:
	MenuContext& context;
	std::unique_ptr<coop::SharedGame> shared;
	game::SaveData own_save;
	bool is_new_hero = false;
	std::shared_ptr<JoinedGame> result;
	bool has_ended = false;
	std::string error;
};
} // namespace app
