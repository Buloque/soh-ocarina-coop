#pragma once
#include <filesystem>

namespace coop {
// Writes the steam_api64.dll embedded in this module to `target` when nothing is there. False if this build does not
// carry it or it cannot be written; a file already there is never touched.
bool ProvideSteamApiDll(const std::filesystem::path& target);
} // namespace coop
