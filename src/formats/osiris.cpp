#include "formats/osiris.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
constexpr uint8_t major_version = 1;
constexpr uint8_t minor_version = 4;
constexpr uint8_t text_key = 0xad;
constexpr uint32_t integer_type = 1;
constexpr uint32_t real_type = 2;
constexpr uint32_t text_type = 3;

enum class NodeKind : uint8_t
{
	Database = 1,
	Procedure = 2,
	Query = 3,
	And = 4,
	AndNot = 5,
	Compare = 6,
	Rule = 7
};

class Reader
{
public:
	explicit Reader(std::span<const std::byte> data) : reader(data) {}

	OsirisStory read()
	{
		read_header();
		skip_objects();
		OsirisStory story;
		constexpr std::size_t min_function_byte_size = 39;
		story.functions.resize(reader.read_count(min_function_byte_size));
		for (OsirisStory::Function& function : story.functions) read_function(function);
		read_nodes(story);
		read_adapters(story);
		skip_databases();
		read_goals(story);
		// calls that belong to no goal
		if (!read_calls().empty()) throw FormatError("The story has calls outside of its goals");
		if (reader.get_remaining() > 0) throw FormatError(std::format("{} bytes are left at the end of the story", reader.get_remaining()));
		check(story);
		return story;
	}

private:
	ByteReader reader;

	bool read_bool()
	{
		const uint8_t value = reader.read_u8();
		if (value > 1) throw FormatError(std::format("{} is neither true nor false", value));
		return value == 1;
	}

	std::string read_text()
	{
		std::string text;
		for (char c = char(reader.read_u8() ^ text_key); c != '\0'; c = char(reader.read_u8() ^ text_key)) text += c;
		return text;
	}

	void read_header()
	{
		constexpr std::size_t version_byte_size = 0x80;
		if (reader.read_u8() != 0 || !reader.read_terminated_string().starts_with("Osiris save file")) throw FormatError("The data is not a compiled story");
		const uint8_t major = reader.read_u8();
		const uint8_t minor = reader.read_u8();
		if (major != major_version || minor != minor_version) throw FormatError(std::format("Version {}.{} of stories isn't supported", major, minor));
		if (reader.read_u8() != 0) throw FormatError("The story is not little-endian");
		reader.read_u8();
		reader.read_bytes(version_byte_size);
		// what is written into the log
		reader.read_u32();
	}

	// the things in the game that the story knows; their names are in the values as well
	void skip_objects()
	{
		constexpr std::size_t min_byte_size = 18;
		const uint32_t count = reader.read_count(min_byte_size);
		for (uint32_t i = 0; i < count; i++)
		{
			read_text();
			// the type and four numbers
			reader.read_bytes(1 + 4 * sizeof(uint32_t));
		}
	}

	std::vector<uint32_t> read_types()
	{
		std::vector<uint32_t> types(reader.read_u8());
		for (uint32_t& type : types) type = reader.read_u32();
		return types;
	}

	void read_function(OsirisStory::Function& function)
	{
		// the line in the source, and how often it is used in conditions and calls
		reader.read_bytes(3 * sizeof(uint32_t));
		function.node = reader.read_u32();
		const uint8_t kind = reader.read_u8();
		if (kind < uint8_t(OsirisStory::FunctionKind::Event) || kind > uint8_t(OsirisStory::FunctionKind::SystemCall)) throw FormatError(std::format("There is no function of kind {}", kind));
		function.kind = OsirisStory::FunctionKind(kind);
		// numbers for the game
		reader.read_bytes(4 * sizeof(uint32_t));
		function.name = read_text();
		// one bit for each parameter, beginning with the highest one
		const std::span<const std::byte> answers = reader.read_bytes(reader.read_u32());
		function.types = read_types();
		for (std::size_t i = 0; i < function.types.size(); i++) function.is_answer.push_back(i / 8 < answers.size() && (uint8_t(answers[i / 8]) >> (7 - i % 8) & 1) != 0);
	}

	OsirisStory::Value read_value()
	{
		constexpr uint8_t plain = '0';
		if (const uint8_t kind = reader.read_u8(); kind != plain) throw FormatError(std::format("There is no value of kind {}", kind));
		const uint32_t type = reader.read_u32();
		if (type == 0) return {};
		if (type == integer_type) return int32_t(reader.read_u32());
		if (type == real_type) return reader.read_f32();
		if (type == text_type && !read_bool()) return {};
		return read_text();
	}

	struct TypedValue
	{
		OsirisStory::Value value;
		// for a variable
		int8_t index = -1;
		bool is_variable = false;
		bool is_adapted = false;
	};

	TypedValue read_typed_value(bool is_variable)
	{
		TypedValue result{.value = read_value(), .is_variable = is_variable};
		// whether it has a value, is an answer, is a type
		for (int i = 0; i < 3; i++) read_bool();
		if (!is_variable) return result;
		result.index = int8_t(reader.read_u8());
		// whether it is never used
		read_bool();
		result.is_adapted = read_bool();
		return result;
	}

	OsirisStory::Parameter read_parameter()
	{
		const TypedValue value = read_typed_value(read_bool());
		if (!value.is_variable || value.index < 0) return {.value = value.value, .variable = std::nullopt};
		return {.value = {}, .variable = uint32_t(value.index)};
	}

	std::vector<OsirisStory::Call> read_calls()
	{
		constexpr std::size_t min_byte_size = 5;
		std::vector<OsirisStory::Call> calls(reader.read_count(min_byte_size));
		for (OsirisStory::Call& call : calls)
		{
			call.name = read_text();
			if (!call.name.empty())
			{
				if (read_bool())
				{
					call.parameters.resize(reader.read_u8());
					for (OsirisStory::Parameter& parameter : call.parameters) parameter = read_parameter();
				}
				call.is_removal = read_bool();
			}
			call.goal = reader.read_u32();
		}
		return calls;
	}

	OsirisStory::Edge read_edge()
	{
		OsirisStory::Edge edge{.node = reader.read_u32()};
		// from which side it comes to a join
		reader.read_u32();
		edge.goal = reader.read_u32();
		return edge;
	}

	// where a node finds facts quickly
	void skip_shortcut()
	{
		reader.read_u32();
		read_edge();
		reader.read_u8();
	}

	OsirisStory::Parameter to_parameter(int8_t variable, OsirisStory::Value value)
	{
		if (variable < 0) return {.value = std::move(value), .variable = std::nullopt};
		return {.value = {}, .variable = uint32_t(variable)};
	}

	OsirisStory::Node read_node(NodeKind kind, const std::string& name, uint32_t parameter_count)
	{
		switch (kind)
		{
			case NodeKind::Database:
			case NodeKind::Procedure:
			{
				constexpr std::size_t edge_byte_size = 12;
				OsirisStory::Source source{.name = name, .parameter_count = parameter_count, .edges = std::vector<OsirisStory::Edge>(reader.read_count(edge_byte_size))};
				for (OsirisStory::Edge& edge : source.edges) edge = read_edge();
				return source;
			}
			case NodeKind::Query: return OsirisStory::Source{.name = name, .parameter_count = parameter_count, .edges = {}};
			case NodeKind::And:
			case NodeKind::AndNot:
			{
				OsirisStory::Join join{.is_negated = kind == NodeKind::AndNot, .next = read_edge()};
				join.left = reader.read_u32();
				join.right = reader.read_u32();
				join.left_adapter = reader.read_u32();
				join.right_adapter = reader.read_u32();
				skip_shortcut();
				skip_shortcut();
				return join;
			}
			case NodeKind::Compare:
			{
				OsirisStory::Compare compare{.next = read_edge()};
				compare.parent = reader.read_u32();
				compare.adapter = reader.read_u32();
				skip_shortcut();
				const int8_t left = int8_t(reader.read_u8());
				const int8_t right = int8_t(reader.read_u8());
				compare.left = to_parameter(left, read_value());
				compare.right = to_parameter(right, read_value());
				const uint32_t comparison = reader.read_u32();
				if (comparison > uint32_t(OsirisStory::Comparison::NotEqual)) throw FormatError(std::format("There is no comparison {}", comparison));
				compare.comparison = OsirisStory::Comparison(comparison);
				return compare;
			}
			case NodeKind::Rule:
			{
				// nothing comes after it
				read_edge();
				OsirisStory::Rule rule{.parent = reader.read_u32()};
				rule.adapter = reader.read_u32();
				skip_shortcut();
				rule.calls = read_calls();
				rule.variables.resize(reader.read_u8());
				for (OsirisStory::Value& variable : rule.variables)
				{
					if (!read_bool()) throw FormatError("A rule has something else among its variables");
					const TypedValue value = read_typed_value(true);
					if (!value.is_adapted) variable = value.value;
				}
				// the line in the source
				reader.read_u32();
				return rule;
			}
		}
		throw FormatError(std::format("There is no node of kind {}", uint8_t(kind)));
	}

	OsirisStory::Node read_node(NodeKind kind)
	{
		// its database
		reader.read_u32();
		const std::string name = read_text();
		const uint32_t parameter_count = name.empty() ? 0 : reader.read_u8();
		return read_node(kind, name, parameter_count);
	}

	void read_nodes(OsirisStory& story)
	{
		constexpr std::size_t min_byte_size = 10;
		const uint32_t count = reader.read_count(min_byte_size);
		story.nodes.resize(std::size_t(count) + 1);
		for (uint32_t i = 0; i < count; i++)
		{
			const NodeKind kind = NodeKind(reader.read_u8());
			OsirisStory::Node& node = find_free(story.nodes, reader.read_u32(), "node");
			node = read_node(kind);
		}
	}

	void read_adapters(OsirisStory& story)
	{
		constexpr std::size_t min_byte_size = 7;
		const uint32_t count = reader.read_count(min_byte_size);
		story.adapters.resize(std::size_t(count) + 1);
		for (uint32_t i = 0; i < count; i++)
		{
			OsirisStory::Adapter& adapter = find_free(story.adapters, reader.read_u32(), "adapter");
			std::vector<std::pair<uint8_t, OsirisStory::Value>> constants(reader.read_u8());
			for (auto& [index, value] : constants)
			{
				index = reader.read_u8();
				value = read_value();
			}
			adapter.columns.resize(reader.read_u8());
			for (OsirisStory::Adapter::Column& column : adapter.columns)
			{
				const int8_t variable = int8_t(reader.read_u8());
				if (variable >= 0) column.variable = uint32_t(variable);
			}
			for (auto& [index, value] : constants)
			{
				if (index >= adapter.columns.size()) throw FormatError("An adapter has a constant for a column that doesn't exist");
				if (!adapter.columns[index].variable) adapter.columns[index].constant = std::move(value);
			}
			// the same the other way around
			const uint8_t pair_count = reader.read_u8();
			reader.read_bytes(std::size_t(pair_count) * 2);
		}
	}

	// At the beginning, they are empty, except for one that isn't used by the rules.
	void skip_databases()
	{
		constexpr std::size_t min_byte_size = 9;
		const uint32_t count = reader.read_count(min_byte_size);
		for (uint32_t i = 0; i < count; i++)
		{
			reader.read_u32();
			read_types();
			const uint32_t fact_count = reader.read_count(1);
			for (uint32_t j = 0; j < fact_count; j++)
			{
				const uint8_t column_count = reader.read_u8();
				for (uint8_t k = 0; k < column_count; k++) read_value();
			}
		}
	}

	std::vector<uint32_t> read_numbers()
	{
		std::vector<uint32_t> numbers(reader.read_count(sizeof(uint32_t)));
		for (uint32_t& number : numbers) number = reader.read_u32();
		return numbers;
	}

	void read_goals(OsirisStory& story)
	{
		constexpr std::size_t min_byte_size = 23;
		const uint32_t count = reader.read_count(min_byte_size);
		story.goals.resize(std::size_t(count) + 1);
		std::vector<bool> is_known(story.goals.size());
		for (uint32_t i = 0; i < count; i++)
		{
			const uint32_t number = reader.read_u32();
			if (number == 0 || number > count || is_known[number]) throw FormatError(std::format("There can't be a goal {}", number));
			is_known[number] = true;
			OsirisStory::Goal& goal = story.goals[number];
			goal.name = read_text();
			// Whether it needs all of its parents or only one. That doesn't matter, as none has several.
			reader.read_u8();
			goal.parents = read_numbers();
			// those of which it is the parent
			read_numbers();
			// whether it has parents
			reader.read_u8();
			goal.init_calls = read_calls();
			goal.exit_calls = read_calls();
		}
	}

	template<class T>
	static bool is_free(const T& element)
	{
		if constexpr (requires { element.columns; }) return element.columns.empty();
		else return element.index() == 0;
	}

	template<class T>
	T& find_free(std::vector<T>& elements, uint32_t number, std::string_view what)
	{
		if (number == 0 || number >= elements.size() || !is_free(elements[number])) throw FormatError(std::format("There can't be a {} {}", what, number));
		return elements[number];
	}

	static void check(const OsirisStory& story)
	{
		const auto check_number = [](uint32_t number, std::size_t count)
		{
			if (number >= count) throw FormatError(std::format("The story refers to {} of only {} parts", number, count - 1));
		};
		const auto check_calls = [&](const std::vector<OsirisStory::Call>& calls, std::size_t variable_count)
		{
			for (const OsirisStory::Call& call : calls)
			{
				if (call.name.empty()) check_number(call.goal, story.goals.size());
				for (const OsirisStory::Parameter& parameter : call.parameters)
				{
					if (parameter.variable && *parameter.variable >= variable_count) throw FormatError("A call uses a variable that doesn't exist");
				}
			}
		};
		const auto check_edge = [&](const OsirisStory::Edge& edge)
		{
			check_number(edge.node, story.nodes.size());
			check_number(edge.goal, story.goals.size());
		};
		for (const OsirisStory::Function& function : story.functions) check_number(function.node, story.nodes.size());
		for (const OsirisStory::Node& node : story.nodes)
		{
			if (const OsirisStory::Source* const source = std::get_if<OsirisStory::Source>(&node)) std::ranges::for_each(source->edges, check_edge);
			else if (const OsirisStory::Join* const join = std::get_if<OsirisStory::Join>(&node))
			{
				check_edge(join->next);
				for (const uint32_t number : {join->left, join->right}) check_number(number, story.nodes.size());
				for (const uint32_t number : {join->left_adapter, join->right_adapter}) check_number(number, story.adapters.size());
			}
			else if (const OsirisStory::Compare* const compare = std::get_if<OsirisStory::Compare>(&node))
			{
				check_edge(compare->next);
				check_number(compare->parent, story.nodes.size());
				check_number(compare->adapter, story.adapters.size());
			}
			else if (const OsirisStory::Rule* const rule = std::get_if<OsirisStory::Rule>(&node))
			{
				check_number(rule->parent, story.nodes.size());
				check_number(rule->adapter, story.adapters.size());
				check_calls(rule->calls, rule->variables.size());
			}
		}
		for (const OsirisStory::Goal& goal : story.goals)
		{
			for (const uint32_t parent : goal.parents) check_number(parent, story.goals.size());
			check_calls(goal.init_calls, 0);
			check_calls(goal.exit_calls, 0);
		}
	}
};
} // namespace

OsirisStory read_osiris(std::span<const std::byte> data)
{
	return Reader(data).read();
}
} // namespace formats
