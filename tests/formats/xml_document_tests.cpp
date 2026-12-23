#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "formats/damage.hpp"
#include "formats/error.hpp"
#include "formats/gamebryo_writer.hpp"
#include "formats/xml_document.hpp"
#include "formats/xml_writer.hpp"

namespace
{
const TestElement test_root{
	.name = "root",
	.attributes = {{"name", "Farglow"}, {"empty", ""}},
	.children = {
		{.name = "quest", .attributes = {{"id", "1"}}, .children = {{.name = "Text", .attributes = {}, .children = {}, .text = "Find <the> caf\xc3\xa9"}}, .text = {}},
		{.name = "other", .attributes = {}, .children = {}, .text = {}},
		{.name = "quest", .attributes = {{"id", "2"}, {"name", "second"}}, .children = {{.name = "a", .attributes = {}, .children = {}, .text = {}}, {.name = "b", .attributes = {}, .children = {}, .text = {}}}, .text = "\t\t", .has_large_counts = true}
	},
	.text = {}
};
} // namespace

TEST_CASE("names have the hashes that the game's files have")
{
	CHECK(formats::hash_xml_name("name") == 0x3dfcc1);
	CHECK(formats::hash_xml_name("x") == 'x');
	CHECK(formats::hash_xml_name("") == 0);
	// larger than 32 bits before it is cut off
	CHECK(formats::hash_xml_name("TextureOverride") == 0x63568391);
}

TEST_CASE("an XML document has the elements, attributes and texts it was made of")
{
	const formats::XmlDocument document(make_xml_file(test_root));
	const formats::XmlElement root = document.get_root();
	CHECK(root.has_name("root"));
	CHECK_FALSE(root.has_name("Root"));
	CHECK(root.find_attribute("name") == "Farglow");
	CHECK(root.find_attribute("empty") == "");
	CHECK_FALSE(root.find_attribute("missing").has_value());
	CHECK(root.get_attribute_count() == 2);
	CHECK(root.get_attribute(1).name_hash == formats::hash_xml_name("empty"));
	CHECK(root.get_text().empty());

	std::vector<formats::XmlElement> children;
	for (const formats::XmlElement child : root.get_children()) children.push_back(child);
	REQUIRE(children.size() == 3);
	CHECK(children[0].has_name("quest"));
	CHECK(children[1].has_name("other"));
	CHECK(children[1].get_children().begin() == children[1].get_children().end());
	CHECK(children[2].find_attribute("name") == "second");
	CHECK(children[2].get_text() == "\t\t");
	CHECK(children[2].find_child("b").has_value());
	CHECK_FALSE(children[2].find_child("Text").has_value());
	REQUIRE(children[0].find_child("Text").has_value());
	CHECK(children[0].find_child("Text")->get_text() == "Find <the> caf\xc3\xa9");
	REQUIRE(root.find_child("quest").has_value());
	CHECK(root.find_child("quest")->find_attribute("id") == "1");
}

TEST_CASE("an XML document can consist of only a root")
{
	const formats::XmlDocument document(make_xml_file({.name = "root", .attributes = {}, .children = {}, .text = {}}));
	CHECK(document.get_root().has_name("root"));
	CHECK(document.get_root().get_children().begin() == document.get_root().get_children().end());
}

TEST_CASE("a deep XML document doesn't need a deep stack")
{
	TestElement element{.name = "leaf", .attributes = {}, .children = {}, .text = {}};
	constexpr int depth = 500;
	for (int i = 0; i < depth; i++) element = {.name = "level", .attributes = {}, .children = {element}, .text = {}};
	const formats::XmlDocument document(make_xml_file(element));
	formats::XmlElement current = document.get_root();
	for (int i = 0; i < depth; i++) current = *current.get_children().begin();
	CHECK(current.has_name("leaf"));
}

TEST_CASE("other Gamebryo files are not XML documents")
{
	CHECK_THROWS_AS(formats::XmlDocument(make_gamebryo_file({{"NiNode", {}}})), formats::FormatError);
}

TEST_CASE("a damaged XML document is read or rejected, but nothing else happens")
{
	check_damaged(make_xml_file(test_root), [](std::span<const std::byte> data) { formats::XmlDocument{data}; });
}
