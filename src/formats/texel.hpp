#pragma once

#include <array>

#include "formats/nif.hpp"

namespace formats
{
// The color of the pixel at these coordinates, which repeat after 1: red, green, blue and alpha from 0 to 1. For the few places where the CPU has to know it; not for
// cubes. All zero if there are no pixels.
std::array<float, 4> read_texel(const NifPixels& pixels, float u, float v);
} // namespace formats
