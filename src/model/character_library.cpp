#include "model/character_library.hpp"

#include <iterator>
#include <utility>

#include "formats/text.hpp"
#include "model/loader.hpp"

namespace model
{
AnimationSet::AnimationSet(std::vector<Animation> animations) : animations(std::move(animations))
{
	for (std::size_t i = 0; i < this->animations.size(); i++) indices.try_emplace(formats::to_lower(this->animations[i].get_name()), i);
}

const Animation* AnimationSet::find(std::string_view name) const
{
	const auto index = indices.find(formats::to_lower(name));
	return index == indices.end() ? nullptr : &animations[index->second];
}

std::shared_ptr<const CharacterModel> CharacterLibrary::load(const std::string& file, const std::string& animation_file, const Outfit& outfit)
{
	std::string key = formats::normalize_path(file) + "|" + formats::normalize_path(animation_file);
	for (const auto& [slot, mesh] : outfit) key += "|" + slot + "=" + formats::to_lower(mesh);
	if (const auto model = models.find(key); model != models.end()) return model->second;
	AnimatedModel source = load_model_alone(files, catalog, file, textures, outfit);
	const std::shared_ptr<CharacterModel> result = std::make_shared<CharacterModel>(CharacterModel{.model = std::move(source.model), .animations = nullptr});
	const std::string shared_file = formats::normalize_path(animation_file.empty() ? source.animation_file : animation_file);
	if (shared_file.empty()) result->animations = std::make_shared<const AnimationSet>(std::move(source.animations));
	else if (source.animations.empty())
	{
		std::shared_ptr<const AnimationSet>& shared = animation_sets[shared_file];
		if (!shared) shared = std::make_shared<const AnimationSet>(load_animations(files, shared_file));
		result->animations = shared;
	}
	else
	{
		// its own ones come first
		std::vector<Animation> animations = load_animations(files, shared_file);
		source.animations.insert(source.animations.end(), std::make_move_iterator(animations.begin()), std::make_move_iterator(animations.end()));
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
