#include <stdexcept>

#include "video/video_reader.hpp"

namespace video
{
std::unique_ptr<VideoReader> open_video(const std::filesystem::path&)
{
	throw std::runtime_error("Videos can't be played on this system yet");
}
} // namespace video
