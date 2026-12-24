#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <stdexcept>
#include <utility>

#include "video/video_reader.hpp"

namespace video
{
namespace
{
using Microsoft::WRL::ComPtr;

constexpr DWORD video_stream = DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD audio_stream = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
constexpr double ticks_per_second = 1.0e7;

void check(HRESULT result, const char* what)
{
	if (FAILED(result)) throw std::runtime_error(std::format("{} (error {:08x})", what, uint32_t(result)));
}

// The decoders of Windows. Some editions don't have them, so they are only loaded when a video begins.
class Library
{
public:
	Library()
	{
		if (!LoadLibraryW(L"mfplat.dll") || !LoadLibraryW(L"mfreadwrite.dll")) throw std::runtime_error("This edition of Windows can't play videos. It needs the Media Feature Pack.");
		const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		// something else has begun it already, in its own way
		is_com_initialized = SUCCEEDED(result);
		const HRESULT started = MFStartup(MF_VERSION, MFSTARTUP_LITE);
		if (FAILED(started) && is_com_initialized) CoUninitialize();
		check(started, "The decoders can't be started");
	}
	~Library()
	{
		MFShutdown();
		if (is_com_initialized) CoUninitialize();
	}
	Library(const Library&) = delete;
	Library& operator=(const Library&) = delete;

private:
	bool is_com_initialized = false;
};

class WindowsReader : public VideoReader
{
public:
	explicit WindowsReader(const std::filesystem::path& path)
	{
		ComPtr<IMFAttributes> attributes;
		check(MFCreateAttributes(&attributes, 1), "The video can't be opened");
		// it converts the colors
		check(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE), "The video can't be opened");
		check(MFCreateSourceReaderFromURL(path.c_str(), attributes.Get(), &reader), "The video can't be opened");
		choose_picture_format();
		choose_sound_format();
	}

	const Format& get_format() const override { return format; }

	std::optional<Frame> read_frame(double min_seconds) override
	{
		while (true)
		{
			LONGLONG time = 0;
			const ComPtr<IMFSample> sample = read(video_stream, time);
			if (!sample) return std::nullopt;
			const double seconds = double(time) / ticks_per_second;
			if (seconds < min_seconds) continue;
			Frame frame{.seconds = seconds, .pixels = std::vector<std::byte>(std::size_t(format.width) * format.height * 4)};
			copy_picture(*sample.Get(), frame.pixels);
			return frame;
		}
	}

	std::vector<float> read_sound() override
	{
		std::vector<float> samples;
		if (format.channel_count == 0) return samples;
		LONGLONG time = 0;
		const ComPtr<IMFSample> sample = read(audio_stream, time);
		if (!sample) return samples;
		ComPtr<IMFMediaBuffer> buffer;
		check(sample->ConvertToContiguousBuffer(&buffer), "The sound can't be read");
		BYTE* data = nullptr;
		DWORD size = 0;
		check(buffer->Lock(&data, nullptr, &size), "The sound can't be read");
		samples.resize(size / sizeof(float));
		std::memcpy(samples.data(), data, samples.size() * sizeof(float));
		buffer->Unlock();
		return samples;
	}

private:
	// goes last
	Library library;
	ComPtr<IMFSourceReader> reader;
	Format format;
	// from one line to the next; negative if the lowest one comes first
	LONG stride = 0;

	void choose_picture_format()
	{
		ComPtr<IMFMediaType> wanted;
		check(MFCreateMediaType(&wanted), "The video can't be decoded");
		check(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), "The video can't be decoded");
		check(wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32), "The video can't be decoded");
		check(reader->SetCurrentMediaType(video_stream, nullptr, wanted.Get()), "The video can't be decoded");
		read_picture_format();
	}

	void read_picture_format()
	{
		constexpr uint32_t max_size = 8192;
		ComPtr<IMFMediaType> type;
		check(reader->GetCurrentMediaType(video_stream, &type), "The video can't be decoded");
		check(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &format.width, &format.height), "The video has no size");
		if (format.width == 0 || format.height == 0 || std::max(format.width, format.height) > max_size) throw std::runtime_error("The video has an impossible size");
		stride = LONG(MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, format.width * 4));
	}

	void choose_sound_format()
	{
		ComPtr<IMFMediaType> wanted;
		check(MFCreateMediaType(&wanted), "The sound can't be decoded");
		check(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio), "The sound can't be decoded");
		check(wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float), "The sound can't be decoded");
		ComPtr<IMFMediaType> type;
		// some have none
		if (FAILED(reader->SetCurrentMediaType(audio_stream, nullptr, wanted.Get())) || FAILED(reader->GetCurrentMediaType(audio_stream, &type))) return;
		format.channel_count = MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0);
		format.sample_rate = MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
		if (format.sample_rate == 0) format.channel_count = 0;
	}

	// null at the end
	ComPtr<IMFSample> read(DWORD stream, LONGLONG& time)
	{
		while (true)
		{
			DWORD flags = 0;
			ComPtr<IMFSample> sample;
			check(reader->ReadSample(stream, 0, nullptr, &flags, &time, &sample), "The video is damaged");
			if (stream == video_stream && (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0)
			{
				const Format last = format;
				read_picture_format();
				if (format.width != last.width || format.height != last.height) throw std::runtime_error("The size of the video changes");
			}
			if (sample || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) return sample;
		}
	}

	void copy_picture(IMFSample& sample, std::vector<std::byte>& pixels) const
	{
		ComPtr<IMFMediaBuffer> buffer;
		check(sample.ConvertToContiguousBuffer(&buffer), "A picture can't be read");
		BYTE* data = nullptr;
		DWORD size = 0;
		check(buffer->Lock(&data, nullptr, &size), "A picture can't be read");
		const std::size_t line_size = std::size_t(format.width) * 4;
		const std::size_t step = std::size_t(std::abs(stride));
		if (step >= line_size && size >= step * (format.height - 1) + line_size)
		{
			for (uint32_t y = 0; y < format.height; y++)
			{
				const BYTE* const source = data + step * (stride < 0 ? format.height - 1 - y : y);
				std::byte* const target = pixels.data() + line_size * y;
				// blue comes first there, and the fourth byte means nothing
				for (std::size_t x = 0; x < line_size; x += 4)
				{
					target[x] = std::byte(source[x + 2]);
					target[x + 1] = std::byte(source[x + 1]);
					target[x + 2] = std::byte(source[x]);
					target[x + 3] = std::byte(255);
				}
			}
		}
		buffer->Unlock();
	}
};
} // namespace

std::unique_ptr<VideoReader> open_video(const std::filesystem::path& path)
{
	return std::make_unique<WindowsReader>(path);
}
} // namespace video
