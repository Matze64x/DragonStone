#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

#include "model/model.hpp"
#include "vkte/engine.hpp"

namespace render
{
enum class ColorSpace : uint8_t
{
	// colors, which the GPU decodes when it reads them
	Srgb,
	// numbers, such as those of normals
	Linear
};

// for shaders, with the levels that the texture has
vkte::ImageHandle add_texture(vkte::Engine& engine, const std::string& name, const model::Texture& texture, ColorSpace color_space);
// For one with four bytes per pixel and a single level. The GPU has to be idle.
void replace_pixels(vkte::Engine& engine, vkte::ImageHandle texture, uint32_t width, uint32_t height, std::span<const std::byte> pixels);
} // namespace render
