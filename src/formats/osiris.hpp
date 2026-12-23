#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace formats
{
// The compiled story of an episode (see docs/formats/osiris.md): rules that react to what happens in the game. The numbers of nodes, adapters, databases and goals are
// checked: they are 0 for none, or else those of something that exists.
struct OsirisStory
{
	// none, a number or a text; the names of things in the game are texts as well
	using Value = std::variant<std::monostate, int32_t, float, std::string>;

	enum class FunctionKind : uint8_t
	{
		// what the game tells
		Event = 1,
		// what the game answers
		Query = 2,
		// what the game is told to do
		Call = 3,
		// facts that the story remembers
		Database = 4,
		// a part of the story that other parts call
		Procedure = 5,
		SystemQuery = 6,
		SystemCall = 7
	};
	struct Function
	{
		std::string name;
		FunctionKind kind = FunctionKind::Event;
		// whose tuples are those of the function
		uint32_t node = 0;
		// the type of each parameter: 1 a whole number, 2 a number, all others texts
		std::vector<uint32_t> types;
		// for queries, whether the parameter is an answer
		std::vector<bool> is_answer;
	};

	struct Parameter
	{
		Value value;
		// among the variables of the rule, instead of the value
		std::optional<uint32_t> variable;
	};
	struct Call
	{
		// empty if a goal is completed instead
		std::string name;
		std::vector<Parameter> parameters;
		// for a database: the fact is removed
		bool is_removal = false;
		uint32_t goal = 0;
	};

	// a way from a node to the next
	struct Edge
	{
		uint32_t node = 0;
		uint32_t goal = 0;
	};
	// An event, a procedure, a database or a query: the first and the last ones have edges to where their tuples go.
	struct Source
	{
		std::string name;
		uint32_t parameter_count = 0;
		std::vector<Edge> edges;
	};
	// Both have to be true, or the left one has to be and the right one must not.
	struct Join
	{
		uint32_t left = 0;
		uint32_t right = 0;
		uint32_t left_adapter = 0;
		uint32_t right_adapter = 0;
		bool is_negated = false;
		Edge next;
	};
	enum class Comparison : uint8_t
	{
		Less,
		LessOrEqual,
		Greater,
		GreaterOrEqual,
		Equal,
		NotEqual
	};
	struct Compare
	{
		uint32_t parent = 0;
		uint32_t adapter = 0;
		Parameter left;
		Parameter right;
		Comparison comparison = Comparison::Equal;
		Edge next;
	};
	struct Rule
	{
		uint32_t parent = 0;
		uint32_t adapter = 0;
		std::vector<Call> calls;
		// for each variable, its value if it always has the same one
		std::vector<Value> variables;
	};
	using Node = std::variant<std::monostate, Source, Join, Compare, Rule>;

	// How the columns of a node's tuple belong to the variables of what comes next.
	struct Adapter
	{
		struct Column
		{
			Value constant;
			// it has to be the same as this one's value instead of the constant; nothing matters if there is neither
			std::optional<uint32_t> variable;
		};

		std::vector<Column> columns;
	};

	struct Goal
	{
		std::string name;
		// it only begins when one of them is completed
		std::vector<uint32_t> parents;
		std::vector<Call> init_calls;
		std::vector<Call> exit_calls;
	};

	std::vector<Function> functions;
	// the index is the number, so the first one doesn't exist
	std::vector<Node> nodes;
	std::vector<Adapter> adapters;
	std::vector<Goal> goals;
};

// throws a FormatError if the data isn't valid
OsirisStory read_osiris(std::span<const std::byte> data);
} // namespace formats
