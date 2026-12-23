#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

struct TestElement
{
	std::string name;
	std::vector<std::pair<std::string, std::string>> attributes;
	std::vector<TestElement> children;
	std::string text;
	// counts take four bytes instead of one
	bool has_large_counts = false;
};

// in the binary form of the game
std::vector<std::byte> make_xml_file(const TestElement& root);
