#include "model/character_library.hpp"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "formats/text.hpp"
#include "model/loader.hpp"

namespace model
{
namespace
{
std::string get_set_key(const std::vector<std::string>& animation_files)
{
	std::string key;
	for (const std::string& file : animation_files) key += formats::normalize_path(file) + ";";
	return key;
}

// such as "humanmale" of "Win32/Characters/HumanMale/Player_M_Base.kfm"
std::string find_body(const std::vector<std::string>& animation_files)
{
	constexpr std::string_view start = "characters/";
	if (animation_files.empty()) return {};
	const std::string path = formats::normalize_path(animation_files.front());
	const std::size_t position = path.find(start);
	if (position == std::string::npos) return {};
	const std::size_t begin = position + start.size();
	return path.substr(begin, path.find('/', begin) - begin);
}
} // namespace

AnimationSet::AnimationSet(std::vector<Animation> animations) : animations(std::move(animations))
{
	for (std::size_t i = 0; i < this->animations.size(); i++) indices.try_emplace(formats::to_lower(this->animations[i].get_name()), i);
}

const Animation* AnimationSet::find(std::string_view name) const
{
	const auto index = indices.find(formats::to_lower(name));
	return index == indices.end() ? nullptr : &animations[index->second];
}

std::shared_ptr<const AnimationSet> CharacterLibrary::load_set(const std::vector<std::string>& animation_files)
{
	return animation_sets.get(get_set_key(animation_files), [&]
	{
		std::vector<Animation> animations;
		for (const std::string& file : animation_files) std::ranges::move(load_animations(files, formats::normalize_path(file)), std::back_inserter(animations));
		return std::make_shared<const AnimationSet>(std::move(animations));
	});
}

DialogAnimations CharacterLibrary::load_dialog(const std::vector<std::string>& dialog_files)
{
	std::map<std::string, std::vector<Animation>> all;
	for (const std::string& file : dialog_files)
	{
		try
		{
			for (auto& [body, animations] : load_dialog_animations(files, file)) std::ranges::move(animations, std::back_inserter(all[body]));
		}
		catch (const std::runtime_error&)
		{
			// then they talk without them
		}
	}
	DialogAnimations sets;
	for (auto& [body, animations] : all) sets.emplace(body, std::make_shared<const AnimationSet>(std::move(animations)));
	return sets;
}

std::shared_ptr<const CharacterModel> CharacterLibrary::load(const std::string& file, const std::vector<std::string>& animation_files, const Outfit& outfit)
{
	std::string key = formats::normalize_path(file) + "|" + get_set_key(animation_files);
	for (const auto& [slot, mesh] : outfit) key += "|" + slot + "=" + formats::to_lower(mesh);
	return models.get(key, [&]
	{
		AnimatedModel source = load_model_alone(files, catalog, file, textures, outfit);
		CharacterModel result{.model = std::move(source.model), .animations = nullptr, .body = {}};
		const std::vector<std::string> shared_files = animation_files.empty() ? source.animation_files : animation_files;
		result.body = find_body(shared_files);
		if (shared_files.empty()) result.animations = std::make_shared<const AnimationSet>(std::move(source.animations));
		else if (source.animations.empty()) result.animations = load_set(shared_files);
		else
		{
			// its own ones come first
			for (const std::string& shared_file : shared_files) std::ranges::move(load_animations(files, shared_file), std::back_inserter(source.animations));
			result.animations = std::make_shared<const AnimationSet>(std::move(source.animations));
		}
		return std::make_shared<const CharacterModel>(std::move(result));
	});
}
} // namespace model
