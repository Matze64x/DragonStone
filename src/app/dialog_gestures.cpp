#include "app/dialog_gestures.hpp"

#include <chrono>
#include <utility>

#include "world/sounds.hpp"

namespace app
{
void DialogGestures::Talk::add_to(CharacterView& view, CharacterView::Motion& motion) const
{
	const auto set = animations ? animations->find(view.get_body()) : model::DialogAnimations::const_iterator();
	view.set_dialog_animations(animations && set != animations->end() ? set->second : nullptr);
	if (motion.animation.empty()) motion.animation = gesture;
	motion.face = face;
	motion.face_seconds = face_seconds;
}

std::shared_ptr<const model::DialogAnimations> DialogGestures::find_animations(const game::Game& game, const game::DialogPlayer& dialog)
{
	const auto [entry, is_new] = loaded.try_emplace(dialog.get_dialog().name);
	Loaded& own = entry->second;
	own.is_needed = true;
	if (is_new)
	{
		own.future = std::async(std::launch::async, [&library = library, names = world::find_dialog_animation_files(files, game.get_episode(), dialog.get_dialog())] { return std::make_shared<const model::DialogAnimations>(library.load_dialog(names)); });
	}
	if (own.future.valid() && own.future.wait_for(std::chrono::seconds(0)) == std::future_status::ready) own.animations = own.future.get();
	return own.animations;
}

void DialogGestures::add(const game::Game& game, const game::DialogPlayer& dialog, bool is_remark)
{
	constexpr const char* player_speaker = "Player";
	const std::shared_ptr<const model::DialogAnimations> animations = find_animations(game, dialog);
	const auto make_talk = [&](const std::string& speaker)
	{
		auto [face, seconds] = dialog.find_face(speaker);
		return Talk{.animations = animations, .gesture = is_remark ? dialog.find_animation(speaker) : std::string(), .face = std::move(face), .face_seconds = seconds};
	};
	if (!is_remark) player_talk = make_talk(player_speaker);
	for (const auto& [speaker, actor] : dialog.get_dialog().cast)
	{
		if (const std::optional<std::size_t> character = game.find_actor(dialog, speaker)) talks.insert_or_assign(*character, make_talk(speaker));
	}
}

void DialogGestures::update(const game::Game& game)
{
	talks.clear();
	player_talk = {};
	for (auto& [name, own] : loaded) own.is_needed = false;
	for (const std::unique_ptr<game::DialogPlayer>& remark : game.get_remarks()) add(game, *remark, true);
	if (game.get_dialog()) add(game, *game.get_dialog(), false);
	// one that is still being loaded would have to be waited for
	std::erase_if(loaded, [](const auto& entry) { return !entry.second.is_needed && !(entry.second.future.valid() && entry.second.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready); });
}
} // namespace app
