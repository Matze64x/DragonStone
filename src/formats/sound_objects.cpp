#include "formats/sound_objects.hpp"

#include <format>

#include "formats/byte_reader.hpp"
#include "formats/error.hpp"

namespace formats
{
namespace
{
// from here on, the format of a sound is only in its file, and effects have a list of values
constexpr uint32_t short_version = 48;

enum ObjectKind : uint32_t
{
	SoundObject = 2,
	ActionObject = 3,
	EventObject = 4,
	ContainerObject = 5,
	MixerObject = 7,
	BusObject = 8,
	AttenuationObject = 14
};

SoundValue read_value(ByteReader& reader)
{
	SoundValue value;
	value.value = reader.read_f32();
	value.min = reader.read_f32();
	value.max = reader.read_f32();
	return value;
}

std::vector<SoundAttenuation::Point> read_curve(ByteReader& reader)
{
	// how the values are to be understood; it follows from what they are for
	reader.read_u8();
	std::vector<SoundAttenuation::Point> points(reader.read_u16());
	for (SoundAttenuation::Point& point : points)
	{
		point.x = reader.read_f32();
		point.y = reader.read_f32();
		// how it goes on to the next one; nearly all are straight
		reader.read_u32();
	}
	return points;
}

void read_position(ByteReader& reader, SoundNode& node)
{
	// for sounds that aren't in the world: how much is in the center, and where it is
	reader.read_bytes(3 * sizeof(uint32_t));
	node.is_in_world = reader.read_u8() != 0;
	if (node.is_in_world)
	{
		constexpr uint32_t moving = 2;
		const uint32_t kind = reader.read_u32();
		node.attenuation = reader.read_u32();
		reader.read_u8();
		if (kind == moving)
		{
			// around the listener, along paths
			reader.read_bytes(10);
			reader.read_bytes(std::size_t(reader.read_count(16)) * 16);
			reader.read_bytes(std::size_t(reader.read_count(8)) * 8);
			reader.read_bytes(7);
		}
	}
	reader.read_u8();
}

// what all nodes have
void read_common(ByteReader& reader, uint32_t version, SoundNode& node)
{
	reader.read_u8();
	if (const uint32_t effect_count = reader.read_u8(); effect_count > 0)
	{
		reader.read_u8();
		for (uint32_t i = 0; i < effect_count; i++)
		{
			reader.read_bytes(6);
			reader.read_bytes(reader.read_u32());
			if (version >= short_version) reader.read_u32();
		}
	}
	node.bus = reader.read_u32();
	node.parent = reader.read_u32();
	// how important it is
	reader.read_u32();
	node.volume = read_value(reader);
	// of the subwoofer
	read_value(reader);
	node.pitch = read_value(reader);
	node.low_pass = read_value(reader);
	reader.read_u32();
	node.has_position = reader.read_u8() != 0;
	if (node.has_position) read_position(reader, node);
	// how many may play at once, and how much of it echoes
	reader.read_bytes(10);
	// what changes with values of the game
	const uint32_t curve_count = reader.read_u16();
	for (uint32_t i = 0; i < curve_count; i++)
	{
		reader.read_bytes(17);
		read_curve(reader);
	}
	// a second bus, with its values
	if (reader.read_u32() != 0) reader.read_bytes(6 * sizeof(float));
}

SoundNode read_sound(ByteReader& reader, uint32_t version)
{
	SoundNode node;
	const uint32_t source = reader.read_u32();
	reader.read_u32();
	if (version < short_version) reader.read_bytes(8);
	node.sound = reader.read_u32();
	reader.read_bytes(13);
	constexpr uint32_t silence = 0x650002;
	// what makes sounds by itself has values for it
	if ((source & 0xffffu) == 2)
	{
		const std::span<const std::byte> data = reader.read_bytes(reader.read_u32());
		node.kind = SoundNode::Kind::Silence;
		if (source == silence)
		{
			ByteReader values(data);
			node.seconds = read_value(values);
		}
	}
	read_common(reader, version, node);
	node.loop_count = reader.read_u16();
	reader.read_u32();
	return node;
}

SoundNode read_container(ByteReader& reader, uint32_t version)
{
	SoundNode node{.kind = SoundNode::Kind::Container};
	read_common(reader, version, node);
	node.loop_count = reader.read_u16();
	// the time between two
	read_value(reader);
	node.avoid_count = reader.read_u16();
	reader.read_u16();
	node.is_sequence = reader.read_u8() != 0;
	reader.read_bytes(3);
	node.is_continuous = reader.read_u8() != 0;
	reader.read_u8();
	reader.read_bytes(std::size_t(reader.read_count(sizeof(uint32_t))) * sizeof(uint32_t));
	const uint32_t entry_count = reader.read_u16();
	for (uint32_t i = 0; i < entry_count; i++)
	{
		SoundNode::Entry entry{.node = reader.read_u32()};
		entry.weight = reader.read_u8();
		node.entries.push_back(entry);
	}
	return node;
}

SoundAction read_action(ByteReader& reader)
{
	SoundAction action;
	const uint32_t kind = reader.read_u32();
	action.kind = SoundAction::Kind((kind >> 8) & 0xffu);
	action.is_for_object = (kind & 0xffu) == 0x11;
	action.target = reader.read_u32();
	action.delay_milliseconds = reader.read_u32();
	reader.read_bytes(2 * sizeof(uint32_t));
	ByteReader values(reader.read_bytes(reader.read_u32()));
	// some kinds have nothing else that is needed
	if (kind > 0xffff || values.get_remaining() < 21) return action;
	action.fade_milliseconds = values.read_u32();
	values.read_bytes(13);
	action.value = values.read_f32();
	// its range
	if (values.get_remaining() < 3 * sizeof(uint32_t)) return action;
	values.read_bytes(2 * sizeof(float));
	action.exceptions.resize(values.read_count(sizeof(uint32_t)));
	for (uint32_t& exception : action.exceptions) exception = values.read_u32();
	return action;
}

SoundAttenuation read_attenuation(ByteReader& reader)
{
	// for sounds that go in one direction
	if (reader.read_u8() != 0) reader.read_bytes(4 * sizeof(float));
	std::array<uint8_t, 5> numbers{};
	for (uint8_t& number : numbers) number = reader.read_u8();
	std::vector<std::vector<SoundAttenuation::Point>> curves(reader.read_u8());
	for (std::vector<SoundAttenuation::Point>& curve : curves) curve = read_curve(reader);
	constexpr std::size_t low_pass = 3;
	SoundAttenuation attenuation;
	if (numbers[0] < curves.size()) attenuation.volume = curves[numbers[0]];
	if (numbers[low_pass] < curves.size()) attenuation.low_pass = curves[numbers[low_pass]];
	return attenuation;
}
} // namespace

std::vector<std::string> add_sound_objects(const SoundBank& bank, SoundObjects& objects)
{
	std::vector<std::string> problems;
	for (const SoundBank::Object& object : bank.objects)
	{
		try
		{
			ByteReader reader(object.data);
			switch (object.kind)
			{
				case SoundObject: objects.nodes.insert_or_assign(object.id, read_sound(reader, bank.version)); break;
				case ContainerObject: objects.nodes.insert_or_assign(object.id, read_container(reader, bank.version)); break;
				case MixerObject:
				{
					SoundNode node{.kind = SoundNode::Kind::Mixer};
					read_common(reader, bank.version, node);
					reader.read_bytes(std::size_t(reader.read_count(sizeof(uint32_t))) * sizeof(uint32_t));
					objects.nodes.insert_or_assign(object.id, std::move(node));
					break;
				}
				case EventObject:
				{
					std::vector<uint32_t> actions(reader.read_count(sizeof(uint32_t)));
					for (uint32_t& action : actions) action = reader.read_u32();
					objects.events.insert_or_assign(object.id, std::move(actions));
					break;
				}
				case ActionObject:
					objects.actions.insert_or_assign(object.id, read_action(reader));
					// a few kinds have more
					continue;
				case BusObject:
				{
					SoundBus bus{.parent = reader.read_u32()};
					bus.volume = reader.read_f32();
					objects.buses.insert_or_assign(object.id, bus);
					// limits and effects follow
					continue;
				}
				case AttenuationObject:
					objects.attenuations.insert_or_assign(object.id, read_attenuation(reader));
					// values that change it follow
					continue;
				default: continue;
			}
			if (reader.get_remaining() > 0) problems.push_back(std::format("The object {} of kind {} has {} bytes more", object.id, object.kind, reader.get_remaining()));
		}
		catch (const FormatError& e)
		{
			problems.push_back(std::format("The object {} of kind {}: {}", object.id, object.kind, e.what()));
		}
	}
	return problems;
}
} // namespace formats
