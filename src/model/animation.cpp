#include "model/animation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>
#include <unordered_map>
#include <utility>

#include <glm/gtc/type_ptr.hpp>

#include "formats/error.hpp"

namespace model
{
namespace
{
constexpr std::size_t spline_degree = 3;

// of quaternions, the files have w first
glm::quat to_quat(const formats::Float4& value)
{
	return glm::quat(value[0], value[1], value[2], value[3]);
}

void set_pose(const formats::NifPose& source, Pose& pose)
{
	if (source.translation) pose.translation = glm::make_vec3(source.translation->data());
	if (source.rotation) pose.rotation = glm::normalize(to_quat(*source.rotation));
	if (source.scale) pose.scale = *source.scale;
}

// Which control points matter at a time from 0 to 1, and how much. The curve starts at the first point and ends at the last one.
struct SplineWeights
{
	std::size_t first_point = 0;
	std::array<float, spline_degree + 1> weights{};
};

SplineWeights find_spline_weights(float time, std::size_t point_count)
{
	const std::size_t span_count = point_count - spline_degree;
	const float position = std::clamp(time, 0.0f, 1.0f) * float(span_count);
	const std::size_t span = std::min(std::size_t(position), span_count - 1);
	// the knots are whole numbers, of which the first and the last one are repeated
	const auto get_knot = [&](std::size_t i) { return float(std::clamp(int64_t(i) - int64_t(spline_degree), int64_t(0), int64_t(span_count))); };
	SplineWeights result{.first_point = span, .weights = {1.0f}};
	// from the constant curve up to that of the third degree
	std::array<float, spline_degree + 1> left{};
	std::array<float, spline_degree + 1> right{};
	const std::size_t knot = span + spline_degree;
	for (std::size_t degree = 1; degree <= spline_degree; degree++)
	{
		left[degree] = position - get_knot(knot + 1 - degree);
		right[degree] = get_knot(knot + degree) - position;
		float saved = 0.0f;
		for (std::size_t i = 0; i < degree; i++)
		{
			const float part = result.weights[i] / (right[i + 1] + left[degree - i]);
			result.weights[i] = saved + right[i + 1] * part;
			saved = left[degree - i] * part;
		}
		result.weights[degree] = saved;
	}
	return result;
}

template<std::size_t N>
std::array<float, N> sample(const formats::NifTransformSpline::Curve& curve, std::span<const int16_t> points, const SplineWeights& weights)
{
	std::array<float, N> value{};
	for (std::size_t i = 0; i < weights.weights.size(); i++)
	{
		for (std::size_t j = 0; j < N; j++) value[j] += weights.weights[i] * float(points[curve.first_point + (weights.first_point + i) * N + j]);
	}
	for (float& number : value) number = curve.offset + number / 32767.0f * curve.half_range;
	return value;
}

template<class T>
T to_value(const std::conditional_t<std::is_same_v<T, float>, float, formats::Float3>& value)
{
	if constexpr (std::is_same_v<T, float>) return value;
	else return glm::make_vec3(value.data());
}

// the last key before the time, and how far the time is between it and the next one
template<class Key>
std::pair<std::size_t, float> find_key(const std::vector<Key>& keys, float time)
{
	const auto next = std::ranges::upper_bound(keys, time, {}, &Key::time);
	if (next == keys.begin()) return {0, 0.0f};
	const std::size_t index = std::size_t(next - keys.begin()) - 1;
	if (next == keys.end()) return {index, 0.0f};
	return {index, (time - keys[index].time) / (next->time - keys[index].time)};
}

template<class T, class Stored>
T sample(const formats::NifTransformKeys::Keys<Stored>& keys, float time)
{
	using Kind = formats::NifTransformKeys::Kind;
	const auto [index, part] = find_key(keys.keys, time);
	const T first = to_value<T>(keys.keys[index].value);
	if (part == 0.0f || keys.kind == Kind::Constant) return first;
	const T second = to_value<T>(keys.keys[index + 1].value);
	if (keys.kind != Kind::Quadratic) return first + (second - first) * part;
	const float square = part * part;
	const float cube = square * part;
	return first * (2.0f * cube - 3.0f * square + 1.0f) + second * (3.0f * square - 2.0f * cube) + to_value<T>(keys.keys[index].backward) * (cube - 2.0f * square + part) + to_value<T>(keys.keys[index + 1].forward) * (cube - square);
}

template<class T>
bool is_ordered(const formats::NifTransformKeys::Keys<T>& keys)
{
	return std::ranges::all_of(keys.keys, [](float time) { return std::isfinite(time); }, &formats::NifTransformKeys::Key<T>::time) && std::ranges::is_sorted(keys.keys, {}, &formats::NifTransformKeys::Key<T>::time);
}

void check_curve(const std::optional<formats::NifTransformSpline::Curve>& curve, std::size_t value_count, uint32_t point_count, std::size_t available)
{
	if (curve && curve->first_point + std::size_t(point_count) * value_count > available) throw formats::FormatError("An animation has a curve with too few points");
}
} // namespace

Animation::Animation(const formats::NifFile& file, const formats::NifSequence& sequence) : name(sequence.name), movement_node(sequence.movement_node), cycle(sequence.cycle), start_time(sequence.start_time), stop_time(std::max(sequence.stop_time, sequence.start_time)), frequency(sequence.frequency)
{
	// most tracks share theirs
	std::unordered_map<uint32_t, std::shared_ptr<const std::vector<int16_t>>> all_points;
	for (const formats::NifSequence::Track& track : sequence.tracks)
	{
		if (const formats::NifTransformSpline* const curves = file.find<formats::NifTransformSpline>(track.interpolator))
		{
			Spline spline{.curves = *curves, .points = nullptr, .point_count = 0};
			if (curves->translation || curves->rotation || curves->scale)
			{
				const formats::NifSplinePoints* const points = file.find<formats::NifSplinePoints>(curves->points);
				const formats::NifSplineBasis* const basis = file.find<formats::NifSplineBasis>(curves->basis);
				if (!points || !basis || basis->point_count <= spline_degree) throw formats::FormatError("An animation has a curve without points");
				check_curve(curves->translation, 3, basis->point_count, points->points.size());
				check_curve(curves->rotation, 4, basis->point_count, points->points.size());
				check_curve(curves->scale, 1, basis->point_count, points->points.size());
				std::shared_ptr<const std::vector<int16_t>>& shared = all_points[curves->points];
				if (!shared) shared = std::make_shared<const std::vector<int16_t>>(points->points);
				spline.points = shared;
				spline.point_count = basis->point_count;
			}
			tracks.push_back({.node = track.node, .curves = std::move(spline)});
		}
		else if (const formats::NifTransformInterpolator* const interpolator = file.find<formats::NifTransformInterpolator>(track.interpolator))
		{
			Keys keys{.pose = interpolator->pose, .keys = {}};
			if (const formats::NifTransformKeys* const found = file.find<formats::NifTransformKeys>(interpolator->keys)) keys.keys = *found;
			if (!is_ordered(keys.keys.rotations) || !is_ordered(keys.keys.translations) || !is_ordered(keys.keys.scales) || !std::ranges::all_of(keys.keys.angles, is_ordered<float>)) throw formats::FormatError("An animation has keys that go back in time");
			tracks.push_back({.node = track.node, .curves = std::move(keys)});
		}
		// others change materials and the like
	}
	if (const formats::NifTextKeys* const text = file.find<formats::NifTextKeys>(sequence.text_keys))
	{
		for (const formats::NifTextKeys::Key& key : text->keys) events.push_back({.time = key.time - start_time, .text = key.text});
	}
}

std::vector<std::optional<uint32_t>> Animation::find_nodes(const Model& model) const
{
	std::vector<std::optional<uint32_t>> nodes;
	nodes.reserve(tracks.size());
	for (const Track& track : tracks) nodes.push_back(model.find_node(track.node));
	return nodes;
}

void Animation::apply(float seconds, std::span<const std::optional<uint32_t>> nodes, std::span<Pose> poses) const
{
	const float duration = get_duration();
	float time = std::max(seconds * frequency, 0.0f);
	if (duration <= 0.0f) time = 0.0f;
	else if (cycle == formats::NifCycle::Loop) time = std::fmod(time, duration);
	else if (cycle == formats::NifCycle::Reverse)
	{
		time = std::fmod(time, 2.0f * duration);
		if (time > duration) time = 2.0f * duration - time;
	}
	else time = std::min(time, duration);
	time += start_time;
	for (std::size_t i = 0; i < tracks.size(); i++)
	{
		if (nodes[i]) std::visit([&](const auto& curves) { apply(curves, time, poses[*nodes[i]]); }, tracks[i].curves);
	}
}

void Animation::apply(const Spline& spline, float time, Pose& pose)
{
	const formats::NifTransformSpline& curves = spline.curves;
	set_pose(curves.pose, pose);
	if (!spline.points) return;
	const float duration = curves.stop_time - curves.start_time;
	const SplineWeights weights = find_spline_weights(duration > 0.0f ? (time - curves.start_time) / duration : 0.0f, spline.point_count);
	if (curves.translation) pose.translation = glm::make_vec3(sample<3>(*curves.translation, *spline.points, weights).data());
	if (curves.rotation) pose.rotation = glm::normalize(to_quat(sample<4>(*curves.rotation, *spline.points, weights)));
	if (curves.scale) pose.scale = sample<1>(*curves.scale, *spline.points, weights)[0];
}

void Animation::apply(const Keys& keys, float time, Pose& pose)
{
	set_pose(keys.pose, pose);
	if (!keys.keys.rotations.keys.empty())
	{
		const auto [index, part] = find_key(keys.keys.rotations.keys, time);
		pose.rotation = glm::normalize(to_quat(keys.keys.rotations.keys[index].value));
		if (part > 0.0f && keys.keys.rotations.kind != formats::NifTransformKeys::Kind::Constant) pose.rotation = glm::slerp(pose.rotation, glm::normalize(to_quat(keys.keys.rotations.keys[index + 1].value)), part);
	}
	else if (!std::ranges::all_of(keys.keys.angles, [](const auto& angles) { return angles.keys.empty(); }))
	{
		// first around the first axis
		pose.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		for (int i = 0; i < 3; i++)
		{
			const formats::NifTransformKeys::Keys<float>& angles = keys.keys.angles[std::size_t(i)];
			if (angles.keys.empty()) continue;
			glm::vec3 axis(0.0f);
			axis[i] = 1.0f;
			pose.rotation = glm::angleAxis(sample<float>(angles, time), axis) * pose.rotation;
		}
	}
	if (!keys.keys.translations.keys.empty()) pose.translation = sample<glm::vec3>(keys.keys.translations, time);
	if (!keys.keys.scales.keys.empty()) pose.scale = sample<float>(keys.keys.scales, time);
}

std::vector<Animation> read_animations(const formats::NifFile& file)
{
	std::vector<Animation> animations;
	for (const formats::NifBlock& block : file.blocks)
	{
		if (const formats::NifSequence* const sequence = std::get_if<formats::NifSequence>(&block)) animations.emplace_back(file, *sequence);
	}
	return animations;
}

std::vector<Animation> read_own_movements(const formats::NifFile& file)
{
	std::vector<formats::NifSequence> sequences;
	for (const formats::NifBlock& block : file.blocks)
	{
		const formats::NifNode* const node = std::get_if<formats::NifNode>(&block);
		const formats::NifController* const controller = node ? file.find<formats::NifController>(node->controller) : nullptr;
		if (!controller || controller->kind != formats::NifController::Kind::Transform || node->name.empty() || !(controller->stop_time > controller->start_time)) continue;
		// those that a sequence moves have the pose only
		const formats::NifTransformInterpolator* const interpolator = file.find<formats::NifTransformInterpolator>(controller->interpolator);
		if (interpolator ? !file.find<formats::NifTransformKeys>(interpolator->keys) : !file.find<formats::NifTransformSpline>(controller->interpolator)) continue;
		const auto fits = [&](const formats::NifSequence& sequence) { return sequence.cycle == controller->get_cycle() && sequence.frequency == controller->frequency && sequence.start_time == controller->start_time && sequence.stop_time == controller->stop_time; };
		auto sequence = std::ranges::find_if(sequences, fits);
		if (sequence == sequences.end()) sequence = sequences.insert(sequences.end(), formats::NifSequence{.name = "own movement", .cycle = controller->get_cycle(), .frequency = controller->frequency, .start_time = controller->start_time, .stop_time = controller->stop_time});
		sequence->tracks.push_back({.interpolator = controller->interpolator, .node = node->name});
	}
	std::vector<Animation> movements;
	for (const formats::NifSequence& sequence : sequences) movements.emplace_back(file, sequence);
	return movements;
}
} // namespace model
