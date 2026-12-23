#pragma once

#include <cstdint>

#include "formats/spt.hpp"
#include "model/model.hpp"
#include "model/texture_cache.hpp"

namespace world
{
// Grows a tree. The same seed gives the same one. The size is in meters, what the tree's lengths are relative to.
model::Model build_tree(const formats::SptTree& tree, float size, uint32_t seed, model::TextureCache& textures);
} // namespace world
