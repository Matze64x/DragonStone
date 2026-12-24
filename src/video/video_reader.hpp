#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace video
{
// Reads the pictures and the sound of a video one after another. Only Windows can do that so far, with the decoders that it brings along.
class VideoReader
{
public:
	struct Format
	{
		uint32_t width = 0;
		uint32_t height = 0;
		// 0 if there is no sound
		uint32_t channel_count = 0;
		uint32_t sample_rate = 0;
	};
	struct Frame
	{
		// since the beginning
		double seconds = 0.0;
		// four bytes for each, red first, from the top
		std::vector<std::byte> pixels;
	};

	virtual ~VideoReader() = default;
	virtual const Format& get_format() const = 0;
	// The first one at this time or later; the ones before are skipped. None at the end.
	virtual std::optional<Frame> read_frame(double min_seconds) = 0;
	// The next piece of the sound, whose channels take turns. Empty at the end.
	virtual std::vector<float> read_sound() = 0;
};

// throws a std::runtime_error if it can't be played
std::unique_ptr<VideoReader> open_video(const std::filesystem::path& path);
} // namespace video
