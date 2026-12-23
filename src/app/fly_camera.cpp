#include "app/fly_camera.hpp"

#include <algorithm>
#include <cmath>

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

namespace app
{
namespace
{
constexpr float vertical_field_of_view = 1.0f;
constexpr float near_distance = 0.2f;
constexpr float far_distance = 6000.0f;
// just short of looking straight up or down, where the direction would be undefined
constexpr float max_pitch = 1.55f;
constexpr glm::vec3 up(0.0f, 0.0f, 1.0f);
} // namespace

void FlyCamera::turn(glm::vec2 radians)
{
	yaw += radians.x;
	pitch = std::clamp(pitch + radians.y, -max_pitch, max_pitch);
}

void FlyCamera::move(glm::vec3 distance)
{
	position += get_right() * distance.x + get_forward() * distance.y + up * distance.z;
}

glm::mat4 FlyCamera::get_view_projection(float aspect_ratio) const
{
	return glm::perspectiveRH_ZO(vertical_field_of_view, aspect_ratio, near_distance, far_distance) * glm::lookAtRH(position, position + get_forward(), up);
}

glm::vec3 FlyCamera::get_forward() const
{
	return {std::cos(pitch) * std::sin(yaw), std::cos(pitch) * std::cos(yaw), std::sin(pitch)};
}

glm::vec3 FlyCamera::get_right() const
{
	return {std::cos(yaw), -std::sin(yaw), 0.0f};
}
} // namespace app
