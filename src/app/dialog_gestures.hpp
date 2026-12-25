#pragma once

#include <cstddef>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>

#include "app/character_view.hpp"
#include "game/game.hpp"
#include "model/character_library.hpp"

namespace app
{
// What those who talk do meanwhile: their gestures and lips are in files of their own for each dialog, which are loaded in the background.
class DialogGestures
{
public:
	struct Talk
	{
		std::shared_ptr<const model::DialogAnimations> animations;
		// what somebody does who only talks to others while the game goes on; the game tells the rest
		std::string gesture;
		std::string face;
		float face_seconds = 0.0f;

		// also takes the animations of the dialog for this character
		void add_to(CharacterView& view, CharacterView::Motion& motion) const;
	};

	// they have to outlive it
	DialogGestures(const formats::GameFiles& files, model::CharacterLibrary& library) : files(files), library(library) {}

	// once per frame
	void update(const game::Game& game);
	// by the number of the character in the level
	const std::unordered_map<std::size_t, Talk>& get_talks() const { return talks; }
	// of the player's own character
	const Talk& get_player_talk() const { return player_talk; }

private:
	struct Loaded
	{
		std::future<std::shared_ptr<const model::DialogAnimations>> future;
		std::shared_ptr<const model::DialogAnimations> animations;
		bool is_needed = false;
	};

	const formats::GameFiles& files;
	model::CharacterLibrary& library;
	// by the name of the dialog
	std::map<std::string, Loaded> loaded;
	std::unordered_map<std::size_t, Talk> talks;
	Talk player_talk;

	std::shared_ptr<const model::DialogAnimations> find_animations(const game::Game& game, const game::DialogPlayer& dialog);
	void add(const game::Game& game, const game::DialogPlayer& dialog, bool is_remark);
};
} // namespace app
