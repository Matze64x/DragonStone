#include <atomic>
#include <cstddef>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "parallel/for_each.hpp"
#include "parallel/shared_cache.hpp"

TEST_CASE("everything is done once, on however many threads")
{
	std::vector<int> counts(1000, 0);
	parallel::for_each(counts.size(), [&](std::size_t i) { counts[i]++; });
	CHECK(counts == std::vector<int>(1000, 1));
	parallel::for_each(0, [](std::size_t) { FAIL("there is nothing to do"); });
}

TEST_CASE("an exception comes out in the end, after all others are done")
{
	std::atomic<int> count = 0;
	const auto work = [&](std::size_t i)
	{
		count++;
		if (i == 5) throw std::runtime_error("the fifth");
	};
	CHECK_THROWS_AS(parallel::for_each(100, work), std::runtime_error);
	CHECK(count == 100);
}

TEST_CASE("things in a shared cache are made once for all threads")
{
	parallel::SharedCache<int> cache(false);
	std::atomic<int> count = 0;
	const auto make = [&]
	{
		count++;
		return std::make_shared<const int>(7);
	};
	std::vector<std::shared_ptr<const int>> found(200);
	parallel::for_each(found.size(), [&](std::size_t i) { found[i] = cache.get("seven", make); });
	CHECK(count == 1);
	for (const std::shared_ptr<const int>& value : found) CHECK(value == found.front());
	// nobody has it anymore
	found.clear();
	cache.clean_up();
	CHECK(*cache.get("seven", make) == 7);
	CHECK(count == 2);
}

TEST_CASE("a shared cache can keep things until it is cleaned up")
{
	parallel::SharedCache<int> cache(true);
	int count = 0;
	const auto make = [&] { return std::make_shared<const int>(++count); };
	cache.get("a", make);
	const std::shared_ptr<const int> used = cache.get("b", make);
	CHECK(*cache.get("a", make) == 1);
	cache.clean_up();
	CHECK(*cache.get("a", make) == 3);
	CHECK(*cache.get("b", make) == 2);
}

TEST_CASE("what can't be made is tried again the next time")
{
	parallel::SharedCache<int> cache(true);
	CHECK_THROWS_AS(cache.get("a", []() -> std::shared_ptr<const int> { throw std::runtime_error("damaged"); }), std::runtime_error);
	CHECK(*cache.get("a", [] { return std::make_shared<const int>(1); }) == 1);
}
