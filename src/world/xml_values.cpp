#include "world/xml_values.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <vector>

#include "formats/error.hpp"

namespace world
{
float parse_float(std::string_view text)
{
	float value = 0.0f;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || !std::isfinite(value)) throw formats::FormatError(std::format("\"{}\" is not a number", text));
	return value;
}

std::string_view get_attribute(const formats::XmlElement& element, std::string_view name)
{
	const std::optional<std::string_view> value = element.find_attribute(name);
	if (!value) throw formats::FormatError(std::format("An element has no \"{}\"", name));
	return *value;
}

uint32_t read_index(const formats::XmlElement& element, std::string_view name)
{
	const std::string_view text = get_attribute(element, name);
	uint32_t value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || end != text.data() + text.size()) throw formats::FormatError(std::format("\"{}\" is not an index", text));
	return value;
}

std::optional<formats::XmlDocument> read_xml(const formats::GameFiles& files, std::string_view name)
{
	const formats::GameFiles::Entry* const entry = files.find(name);
	if (!entry) return std::nullopt;
	return formats::XmlDocument(files.read(*entry));
}

glm::vec3 read_vector(const formats::XmlElement& element)
{
	return {parse_float(get_attribute(element, "x")), parse_float(get_attribute(element, "y")), parse_float(get_attribute(element, "z"))};
}

glm::mat3 read_rotation(const formats::XmlElement& element)
{
	std::vector<glm::vec3> rows;
	for (const formats::XmlElement row : element.get_children()) rows.push_back(read_vector(row));
	if (rows.size() != 3) throw formats::FormatError("A rotation doesn't have three rows");
	return glm::transpose(glm::mat3(rows[2], rows[1], rows[0]));
}

glm::vec3 read_color(const formats::XmlElement& element, float gamma)
{
	const auto read = [&](std::string_view name) { return std::pow(std::max(parse_float(get_attribute(element, name)), 0.0f), gamma); };
	return {read("r"), read("g"), read("b")};
}
} // namespace world
