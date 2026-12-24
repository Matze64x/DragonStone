#include "app/video_player.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <spdlog/spdlog.h>

namespace app
{
bool VideoPlayer::begin(const std::filesystem::path& path)
{
	stop();
	try
	{
		reader = video::open_video(path);
		next_frame = reader->read_frame(0.0);
		if (!next_frame) stop();
	}
	catch (const std::exception& e)
	{
		spdlog::warn("{}: {}", path.string(), e.what());
		stop();
	}
	if (!reader) return false;
	if (has_sound) open_sound();
	return true;
}

void VideoPlayer::stop()
{
	sound.reset();
	reader.reset();
	next_frame.reset();
	picture.reset();
	clock = given_sound_seconds = 0.0;
	has_sound_ended = false;
}

void VideoPlayer::open_sound()
{
	const video::VideoReader::Format& format = reader->get_format();
	if (format.channel_count == 0) return;
	const SDL_AudioSpec spec{.format = SDL_AUDIO_F32, .channels = int(format.channel_count), .freq = int(format.sample_rate)};
	if (SDL_InitSubSystem(SDL_INIT_AUDIO)) sound.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr));
	if (!sound)
	{
		spdlog::warn("There is no sound: {}", SDL_GetError());
		return;
	}
	feed_sound();
	SDL_ResumeAudioStreamDevice(sound.get());
}

void VideoPlayer::feed_sound()
{
	constexpr double wanted_seconds = 0.5;
	const video::VideoReader::Format& format = reader->get_format();
	while (!has_sound_ended && get_waiting_sound_seconds() < wanted_seconds)
	{
		const std::vector<float> samples = reader->read_sound();
		has_sound_ended = samples.empty();
		SDL_PutAudioStreamData(sound.get(), samples.data(), int(samples.size() * sizeof(float)));
		given_sound_seconds += double(samples.size()) / double(format.channel_count) / double(format.sample_rate);
	}
	if (has_sound_ended) SDL_FlushAudioStream(sound.get());
}

double VideoPlayer::get_waiting_sound_seconds() const
{
	const video::VideoReader::Format& format = reader->get_format();
	return double(std::max(SDL_GetAudioStreamQueued(sound.get()), 0)) / double(sizeof(float)) / double(format.channel_count) / double(format.sample_rate);
}

void VideoPlayer::update(float seconds)
{
	if (!reader) return;
	// after a pause, it goes on where it was
	constexpr float max_step = 0.1f;
	clock += double(std::min(seconds, max_step));
	try
	{
		if (sound)
		{
			feed_sound();
			// the pictures follow the sound, as one hears gaps more than one sees them
			const double heard = given_sound_seconds - get_waiting_sound_seconds();
			if (!has_sound_ended || get_waiting_sound_seconds() > 0.0) clock += std::abs(heard - clock) > 0.2 ? heard - clock : (heard - clock) * 0.1;
		}
		std::optional<video::VideoReader::Frame> frame;
		while (next_frame && next_frame->seconds <= clock)
		{
			frame = std::move(next_frame);
			// a slow machine leaves some out
			constexpr double max_delay = 0.1;
			next_frame = reader->read_frame(clock - max_delay);
		}
		const video::VideoReader::Format& format = reader->get_format();
		if (frame) picture = renderer.show_moving_picture(format.width, format.height, frame->pixels);
		else if (!next_frame) stop();
	}
	catch (const std::exception& e)
	{
		spdlog::warn("The video ends too early: {}", e.what());
		stop();
	}
}

void VideoPlayer::draw(ImDrawList& list, ImVec2 start, ImVec2 end) const
{
	if (reader && picture) list.AddImage(ImTextureID(*picture), start, end);
}

void VideoPlayer::draw() const
{
	ImDrawList* const list = ImGui::GetForegroundDrawList();
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	list->AddRectFilled(ImVec2(0.0f, 0.0f), screen, IM_COL32(0, 0, 0, 255));
	if (!reader || !picture) return;
	const float width = float(reader->get_format().width);
	const float height = float(reader->get_format().height);
	const float scale = std::min(screen.x / width, screen.y / height);
	const ImVec2 start((screen.x - width * scale) / 2.0f, (screen.y - height * scale) / 2.0f);
	list->AddImage(ImTextureID(*picture), start, ImVec2(start.x + width * scale, start.y + height * scale));
}
} // namespace app
