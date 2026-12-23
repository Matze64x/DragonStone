#include "world/quests.hpp"

#include <algorithm>
#include <optional>
#include <utility>

#include "formats/text.hpp"
#include "formats/xml_document.hpp"
#include "world/xml_values.hpp"

namespace world
{
namespace
{
std::string get_text(const formats::XmlElement& parent, std::string_view name)
{
	const std::optional<formats::XmlElement> child = parent.find_child(name);
	return child ? std::string(child->get_text()) : std::string();
}

Quest::Kind to_kind(std::string_view text)
{
	if (text == "Completed") return Quest::Kind::Completed;
	if (text == "Closed") return Quest::Kind::Closed;
	if (text == "Failed") return Quest::Kind::Failed;
	return Quest::Kind::Accepted;
}

// they are at different depths, as quests are in groups
void collect_quests(const formats::XmlElement& parent, std::unordered_map<std::string, Quest>& quests, int depth)
{
	constexpr int max_depth = 6;
	if (depth > max_depth) return;
	for (const formats::XmlElement source : parent.get_children())
	{
		if (!source.has_name("Quest"))
		{
			collect_quests(source, quests, depth + 1);
			continue;
		}
		Quest quest{.name = std::string(source.find_attribute("name").value_or("")), .is_main = formats::to_lower(source.find_attribute("mainquest").value_or("")) == "true"};
		for (const formats::XmlElement item : source.get_children())
		{
			if (!item.has_name("Item")) continue;
			Quest::Status status{.name = get_text(item, "Status"), .kind = to_kind(get_text(item, "StatusType")), .summary = get_text(item, "ShortDescription"), .description = get_text(item, "LongDescription")};
			if (const std::optional<formats::XmlElement> rewards = item.find_child("RewardIDs"))
			{
				for (const formats::XmlElement reward : rewards->get_children()) status.rewards.emplace_back(reward.get_text());
			}
			quest.statuses.push_back(std::move(status));
		}
		quests.try_emplace(formats::to_lower(quest.name), std::move(quest));
	}
}
} // namespace

const Quest::Status* Quest::find_status(std::string_view status) const
{
	const std::string wanted = formats::to_lower(status);
	const auto found = std::ranges::find_if(statuses, [&](const Status& candidate) { return formats::to_lower(candidate.name) == wanted; });
	return found == statuses.end() ? nullptr : &*found;
}

std::unordered_map<std::string, Quest> load_quests(const formats::GameFiles& files, Episode episode)
{
	std::unordered_map<std::string, Quest> quests;
	if (const std::optional<formats::XmlDocument> document = read_xml(files, get_episode_directory(episode) + "/rpgstats_questprototypes.xml")) collect_quests(document->get_root(), quests, 0);
	return quests;
}
} // namespace world
