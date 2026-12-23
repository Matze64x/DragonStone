#include "formats/text.hpp"

#include <algorithm>

namespace formats
{
std::string to_lower(std::string_view text)
{
	std::string lower(text);
	for (char& c : lower)
	{
		if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
	}
	return lower;
}

std::string normalize_path(std::string_view path)
{
	std::string normalized = to_lower(path);
	std::ranges::replace(normalized, '\\', '/');
	return normalized;
}
} // namespace formats
