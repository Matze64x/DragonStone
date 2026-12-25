#include "profile/profile.hpp"

#include <algorithm>
#include <atomic>
#include <format>
#include <map>
#include <mutex>
#include <numeric>
#include <string_view>
#include <vector>

namespace profile
{
namespace
{
std::atomic<bool> enabled = false;
std::mutex mutex;
std::map<std::string_view, std::vector<float>> samples;
} // namespace

void enable()
{
	enabled = true;
}

bool is_enabled()
{
	return enabled.load(std::memory_order_relaxed);
}

void add(const char* name, float milliseconds)
{
	const std::scoped_lock lock(mutex);
	samples[name].push_back(milliseconds);
}

std::string report()
{
	const std::scoped_lock lock(mutex);
	std::string text = std::format("{:<34}{:>8}{:>11}{:>10}{:>10}{:>10}\n", "", "count", "sum", "median", "95%", "longest");
	for (auto& [name, times] : samples)
	{
		std::ranges::sort(times);
		text += std::format("{:<34}{:>8}{:>11.1f}{:>10.3f}{:>10.3f}{:>10.3f}\n", name, times.size(), std::reduce(times.begin(), times.end(), 0.0), times[times.size() / 2], times[times.size() * 95 / 100], times.back());
	}
	return text;
}
} // namespace profile
