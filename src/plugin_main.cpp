#include <windows.h>

#include <cstdint>
#include <string>

#include "coop/coop_bridge.h"
#include "coop/enemy_harness.h"
#include "core/hook_engine.h"
#include "core/logger.h"
#include "generated/soh932_symbols.h"
#include "net/embedded_server.h"
#include "net/steam_relay.h"
#include "skins/skin_manager.h"
#include "skins/skin_preview.h"
#include "soh_menu_api.h"
#include "soh_plugin_api.h"
#include "ui/coop_menu.h"

namespace {

bool VerifyTargetExecutable(std::uintptr_t& outBase, std::uint32_t& outImageSize) {
    HMODULE exe = GetModuleHandleW(nullptr);
    if (!exe) return false;

    const auto base = reinterpret_cast<std::uintptr_t>(exe);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) return false;

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    if (nt->FileHeader.TimeDateStamp != soh932::kTimeDateStamp ||
        nt->OptionalHeader.SizeOfImage != soh932::kSizeOfImage) {
        return false;
    }

    outBase = base;
    outImageSize = nt->OptionalHeader.SizeOfImage;
    return true;
}

void AnnounceMod() {
    wchar_t existing[2048] = {};
    GetEnvironmentVariableW(L"SOH_MODLOADER_MODS", existing, 2048);
    std::wstring mods = existing;
    if (!mods.empty()) {
        mods += L";";
    }
    mods += L"Ocarina Co-op";
    SetEnvironmentVariableW(L"SOH_MODLOADER_MODS", mods.c_str());
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION || !context->game_directory) {
        return false;
    }

    const std::wstring gameDir = context->game_directory;
    coop::Logger::Init(gameDir, context->log);
    coop::Logger::Info("70_OcarinaCoop initializing...");

    std::uintptr_t imageBase = 0;
    std::uint32_t imageSize = 0;
    if (!VerifyTargetExecutable(imageBase, imageSize)) {
        coop::Logger::SetEnabled(true); // a start that fails is always written down
        coop::Logger::Error("Unsupported soh.exe build (expected SoH 9.3.2 TimeDateStamp=0x6B160C01 SizeOfImage=0x07E7D000).");
        return false;
    }

    if (!coop::HookEngine::Init(imageBase, imageSize)) {
        coop::Logger::SetEnabled(true);
        coop::Logger::Error("Failed to initialize HookEngine.");
        return false;
    }

    coop::SkinManager::Instance().Init(gameDir);
    coop::SkinPreview::Init(gameDir);
    if (!coop::CoopBridge::Instance().MapAndInstallImage()) {
        coop::Logger::SetEnabled(true);
        coop::Logger::Error("Failed to map and install ZeldaOnline prelinked image.");
        return false;
    }
    coop::EnemyHarness::InstallHooks();

    const SohMenuApi* menuApi = SohGetMenuApi();
    if (!menuApi) coop::Logger::SetEnabled(true);
    coop::CoopMenu::Register(menuApi, gameDir);

    AnnounceMod();
    coop::Logger::Info("70_OcarinaCoop initialized successfully.");
    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
    coop::CoopMenu::Shutdown();
    coop::CoopBridge::Instance().Shutdown();
    coop::SteamRelay::Instance().Shutdown();
    coop::EmbeddedServer::Instance().Stop();
    coop::HookEngine::Shutdown();
    coop::Logger::Shutdown();
}
