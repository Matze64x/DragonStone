#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

#include <imgui.h>

#include "formats/game_files.hpp"
#include "render/renderer.hpp"

namespace app
{
// The fonts and pictures of the original's interface. What the game doesn't have is left out.
struct GameUi
{
	struct Picture
	{
		// for ImGui; 0 if there is none
		uint64_t id = 0;
		float width = 0.0f;
		float height = 0.0f;
	};

	// for texts, which is the usual one, and for titles and buttons
	ImFont* text = nullptr;
	ImFont* title = nullptr;
	// of the main menu
	Picture backdrop;
	Picture strip;
	Picture logo;
	// the right part of the frame around the screen, and what is in the middle above and below
	Picture corners;
	Picture crest;
	// what the buttons come out of, and its edge in front of them
	Picture pillar;
	Picture pillar_edge;
	Picture button;
	Picture loading_frame;
	// around a skill, and the bar with those that the number keys use
	Picture skill_frame;
	Picture skill_bar;
	// those of the other windows, by the names of their files
	std::unordered_map<std::string, Picture> pictures;

	// an empty one if there is none
	const Picture& find(const std::string& name) const;
	// only before the first frame
	static GameUi load(const formats::GameFiles& files, render::Renderer& renderer);
	// with the upper left corner there; nothing if there is no such picture
	static void draw(ImDrawList& list, const Picture& picture, ImVec2 start, float scale, ImU32 color = IM_COL32_WHITE, bool is_mirrored = false);
};
} // namespace app
