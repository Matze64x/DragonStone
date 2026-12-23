#pragma once

#include <memory>

#include "sim/collision.hpp"
#include "world/level.hpp"

namespace sim
{
// of everything in a level that one can't walk through as it is at the beginning
std::unique_ptr<Collision> build_collision(const world::Level& level);
} // namespace sim
