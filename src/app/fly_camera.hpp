#pragma once

#include <optional>

#include <glm/glm.hpp>

namespace app
{
// Moves freely through a level.
class FlyCamera
{
public:
	glm::vec3 position{0.0f};
	// from the second axis to the right, and upwards, in radians
	float yaw = 0.0f;
	float pitch = 0.0f;

	void turn(glm::vec2 radians);
	// to the right, forwards and up, as seen from the camera
	void move(glm::vec3 distance);
	// The field of view is that of the original, in degrees across a picture of 4:3; wider ones show more at the sides.
	glm::mat4 get_view_projection(float aspect_ratio, std::optional<float> field_of_view = std::nullopt) const;

private:
	glm::vec3 get_forward() const;
	glm::vec3 get_right() const;
};
} // namespace app
