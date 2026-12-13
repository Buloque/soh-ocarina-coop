#include "net/steam_dll.h"
#include "core/logger.h"

#include <windows.h>

#include <fstream>
#include <string>

namespace coop {

bool ProvideSteamApiDll(const std::filesystem::path& target) {
    std::error_code ec;
    if (std::filesystem::exists(target, ec)) return true;

    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&ProvideSteamApiDll), &self);
    const HRSRC found = FindResourceW(self, L"STEAM_API64", MAKEINTRESOURCEW(10)); // RT_RCDATA
    if (!found) return false;
    const HGLOBAL loaded = LoadResource(self, found);
    const void* bytes = loaded ? LockResource(loaded) : nullptr;
    const DWORD size = SizeofResource(self, found);
    if (!bytes || !size) return false;

    // under another name first: a half written DLL must never be left, and two games may start together
    std::filesystem::path temp = target;
    temp += L".tmp" + std::to_wstring(GetCurrentProcessId());
    bool written = false;
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (out.write(static_cast<const char*>(bytes), size)) written = out.flush().good();
    }
    if (written) std::filesystem::rename(temp, target, ec);
    std::filesystem::remove(temp, ec);
    const bool ok = std::filesystem::exists(target, ec);
    if (ok) Logger::Info("steam_api64.dll created next to the game.");
    else Logger::Warn("steam_api64.dll could not be written to the game folder.");
    return ok;
}

} // namespace coop
