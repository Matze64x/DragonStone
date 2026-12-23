#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace formats
{
// The game's XML files only have the hashes of the names of elements and attributes. Upper and lower case make a difference.
constexpr uint32_t hash_xml_name(std::string_view name)
{
	uint32_t hash = 0;
	for (const char c : name) hash = hash * 33 + uint8_t(c);
	return hash;
}

class XmlDocument;

// An element of a document, which has to outlive it and stay where it is.
class XmlElement
{
public:
	// goes from one child to the next
	class ChildIterator
	{
	public:
		ChildIterator(const XmlDocument& document, std::size_t index) : document(&document), index(index) {}
		XmlElement operator*() const { return XmlElement(*document, index); }
		ChildIterator& operator++();
		bool operator==(const ChildIterator&) const = default;

	private:
		const XmlDocument* document;
		std::size_t index;
	};

	struct Children
	{
		ChildIterator first;
		ChildIterator last;

		ChildIterator begin() const { return first; }
		ChildIterator end() const { return last; }
	};

	struct Attribute
	{
		uint32_t name_hash;
		std::string_view value;
	};

	XmlElement(const XmlDocument& document, std::size_t index) : document(&document), index(index) {}

	uint32_t get_name_hash() const;
	bool has_name(std::string_view name) const { return get_name_hash() == hash_xml_name(name); }
	// the text between its tags, UTF-8 like the attributes; without the information where among the children it was
	std::string_view get_text() const;
	std::size_t get_attribute_count() const;
	Attribute get_attribute(std::size_t attribute) const;
	std::optional<std::string_view> find_attribute(std::string_view name) const;
	Children get_children() const;
	// the first one with the name
	std::optional<XmlElement> find_child(std::string_view name) const;

private:
	const XmlDocument* document;
	std::size_t index;
};

// An XML file in the binary form in which the game has nearly all of them (see docs/formats/xml.md).
class XmlDocument
{
public:
	// throws a FormatError if the data isn't valid
	explicit XmlDocument(std::span<const std::byte> data);

	XmlElement get_root() const { return XmlElement(*this, 0); }

private:
	friend class XmlElement;

	// a part of the strings
	struct Text
	{
		uint32_t offset = 0;
		uint32_t length = 0;
	};
	struct Attribute
	{
		uint32_t name_hash = 0;
		Text value;
	};
	// followed by the elements within it
	struct Element
	{
		uint32_t name_hash = 0;
		Text text;
		uint32_t first_attribute = 0;
		uint32_t attribute_count = 0;
		// the first element that isn't within it anymore
		uint32_t end = 0;
	};

	std::string strings;
	std::vector<Element> elements;
	std::vector<Attribute> attributes;

	std::string_view get(Text text) const { return std::string_view(strings).substr(text.offset, text.length); }
};
} // namespace formats
