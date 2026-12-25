#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "formats/nif.hpp"
#include "model/model.hpp"

namespace model
{
// How the nodes of a model move. It finds them by name, so that it fits every model with a similar skeleton.
class Animation
{
public:
	// what happens at a certain time, such as a step or the hit of a weapon
	struct Event
	{
		float time = 0.0f;
		std::string text;
	};

	// throws a FormatError if the sequence refers to something that isn't there
	Animation(const formats::NifFile& file, const formats::NifSequence& sequence);

	const std::string& get_name() const { return name; }
	// in seconds, at least 0
	float get_duration() const { return stop_time - start_time; }
	bool is_repeated() const { return cycle != formats::NifCycle::Clamp; }
	// their times count from the start
	std::span<const Event> get_events() const { return events; }
	// the node that moves with the whole character
	const std::string& get_movement_node() const { return movement_node; }

	// which node each track belongs to, for apply()
	std::vector<std::optional<uint32_t>> find_nodes(const Model& model) const;
	// Changes the poses of the nodes to those at a time since the start, which goes on after the end as the animation is repeated.
	void apply(float seconds, std::span<const std::optional<uint32_t>> nodes, std::span<Pose> poses) const;

private:
	struct Spline
	{
		formats::NifTransformSpline curves;
		std::shared_ptr<const std::vector<int16_t>> points;
		uint32_t point_count = 0;
	};
	struct Keys
	{
		formats::NifPose pose;
		formats::NifTransformKeys keys;
	};
	struct Track
	{
		std::string node;
		std::variant<Spline, Keys> curves;
	};

	std::string name;
	std::string movement_node;
	formats::NifCycle cycle = formats::NifCycle::Loop;
	float start_time = 0.0f;
	float stop_time = 0.0f;
	float frequency = 1.0f;
	std::vector<Track> tracks;
	std::vector<Event> events;

	static void apply(const Spline& spline, float time, Pose& pose);
	static void apply(const Keys& keys, float time, Pose& pose);
};

// all animations of a file, in their order
std::vector<Animation> read_animations(const formats::NifFile& file);
// How the nodes of a file move all the time without being told to, such as the sails of a mill. One for each length, as they are repeated on their own.
std::vector<Animation> read_own_movements(const formats::NifFile& file);
} // namespace model
