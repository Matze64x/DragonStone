#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "formats/texel.hpp"

namespace
{
using formats::NifPixels;

NifPixels make_pixels(NifPixels::Format format, uint32_t size, std::initializer_list<int> data)
{
	NifPixels pixels{.format = format};
	for (const int value : data) pixels.data.push_back(std::byte(value));
	pixels.levels.push_back({.width = size, .height = size, .offset = 0, .byte_size = pixels.data.size()});
	return pixels;
}
} // namespace

TEST_CASE("single pixels are read from all formats")
{
	const NifPixels plain = make_pixels(NifPixels::Format::Rgb, 2, {255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255});
	CHECK(formats::read_texel(plain, 0.25f, 0.25f) == std::array{1.0f, 0.0f, 0.0f, 1.0f});
	// they repeat
	CHECK(formats::read_texel(plain, -0.25f, 1.25f) == std::array{0.0f, 1.0f, 0.0f, 1.0f});

	// red and blue, and the second pixel is a third of the way between them
	const NifPixels packed = make_pixels(NifPixels::Format::Bc1, 4, {0x00, 0xf8, 0x1f, 0x00, 0x08, 0, 0, 0});
	CHECK(formats::read_texel(packed, 0.1f, 0.1f) == std::array{1.0f, 0.0f, 0.0f, 1.0f});
	CHECK(formats::read_texel(packed, 0.3f, 0.1f)[2] == Catch::Approx(1.0f / 3.0f));

	const NifPixels with_alpha = make_pixels(NifPixels::Format::Bc3, 4, {255, 0, 0x08, 0, 0, 0, 0, 0, 0x00, 0xf8, 0x1f, 0x00, 0, 0, 0, 0});
	CHECK(formats::read_texel(with_alpha, 0.1f, 0.1f)[3] == 1.0f);
	CHECK(formats::read_texel(with_alpha, 0.3f, 0.1f)[3] == 0.0f);
}

TEST_CASE("missing pixels are nothing")
{
	CHECK(formats::read_texel({}, 0.5f, 0.5f) == std::array<float, 4>{});
	CHECK(formats::read_texel(make_pixels(NifPixels::Format::Bc3, 8, {1, 2, 3}), 0.5f, 0.5f) == std::array<float, 4>{});
}
