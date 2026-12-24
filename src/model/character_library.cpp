#include "model/character_library.hpp"

#include <algorithm>
#include <iterator>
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
	std::shared_ptr<const AnimationSet>& shared = animation_sets[get_set_key(animation_files)];
	if (shared) return shared;
	std::vector<Animation> animations;
	for (const std::string& file : animation_files) std::ranges::move(load_animations(files, formats::normalize_path(file)), std::back_inserter(animations));
	shared = std::make_shared<const AnimationSet>(std::move(animations));
	return shared;
}

std::shared_ptr<const CharacterModel> CharacterLibrary::load(const std::string& file, const std::vector<std::string>& animation_files, const Outfit& outfit)
{
	std::string key = formats::normalize_path(file) + "|" + get_set_key(animation_files);
	for (const auto& [slot, mesh] : outfit) key += "|" + slot + "=" + formats::to_lower(mesh);
	if (const auto model = models.find(key); model != models.end()) return model->second;
	AnimatedModel source = load_model_alone(files, catalog, file, textures, outfit);
	const std::shared_ptr<CharacterModel> result = std::make_shared<CharacterModel>(CharacterModel{.model = std::move(source.model), .animations = nullptr});
	const std::vector<std::string> shared_files = animation_files.empty() ? source.animation_files : animation_files;
	if (shared_files.empty()) result->animations = std::make_shared<const AnimationSet>(std::move(source.animations));
	else if (source.animations.empty()) result->animations = load_set(shared_files);
	else
	{
		// its own ones come first
		for (const std::string& shared_file : shared_files) std::ranges::move(load_animations(files, shared_file), std::back_inserter(source.animations));
		result->animations = std::make_shared<const AnimationSet>(std::move(source.animations));
	}
	models.emplace(key, result);
	return result;
}

void CharacterLibrary::clean_up()
{
	std::erase_if(models, [](const auto& entry) { return entry.second.use_count() == 1; });
}
} // namespace model
