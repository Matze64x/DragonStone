#pragma once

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
	glm::mat4 get_view_projection(float aspect_ratio) const;

private:
	glm::vec3 get_forward() const;
	glm::vec3 get_right() const;
};
} // namespace app
