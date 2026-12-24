#include <algorithm>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <libdeflate.h>

#include "formats/byte_writer.hpp"
#include "formats/damage.hpp"
#include "formats/dds.hpp"
#include "formats/gfx_font.hpp"

namespace
{
using Bytes = std::vector<std::byte>;

class BitWriter
{
public:
	Bytes data;

	void write(uint32_t value, uint32_t count)
	{
		for (uint32_t i = 0; i < count; i++)
		{
			if (position % 8 == 0) data.push_back(std::byte(0));
			if (((value >> (count - 1 - i)) & 1u) != 0) data.back() |= std::byte(0x80u >> (position % 8));
			position++;
		}
	}

private:
	std::size_t position = 0;
};

void append(Bytes& data, const Bytes& more)
{
	data.insert(data.end(), more.begin(), more.end());
}

// one with the letter A: a triangle of which one side is a curve, 1000 units large
Bytes make_font_file()
{
	BitWriter shape;
	shape.write(0x10, 8);
	// to (0, 0), with the first fill style
	shape.write(0b000011, 6);
	shape.write(1, 5);
	shape.write(0, 2);
	shape.write(1, 1);
	const auto write_line = [&](int x, int y)
	{
		shape.write(0b11, 2);
		shape.write(13, 4);
		shape.write(1, 1);
		shape.write(uint32_t(x) & 0x7fff, 15);
		shape.write(uint32_t(y) & 0x7fff, 15);
	};
	write_line(1000, 0);
	write_line(-500, -1000);
	shape.write(0b10, 2);
	shape.write(13, 4);
	for (const int value : {-400, 200, -100, 800}) shape.write(uint32_t(value) & 0x7fff, 15);
	shape.write(0, 6);

	Bytes font;
	append_u16(font, 1);
	append_u8(font, 0x85);
	append_u8(font, 1);
	append_u8(font, 5);
	append_text(font, "Test");
	append_u8(font, 0);
	append_u16(font, 1);
	append_u16(font, 4);
	append_u16(font, 4 + shape.data.size());
	append(font, shape.data);
	append_u16(font, 'A');
	for (const int value : {18000, 5000, 0, 1200}) append_u16(font, std::size_t(value));

	Bytes file;
	append_text(file, "GFX");
	append_u8(file, 8);
	append_u32(file, 0);
	// a stage without a size, its speed, one frame
	append_u8(file, 0);
	append_u32(file, 0);
	append_u16(file, 9 << 6 | 3);
	append(file, Bytes(3));
	append_u16(file, 75 << 6 | 63);
	append_u32(file, font.size());
	append(file, font);
	append_u16(file, 0);
	return file;
}

Bytes make_picture(uint32_t flags, const std::string& code, uint32_t bits, std::size_t byte_size)
{
	Bytes file;
	append_text(file, "DDS ");
	for (const uint32_t value : {124u, 0u, 4u, 8u}) append_u32(file, value);
	append(file, Bytes(14 * 4));
	append_u32(file, 32);
	append_u32(file, flags);
	append_text(file, code);
	append_u32(file, bits);
	for (const uint32_t value : {0x00ff0000u, 0x0000ff00u, 0x000000ffu, 0xff000000u}) append_u32(file, value);
	append(file, Bytes(5 * 4));
	for (std::size_t i = 0; i < byte_size; i++) append_u8(file, i & 0xff);
	return file;
}
} // namespace

TEST_CASE("fonts of the interface have letters with curves")
{
	const std::vector<formats::GfxFont> fonts = formats::read_gfx_fonts(make_font_file());
	REQUIRE(fonts.size() == 1);
	CHECK(fonts[0].name == "Test");
	CHECK(fonts[0].is_bold);
	CHECK(fonts[0].ascent == 1800);
	REQUIRE(fonts[0].glyphs.size() == 1);
	const formats::GfxFont::Glyph& glyph = fonts[0].glyphs[0];
	CHECK(glyph.code == 'A');
	CHECK(glyph.advance == 120);
	REQUIRE(glyph.contours.size() == 1);
	const std::vector<formats::GfxFont::Point>& contour = glyph.contours[0];
	// it ends where it began, which isn't told twice
	REQUIRE(contour.size() == 4);
	CHECK(contour[1].x == 100);
	CHECK(contour[2].y == 100);
	CHECK_FALSE(contour[3].is_on_curve);
	CHECK(contour[3].x == 10);

	const Bytes file = formats::write_truetype(fonts[0]);
	CHECK(file.size() % 4 == 0);
	for (const std::string name : {"cmap", "glyf", "head", "hhea", "hmtx", "loca", "maxp"}) CHECK(std::ranges::search(file, std::as_bytes(std::span(name))).begin() != file.end());
	check_damaged(make_font_file(), [](std::span<const std::byte> data)
	{
		for (const formats::GfxFont& font : formats::read_gfx_fonts(data)) formats::write_truetype(font);
	});
}

TEST_CASE("packed fonts are read even if their size is wrong")
{
	const Bytes plain = make_font_file();
	Bytes packed(1024);
	libdeflate_compressor* const compressor = libdeflate_alloc_compressor(6);
	packed.resize(libdeflate_zlib_compress(compressor, plain.data() + 8, plain.size() - 8, packed.data(), packed.size()));
	libdeflate_free_compressor(compressor);
	Bytes file;
	append_text(file, "CFX");
	append_u8(file, 8);
	append_u32(file, 20);
	append(file, packed);
	CHECK(formats::read_gfx_fonts(file).size() == 1);
	check_damaged(file, [](std::span<const std::byte> data) { formats::read_gfx_fonts(data); });
}

TEST_CASE("pictures of the interface are packed or not")
{
	const formats::NifPixels packed = formats::read_dds(make_picture(4, "DXT5", 0, 32));
	CHECK(packed.format == formats::NifPixels::Format::Bc3);
	CHECK(packed.levels.at(0).width == 8);
	CHECK(packed.levels.at(0).height == 4);
	CHECK(packed.data.size() == 32);
	const formats::NifPixels plain = formats::read_dds(make_picture(0x41, std::string(4, '\0'), 32, 128));
	CHECK(plain.format == formats::NifPixels::Format::Rgba);
	// red and blue change their places
	CHECK(plain.data[0] == std::byte(2));
	CHECK(plain.data[2] == std::byte(0));
	CHECK_THROWS_AS(formats::read_dds(make_picture(4, "DX10", 0, 32)), formats::FormatError);
	check_damaged(make_picture(4, "DXT1", 0, 16), [](std::span<const std::byte> data) { formats::read_dds(data); });
}
