#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace parallel
{
// Calls the function with every number below the count, on several threads and in no particular order, and returns when all are done. If some throw, one of these
// exceptions comes out of it in the end.
template<class Function>
void for_each(std::size_t count, const Function& function)
{
	const std::size_t thread_count = std::min(count, std::size_t(std::max(std::thread::hardware_concurrency() * 3 / 4, 1u)));
	std::atomic<std::size_t> next = 0;
	std::mutex mutex;
	std::exception_ptr error;
	const auto work = [&]
	{
		for (std::size_t i = next++; i < count; i = next++)
		{
			try
			{
				function(i);
			}
			catch (...)
			{
				const std::scoped_lock lock(mutex);
				error = std::current_exception();
			}
		}
	};
	{
		std::vector<std::jthread> threads;
		// this one works as well
		for (std::size_t i = 1; i < thread_count; i++) threads.emplace_back(work);
		work();
	}
	if (error) std::rethrow_exception(error);
}
} // namespace parallel
