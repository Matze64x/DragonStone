#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace formats
{
// A font of the game's interface, which was made with Scaleform GFx, a kind of Flash (see docs/formats/gfx.md).
struct GfxFont
{
	struct Point
	{
		int x = 0;
		// upwards
		int y = 0;
		// otherwise, it pulls the curve between its neighbors
		bool is_on_curve = true;
	};
	struct Glyph
	{
		// in Unicode
		uint16_t code = 0;
		int advance = 0;
		// they are closed
		std::vector<std::vector<Point>> contours;
	};

	// all lengths are parts of the size of the font
	static constexpr int units_per_em = 2048;
	std::string name;
	bool is_bold = false;
	int ascent = 0;
	int descent = 0;
	std::vector<Glyph> glyphs;
};

// Throws a FormatError if the file isn't valid.
std::vector<GfxFont> read_gfx_fonts(std::span<const std::byte> file);
// the font as a TrueType file, which has the same kind of curves
std::vector<std::byte> write_truetype(const GfxFont& font);
} // namespace formats
