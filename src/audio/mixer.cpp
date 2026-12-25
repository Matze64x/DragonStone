#include "audio/mixer.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "formats/error.hpp"

namespace audio
{
namespace
{
constexpr float silence = -96.0f;
// nothing in the game goes deeper; protects from damaged data
constexpr std::size_t max_depth = 32;

float to_gain(float decibels)
{
	return decibels <= silence ? 0.0f : std::pow(10.0f, decibels / 20.0f);
}

float evaluate(const std::vector<formats::SoundAttenuation::Point>& curve, float x)
{
	if (curve.empty()) return 0.0f;
	if (x <= curve.front().x) return curve.front().y;
	for (std::size_t i = 1; i < curve.size(); i++)
	{
		if (x >= curve[i].x) continue;
		const float part = (x - curve[i - 1].x) / std::max(curve[i].x - curve[i - 1].x, 0.0001f);
		return curve[i - 1].y + (curve[i].y - curve[i - 1].y) * part;
	}
	return curve.back().y;
}
} // namespace

void Mixer::Fade::go_to(float new_target, float seconds)
{
	target = new_target;
	if (seconds <= 0.0f) value = target;
	else speed = std::abs(target - value) / seconds;
}

void Mixer::Fade::advance(float seconds)
{
	const float step = speed * seconds;
	value = value < target ? std::min(value + step, target) : std::max(value - step, target);
}

uint32_t Mixer::add_bank(std::vector<std::byte> data)
{
	auto bank = std::make_unique<Bank>();
	bank->data = std::move(data);
	bank->contents = formats::read_sound_bank(bank->data);
	const uint32_t id = bank->contents.id;
	if (banks.contains(id)) return id;
	for (const formats::SoundBank::Sound& sound : bank->contents.sounds) sounds.insert_or_assign(sound.id, Sound{.bank = id, .data = sound.data});
	formats::add_sound_objects(bank->contents, objects);
	banks.emplace(id, std::move(bank));
	return id;
}

void Mixer::remove_bank(uint32_t id)
{
	if (!banks.contains(id)) return;
	std::erase_if(voices, [&](const std::unique_ptr<Voice>& voice) { return voice->decoder && voice->bank == id; });
	banks.erase(id);
	// others may have the same sounds and objects
	sounds.clear();
	objects = {};
	for (const auto& [other_id, bank] : banks)
	{
		for (const formats::SoundBank::Sound& sound : bank->contents.sounds) sounds.insert_or_assign(sound.id, Sound{.bank = other_id, .data = sound.data});
		formats::add_sound_objects(bank->contents, objects);
	}
}

const formats::SoundNode* Mixer::find_node(uint32_t id) const
{
	const auto found = objects.nodes.find(id);
	return found == objects.nodes.end() ? nullptr : &found->second;
}

bool Mixer::is_below(uint32_t node, uint32_t ancestor) const
{
	for (std::size_t i = 0; i < max_depth && node != 0; i++)
	{
		if (node == ancestor) return true;
		const formats::SoundNode* const current = find_node(node);
		if (!current) return false;
		node = current->parent;
	}
	return false;
}

float Mixer::choose(const formats::SoundValue& value)
{
	if (value.max <= value.min) return value.min;
	return std::uniform_real_distribution<float>(value.min, value.max)(random);
}

bool Mixer::post(uint32_t event, Object object)
{
	const auto found = objects.events.find(event);
	if (found == objects.events.end()) return false;
	for (const uint32_t id : found->second)
	{
		const auto action = objects.actions.find(id);
		if (action == objects.actions.end()) continue;
		// A sound that begins later already belongs to those that can be stopped.
		if (action->second.delay_milliseconds == 0 || action->second.kind == formats::SoundAction::Kind::Play) act(action->second, object);
		else later_actions.push_back({.action = action->second, .object = object, .frames = uint64_t(action->second.delay_milliseconds) * sample_rate / 1000});
	}
	return true;
}

void Mixer::act(const formats::SoundAction& action, Object object)
{
	using Kind = formats::SoundAction::Kind;
	const float seconds = float(action.fade_milliseconds) / 1000.0f;
	const auto for_voices = [&](const auto& function)
	{
		for (const std::unique_ptr<Voice>& voice : voices)
		{
			if (action.is_for_object && voice->object != object) continue;
			// the sound itself may have another parent than what was played
			const auto belongs_to = [&](uint32_t node) { return is_below(voice->root, node) || (!voice->levels.empty() && is_below(voice->levels.back().node, node)); };
			if (action.target != 0 && !belongs_to(action.target)) continue;
			if (std::ranges::any_of(action.exceptions, belongs_to)) continue;
			function(*voice);
		}
	};
	switch (action.kind)
	{
		case Kind::Play:
		{
			auto voice = std::make_unique<Voice>();
			// what never ends doesn't have to begin twice, such as the noises of somebody who stands still again
			if (object != no_object && std::ranges::any_of(voices, [&](const std::unique_ptr<Voice>& other) { return other->object == object && other->root == action.target && !other->ends_after_fade && std::ranges::any_of(other->levels, &Level::is_endless); })) break;
			voice->root = action.target;
			voice->object = object;
			voice->delay_frames = uint64_t(action.delay_milliseconds) * sample_rate / 1000;
			voice->gain.go_to(1.0f, seconds);
			if (enter(*voice, action.target)) voices.push_back(std::move(voice));
			break;
		}
		case Kind::Stop:
			for_voices([&](Voice& voice)
			{
				voice.gain.go_to(0.0f, seconds);
				voice.ends_after_fade = true;
			});
			break;
		case Kind::Pause: for_voices([](Voice& voice) { voice.is_paused = true; }); break;
		case Kind::Resume: for_voices([](Voice& voice) { voice.is_paused = false; }); break;
		case Kind::SetVolume:
		case Kind::ResetVolume: volumes[{action.target, action.is_for_object ? object : no_object}].go_to(action.kind == Kind::SetVolume ? action.value : 0.0f, seconds); break;
		default: break;
	}
}

std::optional<uint32_t> Mixer::choose_entry(uint32_t id, const formats::SoundNode& node)
{
	if (node.entries.empty()) return std::nullopt;
	History& history = histories[id];
	if (node.is_sequence)
	{
		const uint32_t number = history.next % uint32_t(node.entries.size());
		history.next = number + 1;
		return node.entries[number].node;
	}
	const std::size_t avoid_count = std::min<std::size_t>(node.avoid_count, node.entries.size() - 1);
	if (history.last.size() > avoid_count) history.last.erase(history.last.begin(), history.last.end() - std::ptrdiff_t(avoid_count));
	const auto get_weight = [&](const formats::SoundNode::Entry& entry) { return std::ranges::contains(history.last, entry.node) ? 0u : std::max(entry.weight, 1u); };
	uint32_t sum = 0;
	for (const formats::SoundNode::Entry& entry : node.entries) sum += get_weight(entry);
	// the same one may be there several times
	if (sum == 0) return node.entries.front().node;
	uint32_t number = std::uniform_int_distribution<uint32_t>(0, sum - 1)(random);
	for (const formats::SoundNode::Entry& entry : node.entries)
	{
		const uint32_t weight = get_weight(entry);
		if (number < weight)
		{
			history.last.push_back(entry.node);
			return entry.node;
		}
		number -= weight;
	}
	return std::nullopt;
}

bool Mixer::enter(Voice& voice, uint32_t id)
{
	const std::size_t old_count = voice.levels.size();
	while (voice.levels.size() < max_depth)
	{
		const formats::SoundNode* const node = find_node(id);
		if (!node || node->kind == formats::SoundNode::Kind::Mixer) break;
		// each round begins at the start
		if (node->is_sequence && node->is_continuous) histories[id].next = 0;
		voice.levels.push_back(Level{.node = id, .loops_left = node->loop_count, .is_endless = node->loop_count == 0});
		if (node->kind == formats::SoundNode::Kind::Container)
		{
			const std::optional<uint32_t> entry = choose_entry(id, *node);
			if (!entry) break;
			voice.levels.back().played_count = 1;
			id = *entry;
			continue;
		}
		voice.decoder.reset();
		voice.samples.clear();
		voice.sample_position = 0.0;
		voice.silent_frames = 0;
		voice.random_volume = 0.0f;
		voice.random_pitch = 0.0f;
		if (node->kind == formats::SoundNode::Kind::Silence)
		{
			voice.silent_frames = uint64_t(std::max(node->seconds.value + choose(node->seconds), 0.0f) * float(sample_rate));
			return true;
		}
		const auto sound = sounds.find(node->sound);
		if (sound == sounds.end()) break;
		try
		{
			voice.decoder = std::make_unique<SoundDecoder>(sound->second.data, codebooks);
		}
		catch (const formats::FormatError&)
		{
			break;
		}
		voice.bank = sound->second.bank;
		for (const Level& level : voice.levels)
		{
			const formats::SoundNode* const current = find_node(level.node);
			if (!current) continue;
			voice.random_volume += choose(current->volume);
			voice.random_pitch += choose(current->pitch);
		}
		return true;
	}
	voice.levels.resize(old_count);
	return false;
}

void Mixer::go_on(Voice& voice)
{
	// the sound may be repeated
	if (voice.decoder && !voice.levels.empty())
	{
		Level& level = voice.levels.back();
		if (level.is_endless || level.loops_left > 1)
		{
			if (!level.is_endless) level.loops_left--;
			voice.decoder->rewind();
			voice.samples = voice.decoder->read();
			collect(voice);
			if (!voice.samples.empty()) return;
		}
	}
	voice.decoder.reset();
	if (!voice.levels.empty()) voice.levels.pop_back();
	while (!voice.levels.empty())
	{
		Level& level = voice.levels.back();
		const formats::SoundNode* const node = find_node(level.node);
		if (node && node->is_continuous)
		{
			bool goes_on = level.played_count < node->entries.size();
			if (!goes_on && (level.is_endless || level.loops_left > 1))
			{
				if (!level.is_endless) level.loops_left--;
				level.played_count = 0;
				goes_on = true;
			}
			if (goes_on)
			{
				level.played_count++;
				const std::optional<uint32_t> entry = choose_entry(level.node, *node);
				if (entry && enter(voice, *entry)) return;
				// one that can't be played would be tried forever
			}
		}
		voice.levels.pop_back();
	}
	voice.is_over = true;
}

void Mixer::collect(Voice& voice)
{
	// two channels from however many there are; in the middle, there are the common ones
	const uint32_t count = voice.decoder->get_channel_count();
	if (count == 2) return;
	std::vector<float> samples;
	samples.reserve(voice.samples.size() / count * 2);
	for (std::size_t i = 0; i + count <= voice.samples.size(); i += count)
	{
		glm::vec2 sum(0.0f);
		if (count == 1) sum = glm::vec2(voice.samples[i]);
		else
		{
			for (uint32_t j = 0; j < count; j++) sum[int(j % 2)] += voice.samples[i + j] * (j < 2 ? 1.0f : 0.7f);
		}
		samples.push_back(sum.x);
		samples.push_back(sum.y);
	}
	voice.samples = std::move(samples);
}

bool Mixer::is_playing(Object object) const
{
	return std::ranges::any_of(voices, [&](const std::unique_ptr<Voice>& voice) { return voice->object == object && !voice->ends_after_fade; });
}

void Mixer::stop(Object object, float seconds)
{
	for (const std::unique_ptr<Voice>& voice : voices)
	{
		if (voice->object != object) continue;
		voice->gain.go_to(0.0f, seconds);
		voice->ends_after_fade = true;
	}
}

void Mixer::stop_all(float seconds)
{
	for (const std::unique_ptr<Voice>& voice : voices)
	{
		voice->gain.go_to(0.0f, seconds);
		voice->ends_after_fade = true;
	}
}

void Mixer::set_listener(glm::vec3 position, glm::vec3 right)
{
	listener = position;
	listener_right = right;
}

void Mixer::forget(Object object)
{
	positions.erase(object);
	std::erase_if(volumes, [&](const auto& volume) { return volume.first.second == object && object != no_object; });
}

void Mixer::mix(Voice& voice, std::span<float> samples)
{
	const std::size_t frame_count = samples.size() / 2;
	const float seconds = float(frame_count) / float(sample_rate);
	if (voice.is_paused)
	{
		voice.is_over = voice.ends_after_fade;
		return;
	}
	if (voice.delay_frames >= frame_count)
	{
		voice.delay_frames -= frame_count;
		return;
	}
	std::size_t frame = std::size_t(std::exchange(voice.delay_frames, 0));
	voice.gain.advance(seconds);

	while (frame < frame_count && !voice.is_over)
	{
		if (!voice.decoder)
		{
			const uint64_t count = std::min<uint64_t>(voice.silent_frames, frame_count - frame);
			voice.silent_frames -= count;
			frame += std::size_t(count);
			if (voice.silent_frames == 0) go_on(voice);
			// pauses without a length would never let it end
			if (count == 0) frame++;
			continue;
		}

		float volume = voice.random_volume;
		float pitch = voice.random_pitch;
		float low_pass = 0.0f;
		float group_gain = 1.0f;
		const formats::SoundNode* place = nullptr;
		uint32_t first_bus = 0;
		uint32_t id = voice.levels.back().node;
		for (std::size_t i = 0; i < max_depth && id != 0; i++)
		{
			const formats::SoundNode* const node = find_node(id);
			if (!node) break;
			volume += node->volume.value;
			pitch += node->pitch.value;
			low_pass += node->low_pass.value;
			for (const Object object : {no_object, voice.object})
			{
				if (const auto found = volumes.find({id, object}); found != volumes.end()) volume += found->second.value;
				if (voice.object == no_object) break;
			}
			if (!place && node->has_position) place = node;
			// The first one counts, but the volumes of all parents do, too: whoever reads minds has another bus than the rest of the dialog.
			if (first_bus == 0) first_bus = node->bus;
			id = node->parent;
		}
		for (std::size_t i = 0; i < max_depth && first_bus != 0; i++)
		{
			if (const auto gain = group_gains.find(first_bus); gain != group_gains.end()) group_gain *= gain->second;
			const auto found = objects.buses.find(first_bus);
			if (found == objects.buses.end()) break;
			volume += found->second.volume;
			first_bus = found->second.parent;
		}
		glm::vec2 sides(1.0f);
		if (const auto position = positions.find(voice.object); place && place->is_in_world && position != positions.end())
		{
			const glm::vec3 offset = position->second - listener;
			const float distance = glm::length(offset);
			if (const auto attenuation = objects.attenuations.find(place->attenuation); attenuation != objects.attenuations.end())
			{
				volume += evaluate(attenuation->second.volume, distance);
				low_pass += evaluate(attenuation->second.low_pass, distance);
			}
			// what is very near is on both sides
			const float side = distance > 0.01f ? glm::dot(offset / distance, listener_right) * std::min(distance / 2.0f, 1.0f) : 0.0f;
			const float angle = (side + 1.0f) * std::numbers::pi_v<float> / 4.0f;
			sides = glm::vec2(std::cos(angle), std::sin(angle)) * std::numbers::sqrt2_v<float>;
		}
		const glm::vec2 gain = sides * to_gain(volume) * group_gain * voice.gain.value;
		if (voice.last_gain.x < 0.0f) voice.last_gain = gain;
		const double step = double(voice.decoder->get_sample_rate()) / double(sample_rate) * std::pow(2.0, double(pitch) / 1200.0);
		// 0 lets everything through, 100 nearly nothing
		const float cutoff = 20000.0f * std::pow(0.005f, std::clamp(low_pass, 0.0f, 100.0f) / 100.0f);
		const float filter = low_pass <= 0.5f ? 1.0f : 1.0f - std::exp(-2.0f * std::numbers::pi_v<float> * cutoff / float(sample_rate));

		const std::size_t start_frame = frame;
		const std::size_t mixed_count = frame_count - start_frame;
		const glm::vec2 first_gain = voice.last_gain;
		bool is_at_end = false;
		for (; frame < frame_count; frame++)
		{
			// there has to be a frame after it as well
			while (std::size_t(voice.sample_position) + 1 >= voice.samples.size() / 2 && !is_at_end)
			{
				const std::size_t used = std::min(std::size_t(voice.sample_position), voice.samples.size() / 2);
				std::vector<float> rest(voice.samples.begin() + std::ptrdiff_t(used * 2), voice.samples.end());
				voice.sample_position -= double(used);
				voice.samples = voice.decoder->read();
				is_at_end = voice.samples.empty();
				collect(voice);
				voice.samples.insert(voice.samples.begin(), rest.begin(), rest.end());
			}
			if (is_at_end) break;
			const std::size_t index = std::size_t(voice.sample_position);
			const float part = float(voice.sample_position - double(index));
			const glm::vec2 now(voice.samples[index * 2], voice.samples[index * 2 + 1]);
			const glm::vec2 next(voice.samples[index * 2 + 2], voice.samples[index * 2 + 3]);
			voice.filtered += (now + (next - now) * part - voice.filtered) * filter;
			const glm::vec2 result = voice.filtered * (first_gain + (gain - first_gain) * (float(frame - start_frame) / float(mixed_count)));
			samples[frame * 2] += result.x;
			samples[frame * 2 + 1] += result.y;
			voice.sample_position += step;
		}
		voice.last_gain = gain;
		if (!is_at_end) break;
		go_on(voice);
		// sounds without anything in them
		if (frame == start_frame) frame++;
	}
	if (voice.ends_after_fade && voice.gain.value <= 0.0f) voice.is_over = true;
}

void Mixer::mix(std::span<float> samples)
{
	std::ranges::fill(samples, 0.0f);
	const float seconds = float(samples.size() / 2) / float(sample_rate);
	for (std::size_t i = 0; i < later_actions.size();)
	{
		Later& later = later_actions[i];
		if (later.frames >= samples.size() / 2)
		{
			later.frames -= samples.size() / 2;
			i++;
			continue;
		}
		const Later due = std::move(later);
		later_actions.erase(later_actions.begin() + std::ptrdiff_t(i));
		act(due.action, due.object);
	}
	for (auto& [target, volume] : volumes) volume.advance(seconds);
	for (const std::unique_ptr<Voice>& voice : voices) mix(*voice, samples);
	std::erase_if(voices, [](const std::unique_ptr<Voice>& voice) { return voice->is_over; });
	if (evens_out) even_out(samples);
}

void Mixer::even_out(std::span<float> samples)
{
	// The banks are mixed for what the original does with everything at the end: what is loud becomes quieter, then all of it louder.
	constexpr float threshold = -10.0f;
	constexpr float ratio = 2.3f;
	constexpr float added = 7.0f;
	constexpr float attack = 0.001f;
	constexpr float release = 0.02f;
	const float rise = 1.0f - std::exp(-1.0f / (attack * float(sample_rate)));
	const float fall = 1.0f - std::exp(-1.0f / (release * float(sample_rate)));
	const float limit = to_gain(threshold);
	for (std::size_t i = 0; i + 1 < samples.size(); i += 2)
	{
		const float size = std::max(std::abs(samples[i]), std::abs(samples[i + 1]));
		loudness += (size - loudness) * (size > loudness ? rise : fall);
		const float gain = to_gain(added) * (loudness > limit ? std::pow(loudness / limit, 1.0f / ratio - 1.0f) : 1.0f);
		for (std::size_t j = i; j < i + 2; j++)
		{
			// what is still too loud is rounded off
			constexpr float knee = 0.8f;
			const float sample = samples[j] * gain;
			const float excess = (std::abs(sample) - knee) / (1.0f - knee);
			samples[j] = excess > 0.0f ? std::copysign(knee + (1.0f - knee) * std::tanh(excess), sample) : sample;
		}
	}
}
} // namespace audio
