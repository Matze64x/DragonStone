#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace formats
{
// The description of a tree by SpeedTree (see docs/formats/spt.md), from which its library grows many different ones.
struct SptTree
{
	// A curve over a part of a branch, from 0 to 1. Its result is between two values, and may differ by the variance.
	struct Curve
	{
		struct Point
		{
			float x = 0.0f;
			float y = 0.0f;
			// the direction of the curve there, and how far it follows it
			float direction_x = 1.0f;
			float direction_y = 0.0f;
			float reach = 0.0f;
		};

		float min = 0.0f;
		float max = 0.0f;
		float variance = 0.0f;
		std::vector<Point> points;

		// without the variance
		float get(float x) const;
	};
	// Branches that grow from the same kind of parent. Lengths are relative to the size of the tree. Curves are over the place on the parent, if
	// nothing else is told.
	struct Level
	{
		// how crooked they are, over the branch itself
		Curve disturbance;
		// how much they turn upwards, over the branch itself
		Curve gravity;
		Curve length;
		Curve radius;
		// over the branch itself
		Curve radius_scale;
		// between them and the direction of the parent, in degrees
		Curve start_angle;
		uint32_t side_count = 3;
		uint32_t segment_count = 1;
		// where the first and the last child are
		float first_child = 0.0f;
		float last_child = 1.0f;
		// how many children they have
		float child_count = 0.0f;
	};
	struct Leaf
	{
		std::string texture;
		// of the picture, where the branch is
		std::array<float, 2> origin{0.5f, 0.5f};
		// relative to the size of the tree
		std::array<float, 2> size{};
	};
	// a part of the atlas, from the upper left corner
	struct Rectangle
	{
		float left = 0.0f;
		float top = 0.0f;
		float right = 1.0f;
		float bottom = 1.0f;
	};

	std::string bark_texture;
	// from the trunk to the smallest ones; the last level only stands for leaves
	std::vector<Level> levels;
	std::vector<Leaf> leaves;
	// where each of the leaves is in a texture that many trees have in common; may be empty
	std::string atlas;
	std::vector<Rectangle> atlas_leaves;
};

// throws a FormatError if the data isn't valid
SptTree read_spt(std::span<const std::byte> data);
} // namespace formats
