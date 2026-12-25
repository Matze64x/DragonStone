#pragma once

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "formats/character_catalog.hpp"
#include "formats/game_files.hpp"
#include "model/animation.hpp"
#include "model/loader.hpp"
#include "model/model.hpp"
#include "model/texture_cache.hpp"
#include "parallel/shared_cache.hpp"

namespace model
{
// Animations that are found by their names, whose case doesn't matter.
class AnimationSet
{
public:
	// if several have the same name, the first one counts
	explicit AnimationSet(std::vector<Animation> animations);
	AnimationSet(const AnimationSet&) = delete;
	AnimationSet& operator=(const AnimationSet&) = delete;

	// nullptr if there is none
	const Animation* find(std::string_view name) const;
	const std::vector<Animation>& get_animations() const { return animations; }

private:
	std::vector<Animation> animations;
	std::unordered_map<std::string, std::size_t> indices;
};

// a character with everything that it can do
struct CharacterModel
{
	Model model;
	std::shared_ptr<const AnimationSet> animations;
	// the directory that its animations come from, in lower case, such as "humanmale"
	std::string body;
};

// What characters only do in one dialog, by their body.
using DialogAnimations = std::map<std::string, std::shared_ptr<const AnimationSet>>;

// Loads each character only once, and the animations that many of them have in common as well. Threads can share it.
class CharacterLibrary
{
public:
	// they have to outlive it
	CharacterLibrary(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, TextureCache& textures) : files(files), catalog(catalog), textures(textures), models(true), animation_sets(true) {}

	// Throws like load_model(). KFM files replace the usual animations if there are any; the first ones count more.
	std::shared_ptr<const CharacterModel> load(const std::string& file, const std::vector<std::string>& animation_files = {}, const Outfit& outfit = {});
	// only the animations; throws a FormatError
	std::shared_ptr<const AnimationSet> load_set(const std::vector<std::string>& animation_files);
	// The gestures and the lips of all these files together; those that can't be read are left out.
	DialogAnimations load_dialog(const std::vector<std::string>& dialog_files);
	// forgets the models that nobody uses anymore
	void clean_up() { models.clean_up(); }

private:
	const formats::GameFiles& files;
	const formats::CharacterCatalog& catalog;
	TextureCache& textures;
	parallel::SharedCache<CharacterModel> models;
	parallel::SharedCache<AnimationSet> animation_sets;
};
} // namespace model
