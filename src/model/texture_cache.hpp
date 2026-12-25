#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "formats/game_files.hpp"
#include "formats/nif.hpp"
#include "parallel/shared_cache.hpp"

namespace model
{
// Loads the game's textures, each only once while something uses it. Threads can share it.
class TextureCache
{
public:
	// the files have to outlive it
	explicit TextureCache(const formats::GameFiles& files) : files(files), textures(false) {}

	// The files of models name textures with other directories and endings than the game has. This is the name of the file in the game, whether
	// it exists or not.
	static std::string to_file_name(std::string_view name);
	bool contains(const std::string& file_name) const { return files.find(file_name) != nullptr; }
	// nullptr if there is no such texture
	std::shared_ptr<const formats::NifPixels> load(const std::string& file_name);

private:
	const formats::GameFiles& files;
	parallel::SharedCache<formats::NifPixels> textures;
};
} // namespace model
