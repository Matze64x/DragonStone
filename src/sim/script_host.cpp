#include "sim/script_host.hpp"

#include <algorithm>
#include <exception>
#include <format>
#include <stdexcept>
#include <utility>

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include "formats/text.hpp"

namespace sim
{
namespace
{
constexpr const char* library_file = "CoreLibrary.lua";
// a script that does so much without waiting for anything would never end
constexpr int max_instructions = 5'000'000;

void push(lua_State* state, const ScriptValue& value)
{
	if (const bool* const boolean = std::get_if<bool>(&value)) lua_pushboolean(state, *boolean ? 1 : 0);
	else if (const double* const number = std::get_if<double>(&value)) lua_pushnumber(state, *number);
	else if (const std::string* const text = std::get_if<std::string>(&value)) lua_pushlstring(state, text->data(), text->size());
	else lua_pushnil(state);
}

ScriptValue get(lua_State* state, int index)
{
	switch (lua_type(state, index))
	{
		case LUA_TBOOLEAN: return lua_toboolean(state, index) != 0;
		case LUA_TNUMBER: return double(lua_tonumber(state, index));
		case LUA_TSTRING:
		{
			std::size_t size = 0;
			const char* const text = lua_tolstring(state, index, &size);
			return std::string(text, size);
		}
		default: return std::monostate();
	}
}

std::string pop_error(lua_State* state)
{
	const char* const text = lua_tostring(state, -1);
	std::string error = text ? text : "unknown error";
	lua_pop(state, 1);
	return error;
}

void stop_endless_script(lua_State* state, lua_Debug*)
{
	luaL_error(state, "the script never waits");
}

// The names of the functions of a script. They are all local, so the script itself has to give them away: see load().
std::vector<std::string> find_functions(std::string_view text)
{
	constexpr std::string_view keyword = "local function ";
	std::vector<std::string> names;
	for (std::size_t position = text.find(keyword); position != std::string_view::npos; position = text.find(keyword, position + 1))
	{
		// those within other functions are indented
		if (position > 0 && text[position - 1] != '\n') continue;
		const std::string_view rest = text.substr(position + keyword.size());
		const std::string name(rest.substr(0, std::min(rest.find_first_of("( \t"), rest.size())));
		if (!name.empty() && !std::ranges::contains(names, name)) names.push_back(name);
	}
	return names;
}
} // namespace

ScriptRun::~ScriptRun()
{
	luaL_unref(main_state, LUA_REGISTRYINDEX, reference);
}

void ScriptHost::StateDeleter::operator()(lua_State* state) const
{
	lua_close(state);
}

ScriptHost::ScriptHost(std::function<std::optional<std::string>(const std::string&)> read_file) : read_file(std::move(read_file)), state(luaL_newstate())
{
	if (!state) throw std::bad_alloc();
	// nothing that reaches out of the game
	for (const auto& [name, open] : {std::pair("", luaopen_base), std::pair(LUA_TABLIBNAME, luaopen_table), std::pair(LUA_STRLIBNAME, luaopen_string), std::pair(LUA_MATHLIBNAME, luaopen_math)})
	{
		lua_pushcfunction(state.get(), open);
		lua_pushstring(state.get(), name);
		lua_call(state.get(), 1, 0);
	}
	for (const char* const name : {"dofile", "loadfile", "print"})
	{
		lua_pushnil(state.get());
		lua_setglobal(state.get(), name);
	}
	// unknown functions are found out by their names instead of an error about nil
	lua_newtable(state.get());
	lua_newtable(state.get());
	lua_pushcfunction(state.get(), fail_to_index);
	lua_setfield(state.get(), -2, "__index");
	lua_setmetatable(state.get(), -2);
	lua_setglobal(state.get(), "Script");

	const std::optional<std::string> library = this->read_file(library_file);
	if (!library) throw std::runtime_error(std::format("There is no script {}", library_file));
	if (luaL_loadbuffer(state.get(), library->data(), library->size(), library_file) != 0 || lua_pcall(state.get(), 0, 0, 0) != 0) throw std::runtime_error(pop_error(state.get()));
}

ScriptHost::~ScriptHost() = default;

int ScriptHost::fail_to_index(lua_State* state)
{
	return luaL_error(state, "there is no function Script.%s", lua_tostring(state, 2));
}

void ScriptHost::set_function(const std::string& name, Function function)
{
	// the addresses of the elements stay the same
	Function& stored = functions[name];
	stored = std::move(function);
	lua_getglobal(state.get(), "Script");
	lua_pushlightuserdata(state.get(), &stored);
	lua_pushcclosure(state.get(), call, 1);
	lua_setfield(state.get(), -2, name.c_str());
	lua_pop(state.get(), 1);
}

void ScriptHost::set_list(const std::string& name, std::span<const double> numbers)
{
	lua_createtable(state.get(), int(numbers.size()), 0);
	for (std::size_t i = 0; i < numbers.size(); i++)
	{
		lua_pushnumber(state.get(), numbers[i]);
		lua_rawseti(state.get(), -2, int(i + 1));
	}
	lua_setglobal(state.get(), name.c_str());
}

int ScriptHost::call(lua_State* state)
{
	const Function& function = *static_cast<const Function*>(lua_touserdata(state, lua_upvalueindex(1)));
	int value_count = 0;
	bool waits = false;
	bool has_failed = false;
	{
		std::vector<ScriptValue> arguments;
		for (int i = 1; i <= lua_gettop(state); i++) arguments.push_back(get(state, i));
		try
		{
			const Result result = function(arguments);
			waits = result.waits;
			value_count = waits ? 0 : int(result.values.size());
			if (!waits)
			{
				luaL_checkstack(state, value_count, "too many results");
				for (const ScriptValue& value : result.values) push(state, value);
			}
		}
		catch (const std::exception& e)
		{
			lua_pushstring(state, e.what());
			has_failed = true;
		}
	}
	if (has_failed) return lua_error(state);
	return waits ? lua_yield(state, 0) : value_count;
}

std::optional<int> ScriptHost::load(const std::string& file)
{
	const std::string key = formats::to_lower(file);
	if (const auto script = scripts.find(key); script != scripts.end()) return script->second;
	std::optional<int>& reference = scripts[key];
	std::optional<std::string> text = read_file(file);
	if (!text)
	{
		problems.push_back(std::format("There is no script {}", file));
		return reference;
	}
	std::erase(*text, '\r');
	const std::vector<std::string> names = find_functions(*text);
	*text += "\nreturn {";
	for (const std::string& name : names) *text += std::format("{} = {}, ", name, name);
	*text += "}\n";
	if (luaL_loadbuffer(state.get(), text->data(), text->size(), file.c_str()) != 0)
	{
		problems.push_back(pop_error(state.get()));
		return reference;
	}
	// its global variables are its own, but it sees those of the library
	lua_newtable(state.get());
	lua_newtable(state.get());
	lua_pushvalue(state.get(), LUA_GLOBALSINDEX);
	lua_setfield(state.get(), -2, "__index");
	lua_setmetatable(state.get(), -2);
	lua_setfenv(state.get(), -2);
	if (lua_pcall(state.get(), 0, 1, 0) != 0) problems.push_back(pop_error(state.get()));
	else reference = luaL_ref(state.get(), LUA_REGISTRYINDEX);
	return reference;
}

bool ScriptHost::push_function(const std::string& file, const std::string& function)
{
	const std::optional<int> script = load(file);
	if (!script) return false;
	lua_rawgeti(state.get(), LUA_REGISTRYINDEX, *script);
	lua_getfield(state.get(), -1, function.c_str());
	lua_remove(state.get(), -2);
	if (lua_isfunction(state.get(), -1)) return true;
	lua_pop(state.get(), 1);
	return false;
}

bool ScriptHost::has_function(const std::string& file, const std::string& function)
{
	if (!push_function(file, function)) return false;
	lua_pop(state.get(), 1);
	return true;
}

std::unique_ptr<ScriptRun> ScriptHost::start(const std::string& file, const std::string& function, std::span<const ScriptValue> arguments)
{
	if (!push_function(file, function)) return nullptr;
	lua_State* const thread = lua_newthread(state.get());
	const int reference = luaL_ref(state.get(), LUA_REGISTRYINDEX);
	std::unique_ptr<ScriptRun> run(new ScriptRun(state.get(), thread, reference));
	lua_xmove(state.get(), thread, 1);
	for (const ScriptValue& argument : arguments) push(thread, argument);
	return run;
}

ScriptHost::Status ScriptHost::resume(ScriptRun& run, std::span<const ScriptValue> values)
{
	int argument_count = 0;
	if (run.has_begun)
	{
		argument_count = int(values.size());
		for (const ScriptValue& value : values) push(run.state, value);
	}
	// the function itself is below its arguments
	else argument_count = lua_gettop(run.state) - 1;
	run.has_begun = true;
	lua_sethook(run.state, stop_endless_script, LUA_MASKCOUNT, max_instructions);
	const int status = lua_resume(run.state, argument_count);
	if (status == LUA_YIELD) return Status::Waiting;
	if (status == 0) return Status::Finished;
	problems.push_back(pop_error(run.state));
	return Status::Failed;
}

std::vector<std::string> ScriptHost::take_problems()
{
	return std::exchange(problems, {});
}
} // namespace sim
