#include <set>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "game/dialog_player.hpp"

namespace
{
using world::Dialog;

struct TestFlags
{
	std::set<std::string> flags;

	game::DialogPlayer::Flags get()
	{
		return {.is_set = [this](const std::string& name) { return flags.contains(name); }, .set = [this](const std::string& name, bool value)
		{
			if (value) flags.insert(name);
			else flags.erase(name);
		}};
	}
};

// Rose greets, the player can ask or leave, and she answers.
Dialog make_dialog()
{
	Dialog dialog{.name = "Rose"};
	dialog.lines.push_back({.speaker = "Rose", .text = "You again.", .needed_flags = {"0;0"}, .next = {2, 3}});
	dialog.lines.push_back({.speaker = "Rose", .text = "Who are you?", .set_flags = {"0;0"}, .next = {2, 3}});
	dialog.lines.push_back({.is_choice = true, .speaker = "Player", .text = "Nice house.", .forbidden_flags = {"0;1"}, .next = {4}});
	dialog.lines.push_back({.is_choice = true, .speaker = "Player", .text = "Goodbye.", .set_flags = {"Left"}, .next = {5}});
	dialog.lines.push_back({.speaker = "Rose", .text = "I know.", .set_flags = {"0;1"}, .next = {2, 3}});
	dialog.lines.push_back({.is_end = true, .speaker = "Rose", .text = "Bye."});
	dialog.beginnings = {0, 1};
	return dialog;
}
} // namespace

TEST_CASE("what lasts happens even if a line is skipped")
{
	using Kind = Dialog::Action::Kind;
	TestFlags flags;
	Dialog dialog{.name = "Scene"};
	dialog.lines.push_back({.speaker = "Rose", .text = "Look!", .min_seconds = 4.0f, .next = {1}, .actions = {{.kind = Kind::Teleport, .speaker = "Rose", .target = "Garden"}, {.kind = Kind::Effect, .speaker = "Rose", .target = "Fire", .start = 1.0f}, {.kind = Kind::Hide, .speaker = "Rose", .target = "False", .start = 2.0f}}});
	dialog.lines.push_back({.is_end = true, .speaker = "Rose", .text = "Gone.", .min_seconds = 4.0f, .fades = {{.start = 0.0f, .length = 0.001f, .is_out = true}, {.start = 1.0f, .length = 2.0f}}});
	dialog.beginnings = {0};
	game::DialogPlayer player(dialog, flags.get());
	std::vector<Dialog::Action> actions = player.take_actions();
	REQUIRE(actions.size() == 1);
	CHECK(actions[0].kind == Kind::Teleport);
	player.tick(0.5f);
	CHECK(player.take_actions().empty());
	SECTION("skipped")
	{
		player.skip();
		actions = player.take_actions();
		REQUIRE(actions.size() == 1);
		CHECK(actions[0].kind == Kind::Hide);
		CHECK(player.get_darkness() == 1.0f);
		player.tick(2.0f);
		CHECK(player.get_darkness() == 0.5f);
	}
	SECTION("until the end")
	{
		player.tick(2.0f);
		CHECK(player.take_actions().size() == 2);
		player.skip();
		CHECK(player.take_actions().empty());
	}
}

TEST_CASE("a scene without a word takes its time, and the camera moves")
{
	TestFlags flags;
	Dialog scene{.name = "Scene", .is_automated = true, .can_skip_pauses = false};
	scene.lines.push_back({.is_end = true, .min_seconds = 4.0f, .cameras = {{.start = 0.0f}, {.start = 2.0f, .position = {4.0f, 0.0f, 0.0f}}, {.start = 3.0f, .yaw = 3.0f}}});
	scene.beginnings = {0};
	CHECK(scene.is_scene());
	game::DialogPlayer player(scene, flags.get());
	CHECK_FALSE(player.can_skip());
	player.tick(1.0f);
	CHECK(player.find_next_camera().first == &player.get_line().cameras[1]);
	CHECK(player.find_next_camera().second == 0.5f);
	player.tick(1.5f);
	// a cut
	CHECK(player.find_camera() == &player.get_line().cameras[1]);
	CHECK(player.find_next_camera().first == nullptr);
	player.tick(1.0f);
	CHECK_FALSE(player.is_over());
	player.tick(1.0f);
	CHECK(player.is_over());
	// what is said can be skipped
	scene.lines[0].text = "Look!";
	CHECK(game::DialogPlayer(scene, flags.get()).can_skip());
}

TEST_CASE("a dialog goes from line to line and to the choices")
{
	TestFlags flags;
	game::DialogPlayer player(make_dialog(), flags.get());
	CHECK(player.get_line().text == "Who are you?");
	CHECK(player.get_choices().empty());
	// nothing can be chosen yet
	player.choose(0);
	CHECK(player.get_line().text == "Who are you?");
	player.tick(0.5f);
	CHECK(player.get_choices().empty());
	player.tick(1.5f);
	CHECK(player.get_choices() == std::vector<std::size_t>{2, 3});
	player.tick(100.0f);
	CHECK_FALSE(player.is_over());
	player.choose(0);
	CHECK(player.get_line().text == "I know.");
	player.skip();
	// one doesn't say the same thing twice
	CHECK(player.get_choices() == std::vector<std::size_t>{3});
	player.choose(0);
	CHECK(flags.flags.contains("Left"));
	CHECK(player.get_line().text == "Bye.");
	player.tick(2.0f);
	CHECK(player.is_over());
	const game::DialogPlayer second(make_dialog(), flags.get());
	CHECK(second.get_line().text == "You again.");
}

TEST_CASE("a dialog without a possible beginning is over at once")
{
	TestFlags flags;
	Dialog dialog = make_dialog();
	dialog.beginnings = {0};
	CHECK(game::DialogPlayer(dialog, flags.get()).is_over());
}

TEST_CASE("nobody has to choose in automated dialogs")
{
	TestFlags flags;
	Dialog dialog = make_dialog();
	dialog.is_automated = true;
	game::DialogPlayer player(dialog, flags.get());
	for (int i = 0; i < 20; i++) player.tick(1.0f);
	CHECK(player.is_over());
	CHECK(flags.flags.contains("0;1"));
}

TEST_CASE("lines without a text can't go around in circles forever")
{
	TestFlags flags;
	Dialog dialog;
	dialog.lines.push_back({.next = {0}});
	dialog.beginnings = {0};
	game::DialogPlayer player(dialog, flags.get());
	player.tick(1.0f);
	CHECK_FALSE(player.is_over());
}

TEST_CASE("animations and cameras follow the time")
{
	TestFlags flags;
	Dialog dialog;
	Dialog::Line line{.speaker = "Rose", .text = "Hm.", .next = {}};
	line.animations = {{.speaker = "Rose", .name = "CF_No_01", .start = 0.0f, .length = 1.0f}, {.speaker = "Rose", .name = "FACE_Rose_1", .length = 5.0f, .is_layered = true}, {.speaker = "Rose", .name = "CF_Yes_01", .start = 2.0f, .length = 1.0f}};
	line.cameras = {{.start = 0.5f, .yaw = 1.0f}, {.start = 3.0f, .yaw = 2.0f}};
	dialog.lines.push_back(line);
	dialog.beginnings = {0};
	game::DialogPlayer player(dialog, flags.get());
	CHECK(player.find_animation("Rose") == "cf_no_01");
	CHECK(player.find_animation("Player").empty());
	CHECK(player.find_camera()->yaw == 1.0f);
	player.tick(1.5f);
	CHECK(player.find_animation("Rose").empty());
	player.tick(1.0f);
	CHECK(player.find_animation("Rose") == "cf_yes_01");
	player.tick(1.0f);
	CHECK(player.find_camera()->yaw == 2.0f);
	// as long as the lips move
	CHECK_FALSE(player.is_over());
	player.tick(2.0f);
	CHECK(player.is_over());
}

TEST_CASE("only who has learned it can read minds, and lips move by the time of the line")
{
	world::Dialog dialog;
	dialog.lines.resize(4);
	dialog.lines[0] = {.speaker = "Rose", .text = "Hello.", .next = {1, 2}, .animations = {{.speaker = "Rose", .name = "Nod", .start = 0.0f, .length = 1.0f}, {.speaker = "Rose", .name = "FACE_Rose_1", .start = 0.5f, .length = 1.0f, .is_layered = true}}};
	dialog.lines[1] = {.is_choice = true, .reads_mind = true, .speaker = "Player", .text = "[MindRead]", .next = {3}};
	dialog.lines[2] = {.is_choice = true, .is_end = true, .speaker = "Player", .text = "Goodbye."};
	dialog.lines[3] = {.is_end = true, .speaker = "Rose", .text = "Hm."};
	dialog.beginnings = {0};
	bool can_read = false;
	const auto make = [&] { return game::DialogPlayer(dialog, {.is_set = [](const std::string&) { return false; }, .set = [](const std::string&, bool) {}, .can_read_minds = [&] { return can_read; }}); };
	game::DialogPlayer player = make();
	CHECK(player.find_face("Rose").first.empty());
	player.tick(0.75f);
	CHECK(player.find_animation("Rose") == "nod");
	CHECK(player.find_face("Rose").first == "face_rose_1");
	CHECK(player.find_face("Rose").second == 0.25f);
	CHECK(player.find_face("Player").first.empty());
	player.skip();
	CHECK(player.get_choices() == std::vector<std::size_t>{2});
	CHECK(player.find_face("Rose").first.empty());
	can_read = true;
	game::DialogPlayer other = make();
	other.skip();
	CHECK(other.get_choices() == std::vector<std::size_t>{1, 2});
}
