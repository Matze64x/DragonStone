#pragma once

#include <chrono>
#include <string>

// Measures how long parts of the program take, which --profile shows at the end. Costs nearly nothing as long as nobody has asked for it.
// Threads can share it.
namespace profile
{
void enable();
bool is_enabled();
void add(const char* name, float milliseconds);
// a line for each name: how often it was measured, the sum, the median, the 95th of 100 and the longest one, in milliseconds
std::string report();

// from here to the end of the block; the name has to outlive the program's other data, as a literal does
class Scope
{
public:
	explicit Scope(const char* name) : name(is_enabled() ? name : nullptr)
	{
		if (this->name) start = std::chrono::steady_clock::now();
	}
	~Scope()
	{
		if (name) add(name, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count());
	}
	Scope(const Scope&) = delete;
	Scope& operator=(const Scope&) = delete;

private:
	const char* name;
	std::chrono::steady_clock::time_point start;
};
} // namespace profile
