#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "formats/osiris.hpp"

namespace story
{
using Value = formats::OsirisStory::Value;
using Tuple = std::vector<Value>;

// The case of texts doesn't matter, and a whole number can be the same as another one.
bool are_equal(const Value& a, const Value& b);

// The game, as the story sees it.
class StoryHost
{
public:
	virtual ~StoryHost() = default;
	// Something that the story tells the game to do. It may raise events, which are handled later.
	virtual void call(const std::string& name, std::span<const Value> parameters) = 0;
	// A question. The parameters that are answers have no value yet. Returns false if there is no answer, or it is no.
	virtual bool query(const std::string& name, std::span<Value> parameters) = 0;
};

// The events that the rules of a story wait for, with the parameters that they need, for tests. Those that can be anything are missing or 1.
std::vector<std::pair<std::string, Tuple>> find_expected_events(const formats::OsirisStory& story);

// Runs the rules of a story. A rule belongs to a goal, which has to be active. It begins with an event, a new fact or a call of a procedure, and does its calls once for
// each way in which all of its conditions are true.
class StoryMachine
{
public:
	enum class GoalState : uint8_t
	{
		Waiting,
		Active,
		Completed
	};
	// everything that changes, so that it can be saved
	struct State
	{
		// by number; the first one doesn't exist
		std::vector<GoalState> goals;
		// by the name of the database in lower case and its count of columns, such as "hasaccepted/2"
		std::unordered_map<std::string, std::vector<Tuple>> facts;
		// for random numbers
		uint64_t random = 0x853c49e6748fea9bu;
	};

	// they have to outlive it
	StoryMachine(const formats::OsirisStory& story, StoryHost& host);

	// begins all goals that don't wait for others
	void start();
	// Something has happened. If it happens while the story is still busy with something else, it is handled after that.
	void raise_event(std::string_view name, Tuple parameters);
	const State& get_state() const { return state; }
	// instead of start()
	void restore(State saved) { state = std::move(saved); }
	bool has_fact(std::string_view name, std::span<const Value> values) const;
	std::optional<GoalState> get_goal_state(std::string_view name) const;
	// what went wrong since the last call
	std::vector<std::string> take_problems();

private:
	struct Condition
	{
		enum class Kind : uint8_t
		{
			Source,
			Compare
		};

		Kind kind = Kind::Source;
		bool is_negated = false;
		// among the functions
		std::size_t function = 0;
		std::vector<formats::OsirisStory::Adapter::Column> columns;
		// for a comparison
		formats::OsirisStory::Parameter left;
		formats::OsirisStory::Parameter right;
		formats::OsirisStory::Comparison comparison = formats::OsirisStory::Comparison::Equal;
	};
	struct Call
	{
		const formats::OsirisStory::Call* source = nullptr;
		// none if there is no such function, or if a goal is completed
		std::optional<std::size_t> function;
	};
	struct Rule
	{
		uint32_t goal = 0;
		const std::vector<Value>* variables = nullptr;
		std::vector<Condition> conditions;
		std::vector<Call> calls;
	};
	struct Trigger
	{
		std::size_t rule = 0;
		std::size_t condition = 0;
	};
	struct Function
	{
		const formats::OsirisStory::Function* source = nullptr;
		// what waits for its tuples
		std::vector<Trigger> triggers;
		// for a database
		std::string fact_key;
	};
	struct Event
	{
		std::size_t function = 0;
		Tuple parameters;
	};

	const formats::OsirisStory& story;
	StoryHost& host;
	std::vector<Function> functions;
	// by name in lower case and count of parameters
	std::unordered_map<std::string, std::size_t> function_indices;
	std::vector<Rule> rules;
	State state;
	std::deque<Event> events;
	bool is_busy = false;
	int depth = 0;
	std::vector<std::string> problems;

	void add_rules();
	bool add_conditions(uint32_t node, uint32_t adapter, bool is_negated, Rule& rule);
	std::vector<Call> prepare(const std::vector<formats::OsirisStory::Call>& calls);
	void handle_events();
	void fire(std::size_t function, const Tuple& tuple);
	void solve(const Rule& rule, std::size_t condition, std::size_t trigger, Tuple& variables);
	// The variables get the values of the tuple. Returns false if it doesn't fit.
	static bool match(const Condition& condition, const Tuple& tuple, Tuple& variables);
	static bool compare(const Condition& condition, const Tuple& variables);
	std::optional<Tuple> ask(const Condition& condition, const Tuple& variables);
	std::optional<bool> calculate(const std::string& name, Tuple& parameters);
	void run(const Call& call, const Tuple& variables);
	void run_all(const std::vector<formats::OsirisStory::Call>& calls);
	void change_fact(const Function& function, std::size_t index, Tuple tuple, bool is_removal);
	void begin_goal(uint32_t goal);
	void complete_goal(uint32_t goal);
	std::optional<uint32_t> find_goal(std::string_view name) const;
};
} // namespace story
