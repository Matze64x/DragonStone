#pragma once

#include <cstddef>
#include <span>

#include "formats/nif.hpp"

namespace formats
{
// The largest level of a picture in a DDS file, as the interface of the game has them. Throws a FormatError if it isn't valid or of another kind.
NifPixels read_dds(std::span<const std::byte> data);
} // namespace formats
