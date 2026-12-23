#include <array>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "sim/script_host.hpp"

namespace
{
using sim::ScriptHost;
using sim::ScriptValue;
using Status = sim::ScriptHost::Status;

class TestScripts
{
public:
	std::vector<ScriptValue> said;
	ScriptHost host;

	explicit TestScripts(std::map<std::string, std::string> files) : host([files](const std::string& name) -> std::optional<std::string>
	{
		if (name == "CoreLibrary.lua") return "function CL_Twice(Number)\n\treturn Number * 2\nend\n";
		const auto file = files.find(name);
		return file == files.end() ? std::nullopt : std::optional(file->second);
	})
	{
		host.set_function("Say", [this](std::span<const ScriptValue> arguments) -> ScriptHost::Result
		{
			said.insert(said.end(), arguments.begin(), arguments.end());
			return {};
		});
		host.set_function("Wait", [](std::span<const ScriptValue>) -> ScriptHost::Result { return {.values = {}, .waits = true}; });
		host.set_function("GivePosition", [](std::span<const ScriptValue>) -> ScriptHost::Result { return {.values = {1.0, 2.0, 3.0}}; });
		host.set_function("Fail", [](std::span<const ScriptValue>) -> ScriptHost::Result { throw std::runtime_error("it doesn't work"); });
	}
};
} // namespace

TEST_CASE("a script goes on after it has waited")
{
	TestScripts scripts({{"a.lua", "local function BehaveNormal(OwnerId)\r\n\tlocal i = 0\r\n\twhile 1 do\r\n\t\tScript.Say(OwnerId, CL_Twice(i))\r\n\t\ti = i + Script.Wait(1)\r\n\tend\r\nend"}});
	const std::array<ScriptValue, 1> owner{7.0};
	const std::unique_ptr<sim::ScriptRun> run = scripts.host.start("a.lua", "BehaveNormal", owner);
	REQUIRE(run);
	CHECK(scripts.said.empty());
	CHECK(scripts.host.resume(*run, {}) == Status::Waiting);
	CHECK(scripts.said == std::vector<ScriptValue>{7.0, 0.0});
	const std::array<ScriptValue, 1> step{5.0};
	CHECK(scripts.host.resume(*run, step) == Status::Waiting);
	CHECK(scripts.said == std::vector<ScriptValue>{7.0, 0.0, 7.0, 10.0});
	CHECK(scripts.host.take_problems().empty());
}

TEST_CASE("scripts give several values and end")
{
	TestScripts scripts({{"a.lua", "-- a comment\nlocal function Initialize(OwnerId)\n\tlocal x, y, z = Script.GivePosition()\n\tScript.Say(x + y + z, \"done\", true)\nend\n--the end"}});
	const std::unique_ptr<sim::ScriptRun> run = scripts.host.start("a.lua", "Initialize", {});
	REQUIRE(run);
	CHECK(scripts.host.resume(*run, {}) == Status::Finished);
	CHECK(scripts.said == std::vector<ScriptValue>{6.0, std::string("done"), true});
	CHECK(scripts.host.has_function("a.lua", "Initialize"));
	CHECK_FALSE(scripts.host.start("a.lua", "BehaveNormal", {}));
}

TEST_CASE("the global variables of scripts are apart from each other")
{
	TestScripts scripts({{"a.lua", "function Help()\n\treturn 1\nend\nlocal function Run()\n\tScript.Say(Help())\nend"}, {"b.lua", "function Help()\n\treturn 2\nend\nlocal function Run()\n\tScript.Say(Help())\nend"}});
	const std::unique_ptr<sim::ScriptRun> first = scripts.host.start("a.lua", "Run", {});
	const std::unique_ptr<sim::ScriptRun> second = scripts.host.start("b.lua", "Run", {});
	REQUIRE(first);
	REQUIRE(second);
	CHECK(scripts.host.resume(*first, {}) == Status::Finished);
	CHECK(scripts.host.resume(*second, {}) == Status::Finished);
	CHECK(scripts.said == std::vector<ScriptValue>{1.0, 2.0});
}

TEST_CASE("mistakes in scripts only end the script")
{
	TestScripts scripts({{"syntax.lua", "local function Run( end"}, {"unknown.lua", "local function Run()\n\tScript.Nothing()\nend"}, {"fail.lua", "local function Run()\n\tScript.Fail()\nend"}, {"endless.lua", "local function Run()\n\twhile 1 do\n\tend\nend"}});
	CHECK_FALSE(scripts.host.start("syntax.lua", "Run", {}));
	CHECK(scripts.host.take_problems().size() == 1);
	CHECK_FALSE(scripts.host.start("missing.lua", "Run", {}));
	CHECK(scripts.host.take_problems().size() == 1);
	for (const auto& [file, part] : {std::pair("unknown.lua", "Script.Nothing"), std::pair("fail.lua", "it doesn't work"), std::pair("endless.lua", "never waits")})
	{
		const std::unique_ptr<sim::ScriptRun> run = scripts.host.start(file, "Run", {});
		REQUIRE(run);
		CHECK(scripts.host.resume(*run, {}) == Status::Failed);
		const std::vector<std::string> problems = scripts.host.take_problems();
		REQUIRE(problems.size() == 1);
		CHECK(problems[0].contains(part));
	}
}

TEST_CASE("scripts can't reach out of the game")
{
	TestScripts scripts({{"a.lua", "local function Run()\n\tScript.Say(io == nil, os == nil, dofile == nil, loadfile == nil, require == nil)\nend"}});
	const std::unique_ptr<sim::ScriptRun> run = scripts.host.start("a.lua", "Run", {});
	REQUIRE(run);
	CHECK(scripts.host.resume(*run, {}) == Status::Finished);
	CHECK(scripts.said == std::vector<ScriptValue>(5, true));
}
