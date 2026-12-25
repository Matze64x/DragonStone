#pragma once

#include <cstddef>
#include <exception>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// What is kept about a crash, so that its cause can be found later. It stays on the user's computer: a directory for each one with a text, the log, on Windows the state of the program (a minidump), and
// the game that was played. The same as in Epochwright, except that it also tells where errors were thrown. scripts/read_crash.ps1 finds the functions of a released version.
namespace app
{
// From now on, a program that is ended by an error of its own leaves a report in this directory. Only the newest ones are kept.
void start_crash_reports(const std::filesystem::path& directory, const std::filesystem::path& log_path);
// something that every report tells, such as what is played; an empty value removes it
void set_crash_context(const std::string& name, const std::string& value);
// For errors that the program can still tell about; only while the error is being caught, as the functions that led to it are still known then. The game is a saved one, or empty. Returns the directory, or
// none if it couldn't be written or nothing was started.
std::optional<std::filesystem::path> write_crash_report(const std::exception& error, std::string_view details, std::span<const std::byte> game);
// in the system's program for files
void open_directory(const std::filesystem::path& directory);
// the report of a program that couldn't tell the player about it anymore, only once
std::optional<std::filesystem::path> take_untold_crash(const std::filesystem::path& directory);
} // namespace app
