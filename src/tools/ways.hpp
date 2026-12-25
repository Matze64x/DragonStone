#pragma once

#include <string_view>

#include "formats/game_files.hpp"

// Walks, jumps, falls and swims through each level whose name contains the text, from all places where players arrive, and tells which doors, things and people they can't
// get to. It is generous: every lock can be opened, and what the story moves is out of the way in the end.
void find_ways(const formats::GameFiles& files, std::string_view text);
