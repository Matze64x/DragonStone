#include "world/dialogs.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <utility>

#include "formats/error.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
// what kind of thing happens in a track; nobody knows the attribute's name
constexpr uint32_t kind_hash = 0x4c8df8f0;
// the only child of the data for animations and cameras, whose name isn't known either
constexpr uint32_t group_hash = 0x00011d68;

std::string_view get_text(const formats::XmlElement& parent, std::string_view name)
{
	const std::optional<formats::XmlElement> child = parent.find_child(name);
	return child ? child->get_text() : std::string_view();
}

float get_number(const formats::XmlElement& element, std::string_view name, float fallback = 0.0f)
{
	const std::optional<std::string_view> value = element.find_attribute(name);
	return value ? parse_float(*value) : fallback;
}

std::string_view find_kind(const formats::XmlElement& element)
{
	for (std::size_t i = 0; i < element.get_attribute_count(); i++)
	{
		if (const formats::XmlElement::Attribute attribute = element.get_attribute(i); attribute.name_hash == kind_hash) return attribute.value;
	}
	return {};
}

std::vector<std::string> read_items(const std::optional<formats::XmlElement>& list)
{
	std::vector<std::string> items;
	if (!list) return items;
	for (const formats::XmlElement item : list->get_children()) items.emplace_back(item.get_text());
	return items;
}

// calls the function with the name of each track and everything in it
template<class Function>
void visit_tracks(const std::optional<formats::XmlElement>& data, const Function& function)
{
	if (!data) return;
	for (const formats::XmlElement group : data->get_children())
	{
		const std::optional<formats::XmlElement> tracks = group.get_name_hash() == group_hash ? group.find_child("AnimationTracks") : std::nullopt;
		if (!tracks) continue;
		for (const formats::XmlElement track : tracks->get_children())
		{
			const std::optional<formats::XmlElement> animations = track.find_child("Animations");
			if (!animations) continue;
			for (const formats::XmlElement animation : animations->get_children()) function(std::string(track.find_attribute("id").value_or("")), animation);
		}
	}
}

Dialog::Camera read_camera(const formats::XmlElement& source)
{
	Dialog::Camera camera{.start = get_number(source, "start"), .speaker = std::string(source.find_attribute("baseactor").value_or("")), .speaker_yaw = get_number(source, "actoryaw")};
	camera.position = {get_number(source, "x"), get_number(source, "y"), get_number(source, "z")};
	camera.yaw = get_number(source, "yaw");
	// here, down is positive
	camera.pitch = -get_number(source, "pitch");
	camera.field_of_view = get_number(source, "fov", camera.field_of_view);
	// recorded next to somebody, but nobody knows whom
	if (camera.speaker.empty()) camera.position += glm::vec3(get_number(source, "actorx"), get_number(source, "actory"), get_number(source, "actorz"));
	return camera;
}

// nothing if nobody knows what it does
std::optional<Dialog::Action> read_action(const std::string& speaker, const formats::XmlElement& source)
{
	using Kind = Dialog::Action::Kind;
	constexpr std::array<std::pair<std::string_view, Kind>, 5> kinds{{{"169869320", Kind::LookAtCharacter}, {"171966472", Kind::LookAtPoint}, {"174063624", Kind::TurnLikePoint}, {"4194312", Kind::Teleport}, {"46137352", Kind::TeleportAndTurn}}};
	constexpr std::string_view visibility = "33554440";
	const std::string_view action = source.find_attribute("action").value_or("");
	const std::string_view target = source.find_attribute("arg0id").value_or("");
	if (target.empty()) return std::nullopt;
	Dialog::Action result{.speaker = speaker, .target = std::string(target), .start = get_number(source, "start")};
	if (action == visibility)
	{
		result.kind = target == "True" ? Kind::Show : Kind::Hide;
		return result;
	}
	const auto kind = std::ranges::find(kinds, action, &std::pair<std::string_view, Kind>::first);
	if (kind == kinds.end()) return std::nullopt;
	result.kind = kind->second;
	return result;
}

Dialog::Action read_effect(const std::string& speaker, const formats::XmlElement& source)
{
	// where the parts of the body are that it belongs to
	constexpr float head_height = 1.65f;
	constexpr float hand_height = 1.2f;
	const std::string_view part = source.find_attribute("arg0id").value_or("");
	const float part_height = part == "Head" ? head_height : part == "Dummy_Cast_Primary" ? hand_height : 0.0f;
	return {.kind = Dialog::Action::Kind::Effect, .speaker = speaker, .target = std::string(source.find_attribute("action").value_or("")), .start = get_number(source, "start"), .height = part_height + get_number(source, "z") + get_number(source, "zoffset")};
}

Dialog::Line read_line(const formats::XmlElement& source)
{
	Dialog::Line line{.is_choice = source.find_attribute("npc").value_or("0") != "1", .is_end = source.find_attribute("end").value_or("0") == "1", .speaker = std::string(get_text(source, "Speaker")), .text = std::string(get_text(source, "Cue")), .sound = std::string(get_text(source, "SoundEvent"))};
	line.reads_mind = line.is_choice && line.text == "[MindRead]";
	if (const std::string_view length = get_text(source, "PlayLength"); !length.empty()) line.min_seconds = std::max(parse_float(length), 0.0f);
	if (const std::optional<formats::XmlElement> checks = source.find_child("FlagChecks"))
	{
		line.needed_flags = read_items(checks->find_child("true"));
		line.forbidden_flags = read_items(checks->find_child("false"));
	}
	if (const std::optional<formats::XmlElement> changes = source.find_child("FlagSets"))
	{
		line.set_flags = read_items(changes->find_child("true"));
		line.cleared_flags = read_items(changes->find_child("false"));
	}
	visit_tracks(source.find_child("AnimationData"), [&](const std::string& speaker, const formats::XmlElement& animation)
	{
		const std::string_view kind = find_kind(animation);
		if (kind == "Script")
		{
			if (std::optional<Dialog::Action> action = read_action(speaker, animation)) line.actions.push_back(std::move(*action));
		}
		else if (kind == "CustomEffect") line.actions.push_back(read_effect(speaker, animation));
		else if (kind == "Animation") line.animations.push_back({.speaker = speaker, .name = std::string(animation.find_attribute("id").value_or("")), .start = get_number(animation, "start"), .length = get_number(animation, "length"), .is_layered = animation.find_attribute("layered").value_or("") == "true"});
	});
	visit_tracks(source.find_child("CameraData"), [&](const std::string&, const formats::XmlElement& animation)
	{
		const std::string_view kind = find_kind(animation);
		if (kind == "Camera") line.cameras.push_back(read_camera(animation));
		else if (kind == "FadeEffect") line.fades.push_back({.start = get_number(animation, "start"), .length = get_number(animation, "length"), .is_out = animation.find_attribute("fadetype").value_or("") == "Fade_Out"});
	});
	std::ranges::stable_sort(line.animations, {}, &Dialog::Animation::start);
	std::ranges::stable_sort(line.cameras, {}, &Dialog::Camera::start);
	// one has to be there before one can look at something
	const auto get_order = [](const Dialog::Action& action) { return std::pair(action.start, action.kind != Dialog::Action::Kind::Teleport && action.kind != Dialog::Action::Kind::TeleportAndTurn); };
	std::ranges::stable_sort(line.actions, {}, get_order);
	std::ranges::stable_sort(line.fades, {}, &Dialog::Fade::start);
	return line;
}
} // namespace

std::optional<Dialog> load_dialog(const formats::GameFiles& files, Episode episode, std::string_view name)
{
	const std::optional<formats::XmlDocument> document = read_xml(files, std::format("{}/Dialogs/{}.xml", get_episode_directory(episode), name));
	if (!document) return std::nullopt;
	const formats::XmlElement root = document->get_root();
	Dialog dialog{.name = std::string(name), .is_automated = root.find_attribute("automated").value_or("0") == "1", .turns_characters = root.find_attribute("rotatecharacters").value_or("1") == "1"};
	dialog.can_skip_pauses = !dialog.is_automated || root.find_attribute("skippauzes").value_or("0") == "1";
	std::unordered_map<std::string, std::size_t> indices;
	std::vector<std::vector<std::string>> links;
	for (const formats::XmlElement source : root.get_children())
	{
		if (!source.has_name("Shot")) continue;
		// those that begin have no number of their own
		if (const std::optional<std::string_view> number = source.find_attribute("id")) indices.try_emplace(std::string(*number), dialog.lines.size());
		else dialog.beginnings.push_back(dialog.lines.size());
		// The second list leads back to what belongs to another branch. As all lists are turned around, it comes first to be the last one.
		std::vector<std::string>& own_links = links.emplace_back(read_items(source.find_child("LinksBack")));
		std::ranges::move(read_items(source.find_child("Links")), std::back_inserter(own_links));
		dialog.lines.push_back(read_line(source));
	}
	for (const std::size_t beginning : dialog.beginnings) dialog.lines[beginning].is_choice = false;
	// all lists in the file go from the last to the first one
	std::ranges::reverse(dialog.beginnings);
	for (std::size_t i = 0; i < links.size(); i++)
	{
		std::ranges::reverse(links[i]);
		for (const std::string& link : links[i])
		{
			const auto index = indices.find(link);
			if (index == indices.end()) throw formats::FormatError(std::format("The dialog {} goes on with the line {}, which doesn't exist", name, link));
			dialog.lines[i].next.push_back(index->second);
		}
	}
	if (const std::optional<formats::XmlElement> cast = root.find_child("Cast"))
	{
		for (const formats::XmlElement actor : cast->get_children()) dialog.cast.try_emplace(std::string(actor.find_attribute("name").value_or("")), std::string(actor.find_attribute("actor").value_or("")));
	}
	return dialog;
}
} // namespace world
