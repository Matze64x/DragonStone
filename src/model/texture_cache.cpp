#include "model/texture_cache.hpp"

#include <algorithm>
#include <utility>

namespace model
{
std::string TextureCache::to_file_name(std::string_view name)
{
	name.remove_prefix(std::min(name.find_last_of("/\\") + 1, name.size()));
	std::string file_name = "win32/textures/";
	for (const char c : name.substr(0, name.rfind('.'))) file_name += c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
	return file_name + ".nif";
}

std::shared_ptr<const formats::NifPixels> TextureCache::load(const std::string& file_name)
{
	std::weak_ptr<const formats::NifPixels>& cached = textures[file_name];
	if (std::shared_ptr<const formats::NifPixels> texture = cached.lock()) return texture;
	const formats::GameFiles::Entry* const entry = files.find(file_name);
	if (!entry) return nullptr;
	// the whole file is one block
	formats::NifFile file = formats::read_nif(files.read(*entry));
	if (file.blocks.empty()) return nullptr;
	formats::NifPixels* const pixels = std::get_if<formats::NifPixels>(&file.blocks[0]);
	if (!pixels) return nullptr;
	const auto texture = std::make_shared<const formats::NifPixels>(std::move(*pixels));
	cached = texture;
	return texture;
}
} // namespace model
