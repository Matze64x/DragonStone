#pragma once

#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "formats/error.hpp"

// Gives read() all beginnings of valid data and many versions with a few wrong bytes. Whatever the damage, nothing but a FormatError may
// come out.
template<class Read>
void check_damaged(std::span<const std::byte> valid, const Read& read)
{
	const auto read_safely = [&](std::span<const std::byte> data)
	{
		try
		{
			read(data);
		}
		catch (const formats::FormatError&)
		{
		}
	};
	for (std::size_t size = 0; size < valid.size(); size++) CHECK_NOTHROW(read_safely(std::vector<std::byte>(valid.begin(), valid.begin() + std::ptrdiff_t(size))));
	std::mt19937 random(1);
	for (int i = 0; i < 3000; i++)
	{
		std::vector<std::byte> damaged(valid.begin(), valid.end());
		const uint32_t count = 1 + uint32_t(random() % 3);
		for (uint32_t j = 0; j < count; j++) damaged[random() % damaged.size()] = std::byte(random() & 0xff);
		CHECK_NOTHROW(read_safely(damaged));
	}
}
