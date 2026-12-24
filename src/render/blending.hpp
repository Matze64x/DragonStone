#pragma once

#include <vulkan/vulkan.hpp>

namespace render
{
// For what takes colors away from those behind it, after a pipeline is bound: the shader returns how much of each is lost.
inline constexpr vk::ColorBlendEquationEXT filter_equation{vk::BlendFactor::eZero, vk::BlendFactor::eOneMinusSrcColor, vk::BlendOp::eAdd, vk::BlendFactor::eZero, vk::BlendFactor::eOne, vk::BlendOp::eAdd};
} // namespace render
