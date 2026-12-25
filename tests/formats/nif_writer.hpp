#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "formats/gamebryo_writer.hpp"

constexpr uint32_t nothing = 0xffffffff;

// Collects the blocks of a file for tests. Blocks refer to each other by the numbers that add() returns, or -1.
class NifWriter
{
public:
	uint32_t add(const std::string& type, std::vector<std::byte> data);
	uint32_t add_string(const std::string& text);
	std::vector<std::byte> finish() const;

	uint32_t add_node(const std::string& name, const std::vector<uint32_t>& children, std::vector<float> translation = {0.0f, 0.0f, 0.0f}, uint32_t flags = 0, uint32_t controller = nothing);
	// moves a node all the time, as the interpolator tells
	uint32_t add_transform_controller(uint32_t interpolator, float stop_time);
	// a square of two triangles, with normals, tangents and texture coordinates; black if it has colors
	uint32_t add_square_data(bool has_colors = false);
	uint32_t add_mesh(const std::string& name, uint32_t data, uint32_t skin, const std::vector<uint32_t>& properties);
	// an animation with a track for each node, which belongs to the interpolator
	uint32_t add_sequence(const std::string& name, const std::vector<std::pair<std::string, uint32_t>>& tracks, float stop_time);
	// the control points move the node along the first axis, from 0 to 100
	uint32_t add_spline(const std::vector<int16_t>& points, float stop_time);

private:
	std::vector<TestBlock> blocks;
	std::vector<std::string> strings;

	void append_placed(std::vector<std::byte>& data, const std::string& name, uint32_t flags, const std::vector<float>& translation, const std::vector<uint32_t>& properties, uint32_t controller = nothing);
};

void append_floats(std::vector<std::byte>& data, const std::vector<float>& values);
// no rotation, no translation, a scale of 1
void append_identity(std::vector<std::byte>& data);
