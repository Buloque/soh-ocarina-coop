#include "coop/anchor_bridge.h"
#include "coop/game_types.h"
#include "core/hook_engine.h"
#include "core/logger.h"
#include "generated/soh932_symbols.h"

#include <atomic>
#include <chrono>

namespace coop {
namespace {

using AnchorMethodFn = void (*)(void* anchorInstance);
using CVarSetStringFn = void (*)(const char* name, const char* value);
using CVarSetIntegerFn = void (*)(const char* name, std::int32_t value);

void** g_anchorInstancePtr = nullptr;
AnchorMethodFn g_anchorEnable = nullptr;
AnchorMethodFn g_anchorDisable = nullptr;
CVarSetStringFn g_cvarSetString = nullptr;
CVarSetIntegerFn g_cvarSetInteger = nullptr;

// Verified in soh.exe 9.3.2 Network::Enable (`cmp byte ptr [rcx+48h], 0`).
constexpr std::size_t kOffsetIsEnabled = 0x48;
constexpr std::size_t kOffsetIsConnected = 0x49;
constexpr std::int16_t kActorIdEnOe2 = 0x011A; // DummyPlayer in ACTORCAT_NPC

std::atomic<int> g_dummyCount{ 0 };
auto g_lastDiagLog = std::chrono::steady_clock::now();

void* GetAnchor() {
    return g_anchorInstancePtr ? *g_anchorInstancePtr : nullptr;
}

} // namespace

bool AnchorBridge::Init() {
    const std::uintptr_t base = HookEngine::ImageBase();
    if (!base || soh932::k_Anchor_Instance == 0 || soh932::k_Anchor_Enable == 0 ||
        soh932::k_Anchor_Disable == 0 || soh932::k_CVarSetString.rva == 0 ||
        soh932::k_CVarSetInteger.rva == 0) {
        Logger::Warn("[AnchorBridge] Missing Anchor/CVar symbols in soh932_symbols.h.");
        return false;
    }

    g_anchorInstancePtr = reinterpret_cast<void**>(base + soh932::k_Anchor_Instance);
    g_anchorEnable = reinterpret_cast<AnchorMethodFn>(base + soh932::k_Anchor_Enable);
    g_anchorDisable = reinterpret_cast<AnchorMethodFn>(base + soh932::k_Anchor_Disable);
    g_cvarSetString = reinterpret_cast<CVarSetStringFn>(base + soh932::k_CVarSetString.rva);
    g_cvarSetInteger = reinterpret_cast<CVarSetIntegerFn>(base + soh932::k_CVarSetInteger.rva);

    Logger::Info("[AnchorBridge] Bound native Anchor symbols successfully.");
    return true;
}

bool AnchorBridge::IsAvailable() {
    return GetAnchor() != nullptr && g_anchorEnable != nullptr && g_anchorDisable != nullptr;
}

bool AnchorBridge::IsEnabled() {
    void* a = GetAnchor();
    if (!a) return false;
    return *reinterpret_cast<const bool*>(static_cast<const std::uint8_t*>(a) + kOffsetIsEnabled);
}

bool AnchorBridge::IsConnected() {
    void* a = GetAnchor();
    if (!a) return false;
    return *reinterpret_cast<const bool*>(static_cast<const std::uint8_t*>(a) + kOffsetIsConnected);
}

int AnchorBridge::ActiveDummyCount() {
    return g_dummyCount.load();
}

bool AnchorBridge::Connect(const std::string& host, std::uint16_t port,
                           const std::string& nickname, const std::string& roomId) {
    void* anchor = GetAnchor();
    if (!anchor || !g_anchorEnable || !g_anchorDisable || !g_cvarSetString || !g_cvarSetInteger) {
        Logger::Warn("[AnchorBridge] Connect skipped (Anchor not initialized yet).");
        return false;
    }

    if (IsEnabled()) {
        g_anchorDisable(anchor);
    }

    const std::string safeHost = host.empty() ? "127.0.0.1" : host;
    const std::string safeName = nickname.empty() ? "Player" : nickname;
    const std::string safeRoom = roomId.empty() ? "ocarina-coop" : roomId;

    g_cvarSetString("gRemote.Anchor.Host", safeHost.c_str());
    g_cvarSetInteger("gRemote.Anchor.Port", static_cast<std::int32_t>(port));
    g_cvarSetString("gRemote.Anchor.Name", safeName.c_str());
    g_cvarSetString("gRemote.Anchor.RoomId", safeRoom.c_str());
    g_cvarSetString("gRemote.Anchor.TeamId", "default");
    g_cvarSetInteger("gRemote.Anchor.RoomSettings.ShowLocationsMode", 2); // Show all players on minimap
    g_cvarSetInteger("gRemote.Anchor.RoomSettings.TeleportMode", 2);
    g_cvarSetInteger("gRemote.Anchor.RoomSettings.SyncItemsAndFlags", 1);
    g_cvarSetInteger("gRemote.Anchor.RoomSettings.PvpMode", 0);
    g_cvarSetInteger("gRemote.Anchor.Enabled", 1);

    Logger::Info("[AnchorBridge] Enabling Anchor -> " + safeHost + ":" + std::to_string(port) +
                 " (name='" + safeName + "', room='" + safeRoom + "')");
    g_anchorEnable(anchor);
    return true;
}

void AnchorBridge::Disconnect() {
    void* anchor = GetAnchor();
    if (!anchor || !g_anchorDisable) return;
    if (IsEnabled()) {
        g_anchorDisable(anchor);
        Logger::Info("[AnchorBridge] Disabled Anchor.");
    }
    if (g_cvarSetInteger) {
        g_cvarSetInteger("gRemote.Anchor.Enabled", 0);
    }
    g_dummyCount = 0;
}

void AnchorBridge::TickDiagnostics(game::CoopActorContext* actorCtx) {
    int count = 0;
    if (actorCtx) {
        constexpr std::uint8_t kActorCatNpc = 4;
        for (game::CoopActor* a = actorCtx->actorLists[kActorCatNpc].head; a != nullptr; a = a->next) {
            if (a->id == kActorIdEnOe2 && a->world.pos.y > -9000.0f) {
                ++count;
            }
        }
    }
    g_dummyCount = count;

    if (IsEnabled()) {
        const auto now = std::chrono::steady_clock::now();
        if (now - g_lastDiagLog >= std::chrono::seconds(5)) {
            g_lastDiagLog = now;
            Logger::Info("[AnchorBridge] Status: isEnabled=" + std::to_string(IsEnabled() ? 1 : 0) +
                         " isConnected=" + std::to_string(IsConnected() ? 1 : 0) +
                         " dummyPlayersInWorld=" + std::to_string(count));
        }
    }
}

} // namespace coop
