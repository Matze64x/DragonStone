#include "formats/nif_writer.hpp"

#include <bit>
#include <utility>

#include "formats/byte_writer.hpp"

namespace
{
constexpr float missing_value = -3.402823466e+38f;

void append_references(std::vector<std::byte>& data, const std::vector<uint32_t>& references)
{
	append_u32(data, references.size());
	for (const uint32_t reference : references) append_u32(data, reference);
}
} // namespace

void append_floats(std::vector<std::byte>& data, const std::vector<float>& values)
{
	for (const float value : values) append_u32(data, std::bit_cast<uint32_t>(value));
}

void append_identity(std::vector<std::byte>& data)
{
	append_floats(data, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
}

uint32_t NifWriter::add(const std::string& type, std::vector<std::byte> data)
{
	blocks.push_back({type, std::move(data)});
	return uint32_t(blocks.size() - 1);
}

uint32_t NifWriter::add_string(const std::string& text)
{
	strings.push_back(text);
	return uint32_t(strings.size() - 1);
}

std::vector<std::byte> NifWriter::finish() const
{
	return make_gamebryo_file(blocks, strings);
}

void NifWriter::append_placed(std::vector<std::byte>& data, const std::string& name, uint32_t flags, const std::vector<float>& translation, const std::vector<uint32_t>& properties, uint32_t controller)
{
	append_u32(data, add_string(name));
	append_references(data, {});
	append_u32(data, controller);
	append_u16(data, flags);
	append_floats(data, translation);
	append_floats(data, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f});
	append_references(data, properties);
	append_u32(data, nothing);
}

uint32_t NifWriter::add_node(const std::string& name, const std::vector<uint32_t>& children, std::vector<float> translation, uint32_t flags, uint32_t controller)
{
	std::vector<std::byte> data;
	append_placed(data, name, flags, translation, {}, controller);
	append_references(data, children);
	append_references(data, {});
	return add("NiNode", data);
}

uint32_t NifWriter::add_transform_controller(uint32_t interpolator, float stop_time)
{
	std::vector<std::byte> data;
	append_u32(data, nothing);
	// active, from the beginning again and again
	append_u16(data, 8);
	append_floats(data, {1.0f, 0.0f, 0.0f, stop_time});
	append_u32(data, nothing);
	append_u32(data, interpolator);
	return add("NiTransformController", data);
}

uint32_t NifWriter::add_square_data(bool has_colors)
{
	const std::vector<std::vector<float>> positions{{0.0f, 0.0f, 0.0f}, {10.0f, 0.0f, 0.0f}, {10.0f, 10.0f, 0.0f}, {0.0f, 10.0f, 0.0f}};
	const auto repeat = [](std::vector<std::byte>& data, const std::vector<float>& values)
	{
		for (int i = 0; i < 4; i++) append_floats(data, values);
	};
	std::vector<std::byte> data;
	append_u32(data, 0);
	append_u16(data, positions.size());
	append_u16(data, 0);
	append_u8(data, 1);
	for (const std::vector<float>& position : positions) append_floats(data, position);
	// one set of texture coordinates, and tangents
	append_u16(data, 0x1001);
	append_u8(data, 1);
	repeat(data, {0.0f, 0.0f, 1.0f});
	repeat(data, {1.0f, 0.0f, 0.0f});
	repeat(data, {0.0f, -1.0f, 0.0f});
	append_u8(data, 0);
	append_floats(data, {5.0f, 5.0f, 0.0f, 8.0f});
	append_u16(data, 0);
	append_floats(data, {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
	append_u8(data, has_colors ? 1 : 0);
	if (has_colors) repeat(data, {0.0f, 0.0f, 0.0f, 0.0f});
	repeat(data, {0.25f, 0.75f});
	append_u16(data, 0);
	append_u32(data, nothing);
	append_u16(data, 2);
	append_u32(data, 6);
	append_u8(data, 1);
	for (const std::size_t index : {0, 1, 2, 0, 2, 3}) append_u16(data, index);
	append_u16(data, 0);
	return add("NiTriShapeData", data);
}

uint32_t NifWriter::add_mesh(const std::string& name, uint32_t mesh_data, uint32_t skin, const std::vector<uint32_t>& properties)
{
	std::vector<std::byte> data;
	append_placed(data, name, 0, {0.0f, 0.0f, 0.0f}, properties);
	append_u32(data, mesh_data);
	append_u32(data, skin);
	append_u32(data, 0);
	append_u32(data, nothing);
	append_u8(data, 0);
	return add("NiTriShape", data);
}

uint32_t NifWriter::add_sequence(const std::string& name, const std::vector<std::pair<std::string, uint32_t>>& tracks, float stop_time)
{
	std::vector<std::byte> data;
	append_u32(data, add_string(name));
	append_u32(data, 0);
	append_u32(data, nothing);
	append_u32(data, tracks.size());
	append_u32(data, 1);
	for (const auto& [node, interpolator] : tracks)
	{
		append_u32(data, interpolator);
		append_u32(data, nothing);
		append_u32(data, add_string(node));
		for (int i = 0; i < 4; i++) append_u32(data, nothing);
	}
	append_floats(data, {1.0f});
	append_u32(data, nothing);
	// played once
	append_u32(data, 2);
	append_floats(data, {1.0f, 0.0f, stop_time});
	append_u32(data, nothing);
	append_u32(data, nothing);
	append_u32(data, 0);
	return add("NiControllerSequence", data);
}

uint32_t NifWriter::add_spline(const std::vector<int16_t>& points, float stop_time)
{
	std::vector<std::byte> basis;
	append_u32(basis, points.size());
	const uint32_t basis_block = add("NiBSplineBasisData", basis);
	std::vector<std::byte> point_data;
	append_u32(point_data, 0);
	append_u32(point_data, points.size() * 3);
	for (const int16_t point : points)
	{
		append_u16(point_data, uint16_t(point));
		// the middle of the range, which is 0
		append_u16(point_data, uint16_t(-32767));
		append_u16(point_data, uint16_t(-32767));
	}
	const uint32_t point_block = add("NiBSplineData", point_data);
	std::vector<std::byte> data;
	append_floats(data, {0.0f, stop_time});
	append_u32(data, point_block);
	append_u32(data, basis_block);
	append_floats(data, {missing_value, missing_value, missing_value, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
	append_u32(data, 0);
	append_u32(data, 0xffff);
	append_u32(data, 0xffff);
	append_floats(data, {50.0f, 50.0f, 0.0f, 0.0f, 0.0f, 0.0f});
	return add("NiBSplineCompTransformInterpolator", data);
}
