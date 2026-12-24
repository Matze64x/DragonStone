#pragma once

// only for the sources of this library, after <Jolt/Jolt.h>

#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <glm/glm.hpp>

namespace sim
{
constexpr JPH::ObjectLayer solid_layer = 0;
// what only characters collide with
constexpr JPH::ObjectLayer barrier_layer = 1;
// what can only be asked for
constexpr JPH::ObjectLayer water_layer = 2;
constexpr JPH::uint layer_count = 3;

inline JPH::Vec3 to_jolt(glm::vec3 vector)
{
	return {vector.x, vector.y, vector.z};
}

inline glm::vec3 to_glm(JPH::Vec3 vector)
{
	return {vector.GetX(), vector.GetY(), vector.GetZ()};
}
} // namespace sim
