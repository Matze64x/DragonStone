#pragma once

#include <cstddef>
#include <string>
#include <vector>

struct TestBlock
{
	std::string type;
	std::vector<std::byte> data;
};

// a file with these blocks, of which the first one is the root
std::vector<std::byte> make_gamebryo_file(const std::vector<TestBlock>& blocks, const std::vector<std::string>& strings = {});
