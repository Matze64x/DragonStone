#include "formats/gfx_font.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <memory>
#include <new>
#include <string_view>
#include <utility>

#include <libdeflate.h>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
constexpr uint32_t font_tag = 75;
constexpr std::size_t header_size = 8;
constexpr uint32_t max_file_size = 64u << 20u;
// Flash has 20480 units for the size of a font
constexpr int scale = 10;

// reads bits from the highest one of each byte
class BitReader
{
public:
	explicit BitReader(std::span<const std::byte> data) : data(data) {}

	uint32_t read(uint32_t count)
	{
		uint32_t value = 0;
		for (uint32_t i = 0; i < count; i++)
		{
			if (position / 8 >= data.size()) throw FormatError("A glyph ends too early");
			value = value << 1u | ((std::to_integer<uint32_t>(data[position / 8]) >> (7 - position % 8)) & 1u);
			position++;
		}
		return value;
	}
	int read_signed(uint32_t count)
	{
		const uint32_t value = read(count);
		return count > 0 && (value >> (count - 1)) != 0 ? int(int64_t(value) - (int64_t(1) << count)) : int(value);
	}

private:
	std::span<const std::byte> data;
	std::size_t position = 0;
};

std::vector<std::byte> unpack(std::span<const std::byte> file)
{
	ByteReader reader(file);
	const std::string_view kind = reader.read_characters(3);
	reader.read_u8();
	const uint32_t size = reader.read_u32();
	if (kind == "GFX" || kind == "FWS") return {file.begin(), file.end()};
	if ((kind != "CFX" && kind != "CWS") || size < header_size || size > max_file_size) throw FormatError("This isn't a GFx file");
	struct Deleter
	{
		void operator()(libdeflate_decompressor* decompressor) const { libdeflate_free_decompressor(decompressor); }
	};
	const std::unique_ptr<libdeflate_decompressor, Deleter> decompressor(libdeflate_alloc_decompressor());
	if (!decompressor) throw std::bad_alloc();
	const std::span<const std::byte> packed = file.subspan(header_size);
	// some files tell a size that is too small
	for (std::size_t limit = std::size_t(size) + size / 4 + 1024; limit <= max_file_size; limit *= 2)
	{
		std::vector<std::byte> data(limit);
		std::size_t actual_size = 0;
		const libdeflate_result result = libdeflate_zlib_decompress(decompressor.get(), packed.data(), packed.size(), data.data() + header_size, limit - header_size, &actual_size);
		if (result == LIBDEFLATE_INSUFFICIENT_SPACE) continue;
		if (result != LIBDEFLATE_SUCCESS) break;
		std::copy_n(file.begin(), header_size, data.begin());
		data.resize(header_size + actual_size);
		return data;
	}
	throw FormatError("The packed data is damaged");
}

int to_unit(int value)
{
	constexpr int limit = 16000;
	return std::clamp(value / scale, -limit, limit);
}

std::vector<std::vector<GfxFont::Point>> read_shape(std::span<const std::byte> data)
{
	std::vector<std::vector<GfxFont::Point>> contours;
	BitReader reader(data);
	const uint32_t fill_bits = reader.read(4);
	const uint32_t line_bits = reader.read(4);
	int64_t x = 0;
	int64_t y = 0;
	const auto add = [&](bool is_on_curve)
	{
		constexpr int64_t limit = 1 << 24;
		if (std::max(std::abs(x), std::abs(y)) > limit) throw FormatError("A glyph is too large");
		if (contours.empty()) contours.emplace_back(1);
		// the second axis points down there
		contours.back().push_back({.x = to_unit(int(x)), .y = to_unit(int(-y)), .is_on_curve = is_on_curve});
	};
	while (true)
	{
		if (reader.read(1) == 0)
		{
			const uint32_t flags = reader.read(5);
			if (flags == 0) break;
			if ((flags & 16u) != 0) throw FormatError("A glyph has styles");
			if ((flags & 1u) != 0)
			{
				const uint32_t count = reader.read(5);
				x = reader.read_signed(count);
				y = reader.read_signed(count);
				contours.emplace_back();
				add(true);
			}
			if ((flags & 2u) != 0) reader.read(fill_bits);
			if ((flags & 4u) != 0) reader.read(fill_bits);
			if ((flags & 8u) != 0) reader.read(line_bits);
			continue;
		}
		const bool is_straight = reader.read(1) != 0;
		const uint32_t count = reader.read(4) + 2;
		if (!is_straight)
		{
			for (const bool is_on_curve : {false, true})
			{
				x += reader.read_signed(count);
				y += reader.read_signed(count);
				add(is_on_curve);
			}
			continue;
		}
		const bool is_general = reader.read(1) != 0;
		const bool is_vertical = !is_general && reader.read(1) != 0;
		if (is_general || !is_vertical) x += reader.read_signed(count);
		if (is_general || is_vertical) y += reader.read_signed(count);
		add(true);
	}
	for (std::vector<GfxFont::Point>& contour : contours)
	{
		// the last one is the first one again
		if (contour.size() > 1 && contour.back().is_on_curve && contour.back().x == contour.front().x && contour.back().y == contour.front().y) contour.pop_back();
	}
	std::erase_if(contours, [](const std::vector<GfxFont::Point>& contour) { return contour.size() < 3; });
	return contours;
}

GfxFont read_font(std::span<const std::byte> data)
{
	ByteReader reader(data);
	GfxFont font;
	reader.read_u16();
	const uint8_t flags = reader.read_u8();
	const bool has_layout = (flags & 0x80u) != 0;
	const bool has_wide_offsets = (flags & 8u) != 0;
	font.is_bold = (flags & 1u) != 0;
	// the language
	reader.read_u8();
	font.name = reader.read_characters(reader.read_u8());
	while (font.name.ends_with('\0')) font.name.pop_back();
	const uint32_t count = reader.read_u16();
	const std::size_t start = reader.get_position();
	const auto read_offset = [&] { return std::size_t(has_wide_offsets ? reader.read_u32() : reader.read_u16()); };
	std::vector<std::size_t> offsets(count);
	for (std::size_t& offset : offsets) offset = read_offset();
	const std::size_t code_offset = read_offset();
	const std::size_t position = reader.get_position() - start;
	if (code_offset < position) throw FormatError("A font has no codes");
	reader.read_bytes(code_offset - position);
	font.glyphs.resize(count);
	for (GfxFont::Glyph& glyph : font.glyphs) glyph.code = reader.read_u16();
	if (!has_layout) throw FormatError(std::format("The font {} doesn't tell how wide its letters are", font.name));
	font.ascent = to_unit(reader.read_u16());
	font.descent = to_unit(reader.read_u16());
	reader.read_u16();
	for (GfxFont::Glyph& glyph : font.glyphs) glyph.advance = to_unit(int16_t(reader.read_u16()));
	for (uint32_t i = 0; i < count; i++)
	{
		if (offsets[i] >= code_offset) throw FormatError("A glyph is somewhere else");
		font.glyphs[i].contours = read_shape(data.subspan(start + offsets[i], code_offset - offsets[i]));
	}
	return font;
}

// TrueType has the highest byte first
class TableWriter
{
public:
	std::vector<std::byte> data;

	void write_u8(uint32_t value) { data.push_back(std::byte(value & 0xffu)); }
	void write_u16(uint32_t value)
	{
		write_u8(value >> 8u);
		write_u8(value);
	}
	void write_i16(int value) { write_u16(uint32_t(std::clamp(value, -32768, 32767))); }
	void write_u32(uint32_t value)
	{
		write_u16(value >> 16u);
		write_u16(value);
	}
	void align()
	{
		while (data.size() % 4 != 0) write_u8(0);
	}
};

void write_glyph(TableWriter& writer, const GfxFont::Glyph& glyph)
{
	if (glyph.contours.empty()) return;
	constexpr int none = std::numeric_limits<int>::max();
	std::array<int, 4> box{none, none, -none, -none};
	std::size_t count = 0;
	for (const std::vector<GfxFont::Point>& contour : glyph.contours)
	{
		count += contour.size();
		for (const GfxFont::Point& point : contour) box = {std::min(box[0], point.x), std::min(box[1], point.y), std::max(box[2], point.x), std::max(box[3], point.y)};
	}
	if (count > 0xffff || glyph.contours.size() > 0x7fff) return;
	writer.write_u16(uint32_t(glyph.contours.size()));
	for (const int side : box) writer.write_i16(side);
	std::size_t end = 0;
	for (const std::vector<GfxFont::Point>& contour : glyph.contours)
	{
		end += contour.size();
		writer.write_u16(uint32_t(end - 1));
	}
	// no instructions
	writer.write_u16(0);
	for (const std::vector<GfxFont::Point>& contour : glyph.contours)
	{
		for (const GfxFont::Point& point : contour) writer.write_u8(point.is_on_curve ? 1 : 0);
	}
	for (int GfxFont::Point::* const axis : {&GfxFont::Point::x, &GfxFont::Point::y})
	{
		int last = 0;
		for (const std::vector<GfxFont::Point>& contour : glyph.contours)
		{
			for (const GfxFont::Point& point : contour) writer.write_i16(point.*axis - std::exchange(last, point.*axis));
		}
	}
	writer.align();
}
} // namespace

std::vector<GfxFont> read_gfx_fonts(std::span<const std::byte> file)
{
	const std::vector<std::byte> data = unpack(file);
	const std::span<const std::byte> contents = data;
	ByteReader reader(contents);
	reader.read_bytes(header_size);
	// the size of the stage, then its speed and its count of frames
	const uint32_t bit_count = 5 + 4 * (uint32_t(reader.read_u8()) >> 3u);
	reader.read_bytes((bit_count + 7) / 8 - 1 + 4);
	std::vector<GfxFont> fonts;
	while (reader.get_remaining() > 0)
	{
		const uint32_t header = reader.read_u16();
		uint32_t size = header & 63u;
		if (size == 63) size = reader.read_u32();
		const std::span<const std::byte> tag = reader.read_bytes(size);
		if (header >> 6u == 0) break;
		if (header >> 6u == font_tag) fonts.push_back(read_font(tag));
	}
	return fonts;
}

std::vector<std::byte> write_truetype(const GfxFont& font)
{
	// the first glyph is for what is missing
	std::vector<const GfxFont::Glyph*> glyphs;
	for (const GfxFont::Glyph& glyph : font.glyphs) glyphs.push_back(&glyph);
	std::ranges::stable_sort(glyphs, {}, &GfxFont::Glyph::code);
	const auto repeated = std::ranges::unique(glyphs, {}, &GfxFont::Glyph::code);
	glyphs.erase(repeated.begin(), repeated.end());
	const uint32_t count = uint32_t(std::min<std::size_t>(glyphs.size(), 0xfffe));

	TableWriter cmap;
	cmap.write_u32(1);
	// for Windows, all of Unicode
	cmap.write_u16(3);
	cmap.write_u16(10);
	cmap.write_u32(12);
	cmap.write_u32(12u << 16u);
	cmap.write_u32(16 + 12 * count);
	cmap.write_u32(0);
	cmap.write_u32(count);
	TableWriter glyf;
	TableWriter loca;
	TableWriter hmtx;
	loca.write_u32(0);
	loca.write_u32(0);
	hmtx.write_u32(0);
	int max_advance = 0;
	for (uint32_t i = 0; i < count; i++)
	{
		const GfxFont::Glyph& glyph = *glyphs[i];
		cmap.write_u32(glyph.code);
		cmap.write_u32(glyph.code);
		cmap.write_u32(i + 1);
		write_glyph(glyf, glyph);
		loca.write_u32(uint32_t(glyf.data.size()));
		int left = 0;
		if (!glyph.contours.empty())
		{
			left = glyph.contours[0][0].x;
			for (const std::vector<GfxFont::Point>& contour : glyph.contours) left = std::min(left, std::ranges::min_element(contour, {}, &GfxFont::Point::x)->x);
		}
		hmtx.write_u16(uint32_t(std::max(glyph.advance, 0)));
		hmtx.write_i16(left);
		max_advance = std::max(max_advance, glyph.advance);
	}
	TableWriter head;
	for (const uint32_t value : {0x00010000u, 0x00010000u, 0u, 0x5f0f3cf5u}) head.write_u32(value);
	head.write_u16(0);
	head.write_u16(uint32_t(GfxFont::units_per_em));
	// the dates, the box, the style, the smallest size, the direction
	for (int i = 0; i < 4 + 4 + 3; i++) head.write_u32(0);
	head.data.resize(50);
	// long offsets
	head.write_u16(1);
	head.write_u16(0);
	TableWriter hhea;
	hhea.write_u32(0x00010000);
	hhea.write_i16(font.ascent);
	hhea.write_i16(-font.descent);
	hhea.write_i16(0);
	hhea.write_u16(uint32_t(max_advance));
	hhea.data.resize(34);
	hhea.write_u16(count + 1);
	TableWriter maxp;
	maxp.write_u32(0x00005000);
	maxp.write_u16(count + 1);

	// in the order of their names
	std::array<std::pair<std::string_view, TableWriter*>, 7> tables{{{"cmap", &cmap}, {"glyf", &glyf}, {"head", &head}, {"hhea", &hhea}, {"hmtx", &hmtx}, {"loca", &loca}, {"maxp", &maxp}}};
	TableWriter file;
	file.write_u32(0x00010000);
	file.write_u16(uint32_t(tables.size()));
	file.write_u16(64);
	file.write_u16(2);
	file.write_u16(uint32_t(tables.size()) * 16 - 64);
	std::size_t offset = 12 + 16 * tables.size();
	for (const auto& [name, table] : tables)
	{
		for (const char letter : name) file.write_u8(uint8_t(letter));
		// the checksum, which readers ignore
		file.write_u32(0);
		file.write_u32(uint32_t(offset));
		file.write_u32(uint32_t(table->data.size()));
		table->align();
		offset += table->data.size();
	}
	for (const auto& [name, table] : tables) file.data.insert(file.data.end(), table->data.begin(), table->data.end());
	return file.data;
}
} // namespace formats
