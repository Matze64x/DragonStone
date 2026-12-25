#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "story/story_machine.hpp"

namespace
{
using formats::OsirisStory;
using story::Tuple;
using story::Value;
using Kind = OsirisStory::FunctionKind;

// a column of a condition or a parameter of a call: a variable or a value
struct Variable
{
	uint32_t index = 0;
};
using Column = std::variant<std::monostate, Variable, Value>;

Column operator""_v(unsigned long long index)
{
	return Variable{uint32_t(index)};
}

Column text(const std::string& value)
{
	return Value(value);
}

Column number(int value)
{
	return Value(int32_t(value));
}

struct TestCondition
{
	std::string name;
	std::vector<Column> columns;
	bool is_negated = false;
};

struct TestCall
{
	std::string name;
	std::vector<Column> parameters;
	bool is_removal = false;
	uint32_t goal = 0;
};

// puts together what the original's compiler would have made of the rules
class TestStory
{
public:
	OsirisStory story;

	TestStory()
	{
		story.nodes.emplace_back();
		story.adapters.emplace_back();
		story.goals.emplace_back();
	}

	void add_function(const std::string& name, Kind kind, uint32_t parameter_count, std::vector<bool> is_answer = {})
	{
		story.functions.push_back({.name = name, .kind = kind, .node = uint32_t(story.nodes.size()), .types = std::vector<uint32_t>(parameter_count, 3), .is_answer = std::move(is_answer)});
		story.nodes.emplace_back(OsirisStory::Source{.name = name, .parameter_count = parameter_count, .edges = {}});
	}

	uint32_t add_goal(const std::string& name, const std::vector<TestCall>& init_calls = {}, const std::vector<TestCall>& exit_calls = {}, std::vector<uint32_t> parents = {})
	{
		story.goals.push_back({.name = name, .parents = std::move(parents), .init_calls = to_calls(init_calls), .exit_calls = to_calls(exit_calls)});
		return uint32_t(story.goals.size() - 1);
	}

	void add_rule(uint32_t goal, uint32_t variable_count, const std::vector<TestCondition>& conditions, const std::vector<TestCall>& calls)
	{
		uint32_t parent = find(conditions[0].name);
		uint32_t adapter = add_adapter(conditions[0]);
		for (std::size_t i = 1; i < conditions.size(); i++)
		{
			const uint32_t right = find(conditions[i].name);
			const uint32_t node = uint32_t(story.nodes.size());
			story.nodes.emplace_back(OsirisStory::Join{.left = parent, .right = right, .left_adapter = adapter, .right_adapter = add_adapter(conditions[i]), .is_negated = conditions[i].is_negated, .next = {.node = node + 1, .goal = goal}});
			connect(parent, node, goal);
			connect(right, node, goal);
			parent = node;
			adapter = 0;
		}
		connect(parent, uint32_t(story.nodes.size()), goal);
		story.nodes.emplace_back(OsirisStory::Rule{.parent = parent, .adapter = adapter, .calls = to_calls(calls), .variables = std::vector<Value>(variable_count)});
	}

private:
	uint32_t find(const std::string& name)
	{
		for (uint32_t i = 0; i < story.nodes.size(); i++)
		{
			const OsirisStory::Source* const source = std::get_if<OsirisStory::Source>(&story.nodes[i]);
			if (source && source->name == name) return i;
		}
		throw std::runtime_error("There is no function " + name);
	}
	uint32_t add_adapter(const TestCondition& condition)
	{
		OsirisStory::Adapter& adapter = story.adapters.emplace_back();
		for (const Column& column : condition.columns)
		{
			OsirisStory::Adapter::Column& next = adapter.columns.emplace_back();
			if (const Variable* const variable = std::get_if<Variable>(&column)) next.variable = variable->index;
			else if (const Value* const value = std::get_if<Value>(&column)) next.constant = *value;
		}
		return uint32_t(story.adapters.size() - 1);
	}
	void connect(uint32_t from, uint32_t to, uint32_t goal)
	{
		if (OsirisStory::Source* const source = std::get_if<OsirisStory::Source>(&story.nodes[from])) source->edges.push_back({.node = to, .goal = goal});
	}
	static std::vector<OsirisStory::Call> to_calls(const std::vector<TestCall>& calls)
	{
		std::vector<OsirisStory::Call> result;
		for (const TestCall& call : calls)
		{
			OsirisStory::Call& next = result.emplace_back(OsirisStory::Call{.name = call.name, .parameters = {}, .is_removal = call.is_removal, .goal = call.goal});
			for (const Column& column : call.parameters)
			{
				OsirisStory::Parameter& parameter = next.parameters.emplace_back();
				if (const Variable* const variable = std::get_if<Variable>(&column)) parameter.variable = variable->index;
				else if (const Value* const value = std::get_if<Value>(&column)) parameter.value = *value;
			}
		}
		return result;
	}
};

class TestGame : public story::StoryHost
{
public:
	std::vector<Tuple> said;
	// raised by the next call
	story::StoryMachine* machine = nullptr;

	void call(const std::string& name, std::span<const Value> parameters) override
	{
		if (name == "Say") said.emplace_back(parameters.begin(), parameters.end());
		else if (machine) machine->raise_event("Enter", Tuple(parameters.begin(), parameters.end()));
	}
	bool query(const std::string&, std::span<Value> parameters) override
	{
		// everybody has 5 gold, except for the poor
		if (story::are_equal(parameters[0], std::string("Poor"))) return false;
		parameters[1] = int32_t(5);
		return true;
	}
};

TestStory make_story()
{
	TestStory test;
	test.add_function("Enter", Kind::Event, 1);
	test.add_function("Visited", Kind::Database, 1);
	test.add_function("Friend", Kind::Database, 2);
	test.add_function("Greet", Kind::Procedure, 1);
	test.add_function("Say", Kind::Call, 1);
	test.add_function("Move", Kind::Call, 1);
	test.add_function("GetGold", Kind::Query, 2, {false, true});
	test.add_function("IntegerSum", Kind::Query, 4, {false, false, false, true});
	test.add_function("SysCompleteGoal", Kind::SystemCall, 1);
	return test;
}
} // namespace

TEST_CASE("a rule waits for an event and looks at the facts")
{
	TestStory test = make_story();
	const uint32_t goal = test.add_goal("Village");
	test.add_rule(goal, 1, {{"Enter", {0_v}}, {"Visited", {0_v}, true}}, {{"Visited", {0_v}}, {"Say", {0_v}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	// it hasn't begun
	machine.raise_event("Enter", {std::string("Rose")});
	CHECK(game.said.empty());
	machine.start();
	machine.raise_event("Enter", {std::string("Rose")});
	machine.raise_event("Enter", {std::string("ROSE")});
	machine.raise_event("Enter", {std::string("Sue")});
	CHECK(game.said == std::vector<Tuple>{{std::string("Rose")}, {std::string("Sue")}});
	const Tuple rose{std::string("rose")};
	CHECK(machine.has_fact("visited", rose));
	CHECK(machine.take_problems().empty());
}

TEST_CASE("a rule is done for all ways in which it is true")
{
	TestStory test = make_story();
	const uint32_t goal = test.add_goal("Village", {{"Friend", {text("Rose"), text("Sue")}}, {"Friend", {text("Rose"), text("Peggy")}}, {"Friend", {text("Arnold"), text("Sue")}}});
	test.add_rule(goal, 2, {{"Enter", {0_v}}, {"Friend", {0_v, 1_v}}}, {{"Say", {1_v}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	machine.start();
	machine.raise_event("Enter", {std::string("Rose")});
	CHECK(game.said == std::vector<Tuple>{{std::string("Sue")}, {std::string("Peggy")}});
}

TEST_CASE("new facts are events as well, wherever they are in the rule")
{
	TestStory test = make_story();
	const uint32_t goal = test.add_goal("Village");
	test.add_rule(goal, 2, {{"Visited", {0_v}}, {"Friend", {0_v, 1_v}}}, {{"Say", {1_v}}});
	test.add_rule(goal, 1, {{"Enter", {0_v}}}, {{"Visited", {0_v}}});
	test.add_rule(goal, 1, {{"Enter", {0_v}}}, {{"Friend", {0_v, text("Sue")}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	machine.start();
	machine.raise_event("Enter", {std::string("Rose")});
	CHECK(game.said == std::vector<Tuple>{{std::string("Sue")}});
	// there is nothing new anymore
	machine.raise_event("Enter", {std::string("Rose")});
	CHECK(game.said.size() == 1);
}

TEST_CASE("facts can be removed")
{
	TestStory test = make_story();
	const uint32_t goal = test.add_goal("Village", {{"Visited", {text("Rose")}}});
	test.add_rule(goal, 1, {{"Enter", {0_v}}, {"Visited", {0_v}}}, {{"Visited", {0_v}, true}, {"Say", {0_v}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	machine.start();
	machine.raise_event("Enter", {std::string("rose")});
	machine.raise_event("Enter", {std::string("rose")});
	CHECK(game.said.size() == 1);
	const Tuple rose{std::string("Rose")};
	CHECK_FALSE(machine.has_fact("Visited", rose));
}

TEST_CASE("procedures are parts of other rules")
{
	TestStory test = make_story();
	const uint32_t goal = test.add_goal("Village");
	test.add_rule(goal, 1, {{"Greet", {0_v}}, {"Visited", {0_v}, true}}, {{"Say", {0_v}}});
	test.add_rule(goal, 0, {{"Enter", {{}}}}, {{"Greet", {text("Rose")}}, {"Greet", {text("Sue")}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	machine.start();
	machine.raise_event("Enter", {std::string("Player")});
	CHECK(game.said == std::vector<Tuple>{{std::string("Rose")}, {std::string("Sue")}});
}

TEST_CASE("questions are answered by the game, or calculated")
{
	TestStory test = make_story();
	const uint32_t goal = test.add_goal("Village");
	test.add_rule(goal, 3, {{"Enter", {0_v}}, {"GetGold", {0_v, 1_v}}, {"IntegerSum", {{}, 1_v, number(2), 2_v}}}, {{"Say", {2_v}}});
	test.add_rule(goal, 1, {{"Enter", {0_v}}, {"GetGold", {0_v, number(6)}}}, {{"Say", {text("rich")}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	machine.start();
	machine.raise_event("Enter", {std::string("Rose")});
	machine.raise_event("Enter", {std::string("Poor")});
	CHECK(game.said == std::vector<Tuple>{{int32_t(7)}});
}

TEST_CASE("the first goals can call procedures of the last ones when they begin")
{
	TestStory test = make_story();
	test.add_goal("First", {{"Greet", {text("Rose")}}});
	const uint32_t last = test.add_goal("Procedures");
	test.add_rule(last, 1, {{"Greet", {0_v}}}, {{"Say", {0_v}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	machine.start();
	CHECK(game.said == std::vector<Tuple>{{std::string("Rose")}});
}

TEST_CASE("goals follow each other")
{
	TestStory test = make_story();
	const uint32_t first = test.add_goal("  First", {{"Say", {text("begin")}}}, {{"Say", {text("end")}}});
	const uint32_t second = test.add_goal("Second", {{"Say", {text("next")}}}, {}, {first});
	test.add_goal("Third", {{"Say", {text("last")}}}, {}, {second});
	test.add_rule(first, 1, {{"Enter", {0_v}}}, {{"", {}, false, first}, {"Say", {0_v}}});
	test.add_rule(second, 1, {{"Enter", {0_v}}}, {{"SysCompleteGoal", {text("second")}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	machine.start();
	CHECK(machine.get_goal_state("First") == story::StoryMachine::GoalState::Active);
	CHECK(machine.get_goal_state("Second") == story::StoryMachine::GoalState::Waiting);
	CHECK_FALSE(machine.get_goal_state("Fourth"));
	machine.raise_event("Enter", {std::string("Rose")});
	CHECK(machine.get_goal_state("first") == story::StoryMachine::GoalState::Completed);
	const auto say = [](const std::string& word) { return Tuple{word}; };
	CHECK(game.said == std::vector<Tuple>{say("begin"), say("end"), say("next"), say("Rose"), say("last")});
}

TEST_CASE("what the game tells in between is handled later")
{
	TestStory test = make_story();
	const uint32_t goal = test.add_goal("Village");
	test.add_rule(goal, 0, {{"Enter", {text("Rose")}}}, {{"Move", {text("Sue")}}, {"Say", {text("Rose")}}});
	test.add_rule(goal, 0, {{"Enter", {text("Sue")}}}, {{"Say", {text("Sue")}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	game.machine = &machine;
	machine.start();
	machine.raise_event("Enter", {std::string("Rose")});
	CHECK(game.said == std::vector<Tuple>{{std::string("Rose")}, {std::string("Sue")}});
}

TEST_CASE("rules without an end are stopped")
{
	TestStory test = make_story();
	const uint32_t goal = test.add_goal("Village");
	test.add_rule(goal, 1, {{"Greet", {0_v}}}, {{"Greet", {0_v}}});
	test.add_rule(goal, 1, {{"Enter", {0_v}}}, {{"Greet", {0_v}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	machine.start();
	machine.raise_event("Enter", {std::string("Rose")});
	CHECK(machine.take_problems().size() == 1);
}

TEST_CASE("a story goes on from a saved state")
{
	TestStory test = make_story();
	const uint32_t goal = test.add_goal("Village", {{"Say", {text("begin")}}});
	test.add_rule(goal, 1, {{"Enter", {0_v}}, {"Visited", {0_v}, true}}, {{"Visited", {0_v}}, {"Say", {0_v}}});
	TestGame game;
	story::StoryMachine machine(test.story, game);
	machine.start();
	machine.raise_event("Enter", {std::string("Rose")});
	TestGame other_game;
	story::StoryMachine other(test.story, other_game);
	other.restore(machine.get_state());
	other.raise_event("Enter", {std::string("Rose")});
	CHECK(other_game.said.empty());
	other.raise_event("Enter", {std::string("Sue")});
	CHECK(other_game.said.size() == 1);
}
