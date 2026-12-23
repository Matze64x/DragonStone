#include "formats/xml_document.hpp"

#include <algorithm>
#include <format>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"
#include "formats/gamebryo_file.hpp"

namespace formats
{
namespace
{
constexpr std::string_view block_type = "xml::dom::CStreamableNode";
// the flags of an element
constexpr uint8_t has_children = 1;
constexpr uint8_t has_attributes = 2;
constexpr uint8_t has_text = 4;
constexpr uint8_t has_small_counts = 8;
// its flags and its name
constexpr std::size_t min_element_byte_size = 5;
} // namespace

XmlDocument::XmlDocument(std::span<const std::byte> data)
{
	const GamebryoFile file = read_gamebryo_file(data);
	if (file.blocks.size() != 1 || file.blocks[0].type != block_type) throw FormatError("The file is not an XML document");
	ByteReader reader(file.blocks[0].data);
	const uint32_t element_count = reader.read_count(min_element_byte_size);
	const uint32_t attribute_count = reader.read_count(sizeof(uint32_t));
	if (element_count == 0) throw FormatError("The XML document has no root");
	strings = reader.read_string();
	elements.reserve(element_count);
	attributes.reserve(attribute_count);

	// they are stored in the order in which the elements refer to them
	std::size_t string_position = 0;
	const auto take_string = [&]
	{
		const std::size_t end = strings.find('\0', string_position);
		if (end == std::string::npos) throw FormatError("The XML document has too few strings");
		const Text text{uint32_t(string_position), uint32_t(end - string_position)};
		string_position = end + 1;
		return text;
	};

	struct Parent
	{
		uint32_t element;
		uint32_t missing_children;
	};
	std::vector<Parent> parents;
	do
	{
		if (elements.size() == element_count) throw FormatError("The XML document has more elements than it tells");
		const uint32_t index = uint32_t(elements.size());
		Element& element = elements.emplace_back();
		const uint8_t flags = reader.read_u8();
		if (flags >= 2 * has_small_counts) throw FormatError(std::format("An XML element has the unknown flags {}", flags));
		const auto read_count = [&] { return flags & has_small_counts ? reader.read_u8() : reader.read_u32(); };
		element.name_hash = reader.read_u32();
		element.first_attribute = uint32_t(attributes.size());
		if (flags & has_text) element.text = take_string();
		if (flags & has_attributes)
		{
			element.attribute_count = read_count();
			if (element.attribute_count > attribute_count - attributes.size()) throw FormatError("The XML document has more attributes than it tells");
			for (uint32_t i = 0; i < element.attribute_count; i++)
			{
				const uint32_t name_hash = reader.read_u32();
				attributes.push_back({name_hash, take_string()});
			}
		}
		parents.push_back({index, flags & has_children ? read_count() : 0});
		while (!parents.empty() && parents.back().missing_children == 0)
		{
			elements[parents.back().element].end = uint32_t(elements.size());
			parents.pop_back();
		}
		if (!parents.empty()) parents.back().missing_children--;
	}
	while (!parents.empty());
	if (elements.size() != element_count || attributes.size() != attribute_count || string_position != strings.size() || reader.get_remaining() > 0) throw FormatError("The XML document has more data than its elements need");
}

XmlElement::ChildIterator& XmlElement::ChildIterator::operator++()
{
	index = document->elements[index].end;
	return *this;
}

uint32_t XmlElement::get_name_hash() const
{
	return document->elements[index].name_hash;
}

std::string_view XmlElement::get_text() const
{
	return document->get(document->elements[index].text);
}

std::size_t XmlElement::get_attribute_count() const
{
	return document->elements[index].attribute_count;
}

XmlElement::Attribute XmlElement::get_attribute(std::size_t attribute) const
{
	const XmlDocument::Attribute& found = document->attributes.at(document->elements[index].first_attribute + attribute);
	return {found.name_hash, document->get(found.value)};
}

std::optional<std::string_view> XmlElement::find_attribute(std::string_view name) const
{
	const XmlDocument::Element& element = document->elements[index];
	const std::span<const XmlDocument::Attribute> attributes = std::span(document->attributes).subspan(element.first_attribute, element.attribute_count);
	const auto attribute = std::ranges::find(attributes, hash_xml_name(name), &XmlDocument::Attribute::name_hash);
	if (attribute == attributes.end()) return std::nullopt;
	return document->get(attribute->value);
}

XmlElement::Children XmlElement::get_children() const
{
	return {ChildIterator(*document, index + 1), ChildIterator(*document, document->elements[index].end)};
}

std::optional<XmlElement> XmlElement::find_child(std::string_view name) const
{
	const uint32_t name_hash = hash_xml_name(name);
	for (const XmlElement child : get_children())
	{
		if (child.get_name_hash() == name_hash) return child;
	}
	return std::nullopt;
}
} // namespace formats
