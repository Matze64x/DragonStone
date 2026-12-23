#include "app/installation.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace app
{
namespace
{
bool is_there(const std::filesystem::path& path)
{
	std::error_code error;
	return std::filesystem::exists(path, error);
}

#ifdef _WIN32
// on drive C
constexpr std::array<const char*, 4> usual_places{"GOG Games/Divinity 2 Developer's Cut", "Program Files (x86)/GOG Galaxy/Games/Divinity 2 Developer's Cut", "Program Files (x86)/Steam/steamapps/common/divinity2_dev_cut", "Program Files (x86)/Steam/steamapps/common/Divinity II Developer's Cut"};

std::optional<std::wstring> read_registry_string(HKEY key, const std::wstring& sub_key, const wchar_t* name)
{
	DWORD size = 0;
	if (RegGetValueW(key, sub_key.c_str(), name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS) return std::nullopt;
	std::wstring value(size / sizeof(wchar_t), L'\0');
	if (RegGetValueW(key, sub_key.c_str(), name, RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS) return std::nullopt;
	// the size includes the terminator
	value.resize(std::min(value.find(L'\0'), value.size()));
	return value;
}

// the directories that are registered below the key, one per sub key
void add_registered_directories(std::vector<std::filesystem::path>& places, HKEY root, const wchar_t* path, REGSAM view, const wchar_t* name_value, const wchar_t* directory_value)
{
	HKEY key = nullptr;
	if (RegOpenKeyExW(root, path, 0, KEY_READ | view, &key) != ERROR_SUCCESS) return;
	std::array<wchar_t, 256> sub_key{};
	for (DWORD i = 0;; i++)
	{
		DWORD length = DWORD(sub_key.size());
		if (RegEnumKeyExW(key, i, sub_key.data(), &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
		const std::optional<std::wstring> name = read_registry_string(key, sub_key.data(), name_value);
		// "Divinity II" or "Divinity 2"
		if (!name || (!name->contains(L"Divinity II") && !name->contains(L"Divinity 2"))) continue;
		const std::optional<std::wstring> directory = read_registry_string(key, sub_key.data(), directory_value);
		if (directory && !directory->empty()) places.emplace_back(*directory);
	}
	RegCloseKey(key);
}

void add_registered_places(std::vector<std::filesystem::path>& places)
{
	add_registered_directories(places, HKEY_LOCAL_MACHINE, L"SOFTWARE\\GOG.com\\Games", KEY_WOW64_32KEY, L"gameName", L"path");
	constexpr const wchar_t* uninstall_path = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
	for (HKEY const root : {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER})
	{
		for (const REGSAM view : {KEY_WOW64_32KEY, KEY_WOW64_64KEY}) add_registered_directories(places, root, uninstall_path, view, L"DisplayName", L"InstallLocation");
	}
}
#endif
} // namespace

std::expected<std::filesystem::path, std::string> find_game_in(const std::filesystem::path& chosen)
{
	if (chosen.empty() || !is_there(chosen)) return std::unexpected("This folder doesn't exist.");
	bool has_other_edition = false;
	// a trailing separator would hide the parent
	const std::filesystem::path directory = chosen.has_filename() ? chosen : chosen.parent_path();
	for (const std::filesystem::path& candidate : {directory, directory.parent_path()})
	{
		const std::filesystem::path archives = candidate / "Data" / "Win32" / "Packed";
		if (candidate.empty() || !is_there(archives / "Textures.dv2")) continue;
		if (is_there(archives / "Episode_1_Extended") && is_there(archives / "Episode_2")) return candidate;
		has_other_edition = true;
	}
	if (has_other_edition) return std::unexpected("This is another edition of Divinity II. The Developer's Cut is needed.");
	return std::unexpected("Divinity II isn't in this folder. It is the one that contains \"bin\" and \"Data\".");
}

std::vector<std::filesystem::path> find_installations()
{
	std::vector<std::filesystem::path> places{".", "gamedata/Divinity2"};
#ifdef _WIN32
	add_registered_places(places);
	for (const char* const place : usual_places) places.push_back(std::filesystem::path("C:/") / place);
#endif
	std::vector<std::filesystem::path> installations;
	for (const std::filesystem::path& place : places)
	{
		const std::expected<std::filesystem::path, std::string> game = find_game_in(place);
		if (!game) continue;
		std::error_code error;
		const std::filesystem::path path = std::filesystem::canonical(*game, error);
		if (!error && !std::ranges::contains(installations, path)) installations.push_back(path);
	}
	return installations;
}
} // namespace app
