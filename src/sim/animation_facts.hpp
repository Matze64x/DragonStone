#pragma once

#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "model/animation.hpp"

namespace sim
{
// What the simulation has to know about an animation; all times are in seconds.
struct AnimationFacts
{
	float seconds = 0.0f;
	// when a weapon hits
	std::vector<float> blows;
	// when a spell leaves the hands
	std::vector<float> casts;
	// how fast the character moves forwards from a time on, in meters per second
	std::vector<std::pair<float, float>> speeds;

	float get_speed(float time) const;
};

// by the names of the animations in lower case
using AnimationTimes = std::unordered_map<std::string, AnimationFacts>;

AnimationFacts read_animation_facts(float seconds, std::span<const model::Animation::Event> events);
AnimationTimes read_animation_times(const std::vector<model::Animation>& animations);
} // namespace sim
