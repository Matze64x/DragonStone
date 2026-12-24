#include "sim/animation_facts.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>

#include "formats/text.hpp"

namespace sim
{
float AnimationFacts::get_speed(float time) const
{
	float speed = 0.0f;
	for (const auto& [start, next_speed] : speeds)
	{
		if (start <= time) speed = next_speed;
	}
	return speed;
}

AnimationFacts read_animation_facts(float seconds, std::span<const model::Animation::Event> events)
{
	constexpr float max_speed = 20.0f;
	AnimationFacts facts{.seconds = seconds};
	for (const model::Animation::Event& event : events)
	{
		std::string text = formats::to_lower(event.text);
		// some numbers were written with a comma
		std::ranges::replace(text, ',', '.');
		if (text.starts_with("hit")) facts.blows.push_back(event.time);
		else if (text == "cast") facts.casts.push_back(event.time);
		else if (text.starts_with("v="))
		{
			float speed = 0.0f;
			const std::string_view number = std::string_view(text).substr(2);
			if (std::from_chars(number.data(), number.data() + number.size(), speed).ec == std::errc() && std::isfinite(speed)) facts.speeds.emplace_back(event.time, std::clamp(speed, -max_speed, max_speed));
		}
	}
	std::ranges::sort(facts.blows);
	std::ranges::sort(facts.casts);
	std::ranges::stable_sort(facts.speeds, {}, &std::pair<float, float>::first);
	return facts;
}

AnimationTimes read_animation_times(const std::vector<model::Animation>& animations)
{
	AnimationTimes times;
	for (const model::Animation& animation : animations) times.try_emplace(formats::to_lower(animation.get_name()), read_animation_facts(animation.get_duration(), animation.get_events()));
	return times;
}
} // namespace sim
