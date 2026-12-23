#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

struct lua_State;

namespace sim
{
using ScriptValue = std::variant<std::monostate, bool, double, std::string>;

// a function that has begun and may be waiting for something
class ScriptRun
{
public:
	~ScriptRun();
	ScriptRun(const ScriptRun&) = delete;
	ScriptRun& operator=(const ScriptRun&) = delete;

private:
	friend class ScriptHost;
	ScriptRun(lua_State* main_state, lua_State* state, int reference) : main_state(main_state), state(state), reference(reference) {}

	lua_State* main_state = nullptr;
	lua_State* state = nullptr;
	// keeps it from being collected
	int reference = 0;
	bool has_begun = false;
};

// Runs the game's scripts, which are written in Lua 5.1. A script is a file with functions that tell what a character does in a certain situation. They call functions
// of the table "Script". Some of these take time: the script waits until resume() is called.
class ScriptHost
{
public:
	struct Result
	{
		// what the function returns, unless it waits: then these are given to resume()
		std::vector<ScriptValue> values;
		bool waits = false;
	};
	// may throw a std::exception, which ends the script
	using Function = std::function<Result(std::span<const ScriptValue>)>;
	enum class Status
	{
		Waiting,
		Finished,
		Failed
	};

	// It gets the names of files, such as "StandGuard.lua", and returns their text. Runs the library that all scripts use, and throws a std::runtime_error if that fails.
	explicit ScriptHost(std::function<std::optional<std::string>(const std::string&)> read_file);
	~ScriptHost();
	ScriptHost(const ScriptHost&) = delete;
	ScriptHost& operator=(const ScriptHost&) = delete;

	void set_function(const std::string& name, Function function);
	// a global variable for all scripts, whose first number has the index 1
	void set_list(const std::string& name, std::span<const double> numbers);
	// Whether the file exists, is valid and has this function. It is loaded if necessary; the problems get what is wrong with it.
	bool has_function(const std::string& file, const std::string& function);
	// None if there is no such function. It has to end before the host does, and does nothing before the first call of resume().
	std::unique_ptr<ScriptRun> start(const std::string& file, const std::string& function, std::span<const ScriptValue> arguments);
	// until it waits again or is over; the values are what the function returns that it waited for
	Status resume(ScriptRun& run, std::span<const ScriptValue> values);
	// what went wrong since the last call
	std::vector<std::string> take_problems();

private:
	struct StateDeleter
	{
		void operator()(lua_State* state) const;
	};

	std::function<std::optional<std::string>(const std::string&)> read_file;
	std::unique_ptr<lua_State, StateDeleter> state;
	std::unordered_map<std::string, Function> functions;
	// by name in lower case, the reference of the table with their functions; none if the file can't be used
	std::unordered_map<std::string, std::optional<int>> scripts;
	std::vector<std::string> problems;

	std::optional<int> load(const std::string& file);
	bool push_function(const std::string& file, const std::string& function);
	static int call(lua_State* state);
	static int fail_to_index(lua_State* state);
};
} // namespace sim
