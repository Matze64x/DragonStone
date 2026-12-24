#pragma once

// for the functions that the scripts can call; only for the .cpp files of this library
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#include <glm/glm.hpp>

#include "sim/characters.hpp"
#include "sim/script_host.hpp"

namespace sim
{
// to a place that a character walks to
inline constexpr float close_enough = 0.1f;

inline float get_horizontal_distance(glm::vec3 a, glm::vec3 b)
{
	return glm::distance(glm::vec2(a), glm::vec2(b));
}

inline float get_turn(float from, float to)
{
	return std::remainder(to - from, 2.0f * std::numbers::pi_v<float>);
}

inline float get_yaw(glm::vec3 direction)
{
	return std::atan2(direction.x, direction.y);
}

inline double get_number(std::span<const ScriptValue> arguments, std::size_t index)
{
	if (index < arguments.size())
	{
		if (const double* const number = std::get_if<double>(&arguments[index]); number && std::isfinite(*number)) return *number;
	}
	throw std::runtime_error(std::format("argument {} has to be a number", index + 1));
}

inline double get_number(std::span<const ScriptValue> arguments, std::size_t index, double fallback)
{
	return index < arguments.size() ? get_number(arguments, index) : fallback;
}

inline CharacterId get_id(std::span<const ScriptValue> arguments, std::size_t index)
{
	return CharacterId(std::clamp(get_number(arguments, index), -1.0, 1.0e9));
}

inline std::string get_text(std::span<const ScriptValue> arguments, std::size_t index)
{
	if (index < arguments.size())
	{
		if (const std::string* const text = std::get_if<std::string>(&arguments[index])) return *text;
	}
	throw std::runtime_error(std::format("argument {} has to be a text", index + 1));
}

inline glm::vec3 get_position(std::span<const ScriptValue> arguments, std::size_t index)
{
	return {float(get_number(arguments, index)), float(get_number(arguments, index + 1)), float(get_number(arguments, index + 2))};
}

inline ScriptHost::Result give(ScriptValue value)
{
	return {.values = {std::move(value)}};
}

inline ScriptHost::Result give(glm::vec3 position)
{
	return {.values = {double(position.x), double(position.y), double(position.z)}};
}
} // namespace sim
