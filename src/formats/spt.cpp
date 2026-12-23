#include "formats/spt.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <sstream>
#include <string_view>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
constexpr std::string_view file_start = "__IdvSpt_02_";

// What a value in the file is; every value has a number before it that tells its meaning.
enum class Kind
{
	None,
	Flag,
	Number,
	Vector,
	Text
};

std::optional<Kind> find_kind(uint32_t id)
{
	switch (id)
	{
		case 1006:
		case 1014: return Kind::Number;
		case 2000:
		case 4003: return Kind::Text;
		case 2002:
		case 3003:
		case 3006:
		case 3009:
		case 4000:
		case 5006:
		case 6015:
		case 6016: return Kind::Flag;
		case 4001:
		case 4004:
		case 4005:
		case 4006:
		case 5000:
		case 5001:
		case 5002:
		case 5003:
		case 5004: return Kind::Vector;
		case 6017: return Kind::Text;
		default: break;
	}
	if (id > 1000 && id <= 1017) return Kind::None;
	if (id >= 6000 && id <= 6007) return Kind::Text;
	if ((id >= 2001 && id <= 2007) || (id >= 3000 && id <= 3010) || (id >= 4002 && id <= 4007) || id == 5005 || (id >= 6008 && id <= 6014)) return Kind::Number;
	return std::nullopt;
}

SptTree::Curve read_curve(const std::string& text)
{
	constexpr std::size_t max_points = 100;
	std::istringstream words(text);
	std::string word;
	std::size_t count = 0;
	SptTree::Curve curve;
	if (!(words >> word >> curve.min >> curve.max >> curve.variance) || word != "BezierSpline")
	{
		// numbers that are too small to be stored are written nevertheless, and not read by everything
		words = std::istringstream(text);
		std::string min;
		std::string max;
		std::string variance;
		if (!(words >> word >> min >> max >> variance) || word != "BezierSpline") throw FormatError("A tree has something that isn't a curve");
		curve.min = curve.max = curve.variance = 0.0f;
	}
	if (!(words >> word >> count) || word != "{" || count == 0 || count > max_points) throw FormatError("A tree has a curve without points");
	curve.points.resize(count);
	for (SptTree::Curve::Point& point : curve.points)
	{
		if (!(words >> point.x >> point.y >> point.direction_x >> point.direction_y >> point.reach)) throw FormatError("A tree has a curve with too few points");
	}
	return curve;
}

// The rectangles come after parts of the file whose layout isn't known, so they are searched for.
void read_atlas(std::span<const std::byte> data, SptTree& tree)
{
	const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
	constexpr std::string_view atlas_name = "CompositeMap_";
	for (std::size_t place = text.find(atlas_name); place != std::string_view::npos; place = text.find(atlas_name, place + 1))
	{
		const std::string_view rest = text.substr(place + atlas_name.size());
		if (!rest.starts_with("Diffuse.") && !rest.starts_with("diffuse.")) continue;
		const std::size_t start = text.find_last_of(std::string_view("\\/\0", 3), place) + 1;
		tree.atlas = text.substr(start, text.find('.', place) - start);
		break;
	}
	// numbers of the values before the count
	constexpr std::string_view mark("\x10\x27\x00\x00\x12\x27\x00\x00", 8);
	const std::size_t place = text.find(mark);
	if (tree.atlas.empty() || place == std::string_view::npos) return;
	ByteReader reader(data.subspan(place + mark.size()));
	constexpr uint32_t numbers_per_leaf = 8;
	const uint32_t count = reader.read_count(numbers_per_leaf * sizeof(float));
	for (uint32_t i = 0; i < count; i++)
	{
		std::array<float, numbers_per_leaf> corners;
		for (float& number : corners)
		{
			number = reader.read_f32();
			if (!(number >= 0.0f && number <= 1.0f)) throw FormatError("A tree has a leaf outside of its texture");
		}
		// their second number counts from below
		const auto [left, right] = std::minmax(corners[0], corners[2]);
		const auto [bottom, top] = std::minmax(corners[1], corners[5]);
		tree.atlas_leaves.push_back({.left = left, .top = 1.0f - top, .right = right, .bottom = 1.0f - bottom});
	}
}
} // namespace

float SptTree::Curve::get(float x) const
{
	if (points.empty()) return min;
	float y = points.back().y;
	if (x <= points.front().x) y = points.front().y;
	else
	{
		for (std::size_t i = 0; i + 1 < points.size(); i++)
		{
			const Point& a = points[i];
			const Point& b = points[i + 1];
			if (x > b.x) continue;
			// a cubic Bezier curve in both numbers; the middle points are on the directions of the ends
			const auto get_part = [](float t, float p0, float p1, float p2, float p3)
			{
				const float s = 1.0f - t;
				return s * s * s * p0 + 3.0f * s * s * t * p1 + 3.0f * s * t * t * p2 + t * t * t * p3;
			};
			float low = 0.0f;
			float high = 1.0f;
			for (int step = 0; step < 20; step++)
			{
				const float middle = (low + high) / 2.0f;
				(get_part(middle, a.x, a.x + a.direction_x * a.reach, b.x - b.direction_x * b.reach, b.x) < x ? low : high) = middle;
			}
			y = get_part(low, a.y, a.y + a.direction_y * a.reach, b.y - b.direction_y * b.reach, b.y);
			break;
		}
	}
	return min + (max - min) * y;
}

SptTree read_spt(std::span<const std::byte> data)
{
	constexpr uint32_t start_id = 1000;
	constexpr uint32_t end_id = 1001;
	constexpr uint32_t level_id = 1016;
	constexpr uint32_t leaf_id = 1007;
	ByteReader reader(data);
	if (reader.read_u32() != start_id || reader.read_string() != file_start) throw FormatError("The data is not a SpeedTree file");
	SptTree tree;
	for (uint32_t id = reader.read_u32(); id != end_id; id = reader.read_u32())
	{
		const std::optional<Kind> kind = find_kind(id);
		if (!kind) throw FormatError(std::format("A tree has the unknown value {}", id));
		if (id == level_id) tree.levels.emplace_back();
		if (id == leaf_id) tree.leaves.emplace_back();
		std::string text;
		std::array<float, 3> numbers{};
		uint32_t integer = 0;
		if (*kind == Kind::Text) text = reader.read_string();
		else if (*kind == Kind::Flag) reader.read_u8();
		else if (*kind == Kind::Number && (id == 6008 || id == 6009)) integer = reader.read_u32();
		else if (*kind == Kind::Number) numbers[0] = reader.read_f32();
		else if (*kind == Kind::Vector)
		{
			for (float& number : numbers) number = reader.read_f32();
		}
		if (!std::ranges::all_of(numbers, [](float number) { return std::isfinite(number); })) throw FormatError("A tree has a value that isn't a number");

		if (id == 2000) tree.bark_texture = text;
		if (id >= 4000 && id < 5000 && !tree.leaves.empty())
		{
			SptTree::Leaf& leaf = tree.leaves.back();
			if (id == 4003) leaf.texture = text;
			else if (id == 4004) leaf.origin = {numbers[0], numbers[1]};
			else if (id == 4005) leaf.size = {numbers[0], numbers[1]};
		}
		if (id < 6000) continue;
		if (tree.levels.empty()) throw FormatError("A tree has a value of a branch outside of one");
		SptTree::Level& level = tree.levels.back();
		switch (id)
		{
			case 6000: level.disturbance = read_curve(text); break;
			case 6001: level.gravity = read_curve(text); break;
			case 6004: level.length = read_curve(text); break;
			case 6005: level.radius = read_curve(text); break;
			case 6006: level.radius_scale = read_curve(text); break;
			case 6007: level.start_angle = read_curve(text); break;
			case 6008: level.side_count = std::clamp(integer, 3u, 32u); break;
			case 6009: level.segment_count = std::clamp(integer, 1u, 64u); break;
			case 6010: level.first_child = numbers[0]; break;
			case 6011: level.last_child = numbers[0]; break;
			case 6012: level.child_count = numbers[0]; break;
			default: break;
		}
	}
	if (tree.levels.empty()) throw FormatError("A tree has no trunk");
	read_atlas(data, tree);
	return tree;
}
} // namespace formats
