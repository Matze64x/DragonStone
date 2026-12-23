#pragma once

#include <algorithm>
#include <array>

#include <glm/glm.hpp>

namespace render
{
// what a camera sees
class Frustum
{
public:
	explicit Frustum(const glm::mat4& view_projection)
	{
		const glm::mat4 rows = glm::transpose(view_projection);
		planes = {rows[3] + rows[0], rows[3] - rows[0], rows[3] + rows[1], rows[3] - rows[1], rows[2], rows[3] - rows[2]};
		for (glm::vec4& plane : planes) plane /= glm::length(glm::vec3(plane));
	}

	bool touches_sphere(glm::vec3 center, float radius) const
	{
		return std::ranges::all_of(planes, [&](const glm::vec4& plane) { return glm::dot(glm::vec3(plane), center) + plane.w >= -radius; });
	}

private:
	// their first three numbers point inwards
	std::array<glm::vec4, 6> planes;
};
} // namespace render
