#include "formats/xml_writer.hpp"

#include "formats/byte_writer.hpp"
#include "formats/gamebryo_writer.hpp"
#include "formats/xml_document.hpp"

namespace
{
struct Writer
{
	std::size_t element_count = 0;
	std::size_t attribute_count = 0;
	std::vector<std::byte> strings;
	std::vector<std::byte> elements;

	void add_text(const std::string& text)
	{
		append_text(strings, text);
		strings.push_back(std::byte(0));
	}

	void add(const TestElement& element)
	{
		element_count++;
		attribute_count += element.attributes.size();
		const auto append_count = [&](std::size_t count) { element.has_large_counts ? append_u32(elements, count) : append_u8(elements, count); };
		append_u8(elements, (element.children.empty() ? 0u : 1u) | (element.attributes.empty() ? 0u : 2u) | (element.text.empty() ? 0u : 4u) | (element.has_large_counts ? 0u : 8u));
		append_u32(elements, formats::hash_xml_name(element.name));
		if (!element.text.empty()) add_text(element.text);
		if (!element.attributes.empty()) append_count(element.attributes.size());
		for (const auto& [name, value] : element.attributes)
		{
			append_u32(elements, formats::hash_xml_name(name));
			add_text(value);
		}
		if (!element.children.empty()) append_count(element.children.size());
		for (const TestElement& child : element.children) add(child);
	}
};
} // namespace

std::vector<std::byte> make_xml_file(const TestElement& root)
{
	Writer writer;
	writer.add(root);
	std::vector<std::byte> block;
	append_u32(block, writer.element_count);
	append_u32(block, writer.attribute_count);
	append_u32(block, writer.strings.size());
	append(block, writer.strings);
	append(block, writer.elements);
	return make_gamebryo_file({{"xml::dom::CStreamableNode", block}});
}
