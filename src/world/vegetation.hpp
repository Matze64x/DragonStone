#pragma once

#include "formats/game_files.hpp"
#include "model/texture_cache.hpp"
#include "world/level.hpp"

namespace world
{
// Both add to the level what its files tell, and to its problems what is missing.
void add_trees(const formats::GameFiles& files, model::TextureCache& textures, Level& level);
void add_grass(const formats::GameFiles& files, model::TextureCache& textures, Level& level);
} // namespace world
