#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "formats/character_catalog.hpp"
#include "formats/game_files.hpp"
#include "formats/nif.hpp"
#include "model/animation.hpp"
#include "model/model.hpp"
#include "model/texture_cache.hpp"

namespace model
{
struct AnimatedModel
{
	Model model;
	std::vector<Animation> animations;
	// a KFM file with more of them, which others with the same skeleton use as well; may be empty
	std::string animation_file;
};

// what load_model() needs to know about characters
formats::CharacterCatalog load_character_catalog(const formats::GameFiles& files);

// The model in a file, in its finest level of detail. The name has to be different for each file, as textures within it are named after it.
Model build_model(const formats::NifFile& file, std::string_view name, TextureCache& textures);

// the same for only one block of the file and what is below it
Model build_model(const formats::NifFile& file, uint32_t root, std::string_view name, TextureCache& textures);

// All animations that a KFM file tells. Throws like load_model().
std::vector<Animation> load_animations(const formats::GameFiles& files, std::string_view kfm_name);

// Loads a character (.cat), an item (.item) or a plain model (.nif) with its animations. Throws a std::runtime_error if there is no such file, a
// FormatError if it isn't valid.
AnimatedModel load_model(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, std::string_view name, TextureCache& textures);
// the same without the animations of the KFM file
AnimatedModel load_model_alone(const formats::GameFiles& files, const formats::CharacterCatalog& catalog, std::string_view name, TextureCache& textures);
} // namespace model
