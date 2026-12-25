#include "story/story_machine.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

#include "formats/text.hpp"

namespace story
{
namespace
{
using formats::OsirisStory;

// rules that call each other without an end are a mistake in the story, or in the game
constexpr int max_depth = 100;

bool is_none(const Value& value)
{
	return value.index() == 0;
}

std::string get_key(std::string_view name, std::size_t parameter_count)
{
	return std::format("{}/{}", formats::to_lower(name), parameter_count);
}

std::optional<double> get_number(const Value& value)
{
	if (const int32_t* const integer = std::get_if<int32_t>(&value)) return double(*integer);
	if (const float* const real = std::get_if<float>(&value)) return double(*real);
	return std::nullopt;
}

int32_t to_integer(double number)
{
	if (std::isnan(number)) return 0;
	return int32_t(std::clamp(number, double(std::numeric_limits<int32_t>::min()), double(std::numeric_limits<int32_t>::max())));
}

// the names of goals have spaces around them
std::string normalize_goal(std::string_view name)
{
	const std::size_t start = std::min(name.find_first_not_of(' '), name.size());
	return formats::to_lower(name.substr(start, name.find_last_not_of(' ') + 1 - start));
}
} // namespace

bool are_equal(const Value& a, const Value& b)
{
	const std::string* const text_a = std::get_if<std::string>(&a);
	const std::string* const text_b = std::get_if<std::string>(&b);
	if (text_a && text_b)
	{
		constexpr auto to_lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
		return std::ranges::equal(*text_a, *text_b, {}, to_lower, to_lower);
	}
	if (a.index() == b.index()) return a == b;
	const std::optional<double> number_a = get_number(a);
	return number_a && number_a == get_number(b);
}

std::vector<std::pair<std::string, Tuple>> find_expected_events(const OsirisStory& story)
{
	std::vector<std::pair<std::string, Tuple>> events;
	const auto add = [&](uint32_t node, uint32_t adapter)
	{
		const OsirisStory::Source* const source = std::get_if<OsirisStory::Source>(&story.nodes[node]);
		if (!source || !std::ranges::any_of(story.functions, [&](const OsirisStory::Function& function) { return function.kind == OsirisStory::FunctionKind::Event && function.name == source->name && function.types.size() == source->parameter_count; })) return;
		Tuple parameters(source->parameter_count, int32_t(1));
		for (std::size_t i = 0; i < std::min(parameters.size(), story.adapters[adapter].columns.size()); i++)
		{
			const Value& constant = story.adapters[adapter].columns[i].constant;
			if (!is_none(constant)) parameters[i] = constant;
		}
		events.emplace_back(source->name, std::move(parameters));
	};
	for (const OsirisStory::Node& node : story.nodes)
	{
		if (const OsirisStory::Join* const join = std::get_if<OsirisStory::Join>(&node)) add(join->left, join->left_adapter);
		else if (const OsirisStory::Compare* const compare = std::get_if<OsirisStory::Compare>(&node)) add(compare->parent, compare->adapter);
		else if (const OsirisStory::Rule* const rule = std::get_if<OsirisStory::Rule>(&node)) add(rule->parent, rule->adapter);
	}
	return events;
}

StoryMachine::StoryMachine(const OsirisStory& story, StoryHost& host) : story(story), host(host)
{
	for (const OsirisStory::Function& source : story.functions)
	{
		const std::string key = get_key(source.name, source.types.size());
		function_indices.try_emplace(key, functions.size());
		functions.push_back({.source = &source, .triggers = {}, .fact_key = key});
	}
	add_rules();
	state.goals.resize(story.goals.size(), GoalState::Waiting);
}

void StoryMachine::add_rules()
{
	std::vector<uint32_t> goals(story.nodes.size());
	const auto add_goal = [&](const OsirisStory::Edge& edge) { goals[edge.node] = edge.goal; };
	for (const OsirisStory::Node& node : story.nodes)
	{
		if (const OsirisStory::Source* const source = std::get_if<OsirisStory::Source>(&node)) std::ranges::for_each(source->edges, add_goal);
		else if (const OsirisStory::Join* const join = std::get_if<OsirisStory::Join>(&node)) add_goal(join->next);
		else if (const OsirisStory::Compare* const compare = std::get_if<OsirisStory::Compare>(&node)) add_goal(compare->next);
	}
	for (std::size_t i = 0; i < story.nodes.size(); i++)
	{
		const OsirisStory::Rule* const source = std::get_if<OsirisStory::Rule>(&story.nodes[i]);
		if (!source) continue;
		Rule rule{.goal = goals[i], .variables = &source->variables};
		if (!add_conditions(source->parent, source->adapter, false, rule))
		{
			problems.push_back(std::format("Rule {} of the story can't be used", i));
			continue;
		}
		rule.calls = prepare(source->calls);
		// whatever makes one of the conditions true can be what the rule waits for
		for (std::size_t j = 0; j < rule.conditions.size(); j++)
		{
			const Condition& condition = rule.conditions[j];
			if (condition.kind == Condition::Kind::Source && !condition.is_negated) functions[condition.function].triggers.push_back({.rule = rules.size(), .condition = j});
		}
		rules.push_back(std::move(rule));
	}
}

// from the first condition to the last one; the numbers of the variables are the same in all nodes of a rule
bool StoryMachine::add_conditions(uint32_t node, uint32_t adapter, bool is_negated, Rule& rule)
{
	// a damaged story could go around in circles
	constexpr std::size_t max_conditions = 200;
	if (rule.conditions.size() > max_conditions) return false;
	if (const OsirisStory::Source* const source = std::get_if<OsirisStory::Source>(&story.nodes[node]))
	{
		const auto function = function_indices.find(get_key(source->name, source->parameter_count));
		Condition condition{.is_negated = is_negated, .columns = story.adapters[adapter].columns};
		if (function == function_indices.end()) return false;
		condition.function = function->second;
		condition.columns.resize(source->parameter_count);
		rule.conditions.push_back(std::move(condition));
	}
	else if (const OsirisStory::Join* const join = std::get_if<OsirisStory::Join>(&story.nodes[node]))
	{
		// each step gets closer to the first condition
		if (join->left >= node || join->right >= node || !std::holds_alternative<OsirisStory::Source>(story.nodes[join->right])) return false;
		if (!add_conditions(join->left, join->left_adapter, false, rule) || !add_conditions(join->right, join->right_adapter, join->is_negated, rule)) return false;
	}
	else if (const OsirisStory::Compare* const compare = std::get_if<OsirisStory::Compare>(&story.nodes[node]))
	{
		if (compare->parent >= node || !add_conditions(compare->parent, compare->adapter, false, rule)) return false;
		rule.conditions.push_back({.kind = Condition::Kind::Compare, .columns = {}, .left = compare->left, .right = compare->right, .comparison = compare->comparison});
	}
	else return false;
	const auto is_valid = [&](const std::optional<uint32_t>& variable) { return !variable || *variable < rule.variables->size(); };
	const Condition& last = rule.conditions.back();
	return is_valid(last.left.variable) && is_valid(last.right.variable) && std::ranges::all_of(last.columns, [&](const OsirisStory::Adapter::Column& column) { return is_valid(column.variable); });
}

std::vector<StoryMachine::Call> StoryMachine::prepare(const std::vector<OsirisStory::Call>& calls)
{
	std::vector<Call> result;
	for (const OsirisStory::Call& source : calls)
	{
		Call call{.source = &source, .function = std::nullopt};
		if (const auto function = function_indices.find(get_key(source.name, source.parameters.size())); function != function_indices.end()) call.function = function->second;
		else if (!source.name.empty()) problems.push_back(std::format("The story calls {} with {} parameters, which doesn't exist", source.name, source.parameters.size()));
		result.push_back(call);
	}
	return result;
}

void StoryMachine::start()
{
	is_busy = true;
	std::vector<uint32_t> first_goals;
	for (uint32_t i = 1; i < story.goals.size(); i++)
	{
		if (state.goals[i] == GoalState::Waiting && story.goals[i].parents.empty()) first_goals.push_back(i);
	}
	// all of them at once, as the first ones already call procedures of the last ones
	for (const uint32_t goal : first_goals) state.goals[goal] = GoalState::Active;
	for (const uint32_t goal : first_goals) run_all(story.goals[goal].init_calls);
	is_busy = false;
	handle_events();
}

void StoryMachine::raise_event(std::string_view name, Tuple parameters)
{
	const auto function = function_indices.find(get_key(name, parameters.size()));
	// not every story cares about everything
	if (function == function_indices.end()) return;
	events.push_back({.function = function->second, .parameters = std::move(parameters)});
	handle_events();
}

void StoryMachine::handle_events()
{
	if (is_busy) return;
	is_busy = true;
	while (!events.empty())
	{
		const Event event = std::move(events.front());
		events.pop_front();
		fire(event.function, event.parameters);
	}
	is_busy = false;
}

void StoryMachine::fire(std::size_t function, const Tuple& tuple)
{
	if (depth >= max_depth)
	{
		problems.push_back(std::format("The rules for {} don't come to an end", functions[function].source->name));
		return;
	}
	depth++;
	for (const Trigger& trigger : functions[function].triggers)
	{
		const Rule& rule = rules[trigger.rule];
		if (state.goals[rule.goal] != GoalState::Active) continue;
		Tuple variables(rule.variables->size());
		if (match(rule.conditions[trigger.condition], tuple, variables)) solve(rule, 0, trigger.condition, variables);
	}
	depth--;
}

void StoryMachine::solve(const Rule& rule, std::size_t index, std::size_t trigger, Tuple& variables)
{
	if (index == rule.conditions.size())
	{
		// constants are among the variables as well
		Tuple values = variables;
		for (std::size_t i = 0; i < values.size(); i++)
		{
			if (is_none(values[i])) values[i] = (*rule.variables)[i];
		}
		for (const Call& call : rule.calls) run(call, values);
		return;
	}
	if (index == trigger) return solve(rule, index + 1, trigger, variables);
	const Condition& condition = rule.conditions[index];
	if (condition.kind == Condition::Kind::Compare)
	{
		if (compare(condition, variables)) solve(rule, index + 1, trigger, variables);
		return;
	}
	const Function& function = functions[condition.function];
	std::vector<Tuple> tuples;
	if (function.source->kind == OsirisStory::FunctionKind::Database)
	{
		// a copy, as the calls may change the facts
		if (const auto facts = state.facts.find(function.fact_key); facts != state.facts.end())
		{
			for (const Tuple& fact : facts->second)
			{
				Tuple candidate = variables;
				if (match(condition, fact, candidate)) tuples.push_back(fact);
			}
		}
	}
	else if (std::optional<Tuple> answer = ask(condition, variables)) tuples.push_back(std::move(*answer));
	if (condition.is_negated)
	{
		if (tuples.empty()) solve(rule, index + 1, trigger, variables);
		return;
	}
	for (const Tuple& tuple : tuples)
	{
		Tuple next = variables;
		if (match(condition, tuple, next)) solve(rule, index + 1, trigger, next);
	}
}

bool StoryMachine::match(const Condition& condition, const Tuple& tuple, Tuple& variables)
{
	for (std::size_t i = 0; i < condition.columns.size() && i < tuple.size(); i++)
	{
		const OsirisStory::Adapter::Column& column = condition.columns[i];
		if (!column.variable)
		{
			if (!is_none(column.constant) && !are_equal(column.constant, tuple[i])) return false;
			continue;
		}
		Value& variable = variables[*column.variable];
		if (is_none(variable)) variable = tuple[i];
		else if (!are_equal(variable, tuple[i])) return false;
	}
	return true;
}

bool StoryMachine::compare(const Condition& condition, const Tuple& variables)
{
	using enum OsirisStory::Comparison;
	const Value& left = condition.left.variable ? variables[*condition.left.variable] : condition.left.value;
	const Value& right = condition.right.variable ? variables[*condition.right.variable] : condition.right.value;
	if (condition.comparison == Equal) return are_equal(left, right);
	if (condition.comparison == NotEqual) return !are_equal(left, right);
	const std::optional<double> left_number = get_number(left);
	const std::optional<double> right_number = get_number(right);
	if (!left_number || !right_number) return false;
	switch (condition.comparison)
	{
		case Less: return *left_number < *right_number;
		case LessOrEqual: return *left_number <= *right_number;
		case Greater: return *left_number > *right_number;
		default: return *left_number >= *right_number;
	}
}

std::optional<Tuple> StoryMachine::ask(const Condition& condition, const Tuple& variables)
{
	const OsirisStory::Function& function = *functions[condition.function].source;
	// events and procedures are only true in the moment in which they happen
	if (function.kind != OsirisStory::FunctionKind::Query) return std::nullopt;
	Tuple parameters(condition.columns.size());
	for (std::size_t i = 0; i < parameters.size(); i++)
	{
		if (i < function.is_answer.size() && function.is_answer[i]) continue;
		const OsirisStory::Adapter::Column& column = condition.columns[i];
		parameters[i] = column.variable ? variables[*column.variable] : column.constant;
	}
	const std::optional<bool> calculated = calculate(formats::to_lower(function.name), parameters);
	if (!(calculated ? *calculated : host.query(function.name, parameters))) return std::nullopt;
	Tuple check = variables;
	return match(condition, parameters, check) ? std::optional(std::move(parameters)) : std::nullopt;
}

// Questions that don't need the game: the first parameter doesn't matter, the last one is the answer. None if it isn't one of them.
std::optional<bool> StoryMachine::calculate(const std::string& name, Tuple& parameters)
{
	const auto get = [&](std::size_t index) { return index < parameters.size() ? get_number(parameters[index]).value_or(0.0) : 0.0; };
	if (name == "integersum") parameters.back() = to_integer(get(1) + get(2));
	else if (name == "integersubtract") parameters.back() = to_integer(get(1) - get(2));
	else if (name == "integerproduct") parameters.back() = to_integer(get(1) * get(2));
	else if (name == "integermin") parameters.back() = to_integer(std::min(get(1), get(2)));
	else if (name == "integermax") parameters.back() = to_integer(std::max(get(1), get(2)));
	else if (name == "integerdivide" || name == "realdivide")
	{
		if (get(2) == 0.0) return false;
		if (name == "realdivide") parameters.back() = float(get(1) / get(2));
		else parameters.back() = to_integer(get(1) / get(2));
	}
	else if (name == "realsum") parameters.back() = float(get(1) + get(2));
	else if (name == "realsubtract") parameters.back() = float(get(1) - get(2));
	else if (name == "realmin") parameters.back() = float(std::min(get(1), get(2)));
	else if (name == "realmax") parameters.back() = float(std::max(get(1), get(2)));
	else if (name == "realproduct") parameters.back() = float(get(1) * get(2));
	else if (name == "integer") parameters.back() = to_integer(get(1));
	else if (name == "real") parameters.back() = float(get(1));
	else if (name == "random")
	{
		// at least 0 and less than the number
		state.random = state.random * 6364136223846793005u + 1442695040888963407u;
		const uint32_t count = uint32_t(std::max(to_integer(get(1)), 1));
		parameters.back() = int32_t((state.random >> 33u) % count);
	}
	else return std::nullopt;
	return true;
}

void StoryMachine::run(const Call& call, const Tuple& variables)
{
	const OsirisStory::Call& source = *call.source;
	if (source.name.empty()) return complete_goal(source.goal);
	if (!call.function) return;
	Tuple parameters;
	for (const OsirisStory::Parameter& parameter : source.parameters) parameters.push_back(parameter.variable ? variables[*parameter.variable] : parameter.value);
	const Function& function = functions[*call.function];
	switch (function.source->kind)
	{
		case OsirisStory::FunctionKind::Database: return change_fact(function, *call.function, std::move(parameters), source.is_removal);
		case OsirisStory::FunctionKind::Procedure: return fire(*call.function, parameters);
		case OsirisStory::FunctionKind::Call: return host.call(function.source->name, parameters);
		default: break;
	}
	const std::string name = formats::to_lower(source.name);
	const std::string* const goal_name = parameters.empty() ? nullptr : std::get_if<std::string>(&parameters[0]);
	const std::optional<uint32_t> goal = goal_name ? find_goal(*goal_name) : std::nullopt;
	const bool completes = name == "syscompletegoal";
	if (!completes && name != "sysactivategoal") problems.push_back(std::format("The story can't call {}", source.name));
	// some goals were left out of the game, but not what refers to them
	else if (goal && completes) complete_goal(*goal);
	else if (goal) begin_goal(*goal);
}

void StoryMachine::run_all(const std::vector<OsirisStory::Call>& calls)
{
	for (const Call& call : prepare(calls)) run(call, {});
}

void StoryMachine::change_fact(const Function& function, std::size_t index, Tuple tuple, bool is_removal)
{
	std::vector<Tuple>& facts = state.facts[function.fact_key];
	const auto is_same = [&](const Tuple& fact) { return std::ranges::equal(fact, tuple, are_equal); };
	if (is_removal)
	{
		std::erase_if(facts, is_same);
		return;
	}
	// it is nothing new
	if (std::ranges::any_of(facts, is_same)) return;
	facts.push_back(tuple);
	fire(index, tuple);
}

void StoryMachine::begin_goal(uint32_t goal)
{
	if (state.goals[goal] != GoalState::Waiting) return;
	state.goals[goal] = GoalState::Active;
	run_all(story.goals[goal].init_calls);
}

void StoryMachine::complete_goal(uint32_t goal)
{
	if (state.goals[goal] == GoalState::Completed) return;
	state.goals[goal] = GoalState::Completed;
	run_all(story.goals[goal].exit_calls);
	for (uint32_t i = 1; i < story.goals.size(); i++)
	{
		if (std::ranges::contains(story.goals[i].parents, goal)) begin_goal(i);
	}
}

std::optional<uint32_t> StoryMachine::find_goal(std::string_view name) const
{
	const std::string wanted = normalize_goal(name);
	for (uint32_t i = 1; i < story.goals.size(); i++)
	{
		if (normalize_goal(story.goals[i].name) == wanted) return i;
	}
	return std::nullopt;
}

std::optional<StoryMachine::GoalState> StoryMachine::get_goal_state(std::string_view name) const
{
	const std::optional<uint32_t> goal = find_goal(name);
	return goal ? std::optional(state.goals[*goal]) : std::nullopt;
}

bool StoryMachine::has_fact(std::string_view name, std::span<const Value> values) const
{
	const auto facts = state.facts.find(get_key(name, values.size()));
	return facts != state.facts.end() && std::ranges::any_of(facts->second, [&](const Tuple& fact) { return std::ranges::equal(fact, values, are_equal); });
}

std::vector<std::string> StoryMachine::take_problems()
{
	return std::exchange(problems, {});
}
} // namespace story
