#pragma once

#include <cstddef>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace parallel
{
// Things that are made only once, whichever threads ask for them. If one is just being made, the others wait for it.
template<class T>
class SharedCache
{
public:
	// whether they stay when nobody else uses them, until clean_up()
	explicit SharedCache(bool keeps_all) : keeps_all(keeps_all) {}

	// Calls the function if there is none yet. If that throws, all who wait for it get the exception, and it is tried again next time. The same goes for nullptr.
	template<class Function>
	std::shared_ptr<const T> get(const std::string& key, const Function& make)
	{
		std::promise<std::shared_ptr<const T>> promise;
		std::shared_future<std::shared_ptr<const T>> other;
		{
			const std::scoped_lock lock(mutex);
			Entry& entry = entries[key];
			if (std::shared_ptr<const T> known = entry.value.lock()) return known;
			if (entry.pending.valid()) other = entry.pending;
			else entry.pending = promise.get_future().share();
		}
		if (other.valid()) return other.get();
		try
		{
			std::shared_ptr<const T> value = make();
			{
				const std::scoped_lock lock(mutex);
				Entry& entry = entries[key];
				entry.value = value;
				if (keeps_all) entry.kept = value;
				entry.pending = {};
			}
			promise.set_value(value);
			return value;
		}
		catch (...)
		{
			{
				const std::scoped_lock lock(mutex);
				entries.erase(key);
			}
			promise.set_exception(std::current_exception());
			throw;
		}
	}

	// forgets those that nobody else uses anymore
	void clean_up()
	{
		const std::scoped_lock lock(mutex);
		std::erase_if(entries, [](const auto& entry) { return !entry.second.pending.valid() && (entry.second.kept ? entry.second.kept.use_count() == 1 : entry.second.value.expired()); });
	}

private:
	struct Entry
	{
		std::weak_ptr<const T> value;
		std::shared_ptr<const T> kept;
		std::shared_future<std::shared_ptr<const T>> pending;
	};

	bool keeps_all;
	std::mutex mutex;
	std::unordered_map<std::string, Entry> entries;
};
} // namespace parallel
