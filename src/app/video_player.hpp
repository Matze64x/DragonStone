#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

#include <SDL3/SDL_audio.h>
#include <imgui.h>

#include "render/renderer.hpp"
#include "video/video_reader.hpp"

namespace app
{
// Shows one of the game's videos on the whole screen.
class VideoPlayer
{
public:
	VideoPlayer(render::Renderer& renderer, bool has_sound) : renderer(renderer), has_sound(has_sound) {}

	// Returns false if it can't be played, which is logged.
	bool begin(const std::filesystem::path& path);
	void stop();
	bool is_playing() const { return reader != nullptr; }
	// Not while a frame is drawn. It stops by itself at the end.
	void update(float seconds);
	// on the whole screen
	void draw() const;
	// into this place, whatever its shape is
	void draw(ImDrawList& list, ImVec2 start, ImVec2 end) const;

private:
	struct StreamDeleter
	{
		void operator()(SDL_AudioStream* stream) const { SDL_DestroyAudioStream(stream); }
	};

	render::Renderer& renderer;
	bool has_sound = true;
	std::unique_ptr<video::VideoReader> reader;
	std::unique_ptr<SDL_AudioStream, StreamDeleter> sound;
	bool has_sound_ended = false;
	double given_sound_seconds = 0.0;
	// how far it is
	double clock = 0.0;
	std::optional<video::VideoReader::Frame> next_frame;
	// for ImGui
	std::optional<uint64_t> picture;

	void open_sound();
	void feed_sound();
	// that hasn't been heard yet
	double get_waiting_sound_seconds() const;
};
} // namespace app
