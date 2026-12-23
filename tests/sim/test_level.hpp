#pragma once

#include <glm/gtc/matrix_transform.hpp>

#include "sim/geometry.hpp"

// with its lower side at the origin
inline sim::SolidMesh make_box(glm::vec3 size)
{
	sim::SolidMesh box;
	for (int i = 0; i < 8; i++) box.vertices.push_back(glm::vec3((i & 1 ? 0.5f : -0.5f) * size.x, (i & 2 ? 0.5f : -0.5f) * size.y, i & 4 ? size.z : 0.0f));
	box.indices = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
	return box;
}

// a floor of 40 x 40 meters whose surface is at 0, with boxes on it
struct TestLevel : sim::Geometry
{
	TestLevel()
	{
		meshes.push_back(make_box({40.0f, 40.0f, 1.0f}));
		placements.push_back({.mesh = 0, .transform = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -1.0f))});
	}

	void add_box(glm::vec3 size, glm::vec3 position)
	{
		meshes.push_back(make_box(size));
		placements.push_back({.mesh = meshes.size() - 1, .transform = glm::translate(glm::mat4(1.0f), position)});
	}
};
