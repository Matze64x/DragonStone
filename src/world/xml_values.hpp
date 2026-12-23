#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include <glm/glm.hpp>

#include "formats/game_files.hpp"
#include "formats/xml_document.hpp"

// Values of attributes. All of these throw a FormatError if something isn't there or isn't a number.
namespace world
{
float parse_float(std::string_view text);
std::string_view get_attribute(const formats::XmlElement& element, std::string_view name);
uint32_t read_index(const formats::XmlElement& element, std::string_view name);
// x, y and z
glm::vec3 read_vector(const formats::XmlElement& element);
// r, g and b; the gamma makes linear values of those that are meant for the display
glm::vec3 read_color(const formats::XmlElement& element, float gamma = 2.2f);
// a matrix; the three rows are stored from the last to the first one
glm::mat3 read_rotation(const formats::XmlElement& element);

// none if there is no such file
std::optional<formats::XmlDocument> read_xml(const formats::GameFiles& files, std::string_view name);
} // namespace world
