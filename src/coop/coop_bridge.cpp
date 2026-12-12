#include "coop/coop_bridge.h"
#include "coop/game_types.h"
#include "core/hook_engine.h"
#include "core/logger.h"
#include "generated/soh932_symbols.h"
#include "skins/skin_manager.h"
#include "skins/skin_pack.h"
#include "ui/notifications.h"

#include "coop/zo_runtime.h"

#include <cstring>
#include <map>

namespace coop {
namespace {

std::map<std::string, std::pair<int, unsigned long long>> g_skinDownloads; // file -> percent, last tick

void OnZeldaOnlineEvent(int kind, const char* arg1, std::uint32_t arg2) {
    const std::string text = arg1 ? arg1 : "";
    switch (kind) {
        case 1: // ZO_EVT_CONNECTED
            Logger::Info("[ZeldaOnline] Connected.");
            Notifications::Success("Conectado ao servidor co-op");
            break;
        case 2: // ZO_EVT_DISCONNECTED
            Logger::Info("[ZeldaOnline] Disconnected.");
            Notifications::Info("Desconectado do co-op");
            break;
        case 3: // ZO_EVT_CONNECT_FAILED
            Logger::Warn("[ZeldaOnline] Connect failed: " + text);
            Notifications::Error("Falha ao conectar co-op", text.empty() ? nullptr : text.c_str());
            break;
        case 4: // ZO_EVT_PLAYER_JOINED
            Logger::Info("[ZeldaOnline] Player joined: " + text);
            Notifications::Success((text + " conectou na sala").c_str(), nullptr, 5.0f);
            break;
        case 5: // ZO_EVT_PLAYER_LEFT
            Logger::Info("[ZeldaOnline] Player left: " + text);
            Notifications::Info((text + " saiu da sala").c_str(), nullptr, 4.0f);
            break;
        case 6: // ZO_EVT_PARTY_INVITE
            Logger::Info("[ZeldaOnline] Party invite from " + text + " (party=" + std::to_string(arg2) + ")");
            Notifications::Info((text + " convidou para a Party").c_str(), nullptr, 5.0f);
            break;
        case 7: // ZO_EVT_SKIN_DOWNLOADING
            Logger::Info("[ZeldaOnline] Downloading skin: " + text);
            Notifications::Info("Baixando skin...", text.c_str(), 4.0f);
            break;
        case 8: // ZO_EVT_SKIN_APPLIED
            Logger::Info("[ZeldaOnline] Skin downloaded and applied: " + text);
            SkinManager::Instance().Rescan();
            Notifications::Success("Skin aplicada", text.c_str(), 4.0f);
            break;
        case 12: // ZO_EVT_SKIN_PROGRESS
            if (arg2 >= 100) g_skinDownloads.erase(text);
            else g_skinDownloads[text] = { static_cast<int>(arg2), GetTickCount64() };
            break;
        case 13: // ZO_EVT_SKIN_ZIP
        {
            auto& skins = SkinManager::Instance();
            skins.Rescan();
            bool found = false;
            for (const auto& s : skins.Skins()) found = found || s.resource == text;
            if (found) Notifications::Success("Skin salva em mods\\Skins", nullptr, 5.0f);
            else Notifications::Error("A zip baixada não bate com a skin recebida");
            break;
        }
        case 9: // ZO_EVT_INFO
            if (!text.empty()) Notifications::Info(text.c_str());
            break;
        case 10: // ZO_EVT_ERROR
            if (!text.empty()) Notifications::Error(text.c_str());
            break;
        case 11: // ZO_EVT_IMPORTANT_ITEM
            Logger::Info("[ZeldaOnline] Item notice: " + text);
            if (!text.empty()) Notifications::Success(text.c_str(), nullptr, 4.5f);
            break;
        case 14: // ZO_EVT_LOG
            Logger::Info("[ZeldaOnline] " + text);
            break;
        default:
            break;
    }
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

template <typename Fn>
Fn Resolve(unsigned char* image, unsigned offset) {
    return reinterpret_cast<Fn>(image + offset);
}

using VoidFn = void (*)();
VoidFn s_originalProcessNotes = nullptr;
VoidFn s_applyPackVoices = nullptr;

using PackSaverFn = int (*)(const char*, size_t, const char*, const char*);
int SaveReceivedPack(const char* data, size_t size, const char* fileName, const char* outPath) {
    try {
        return SaveReceivedSkinPack(std::string(data, size), fileName, std::filesystem::path(outPath)) ? 1 : 0;
    } catch (const std::exception&) {
        return 0;
    }
}

} // namespace

extern "C" void Coop_AudioProcessNotesThunk(); // audio_notes_thunk.asm
extern "C" void Coop_AudioProcessNotesDetour() {
    s_originalProcessNotes();
    s_applyPackVoices();
}

CoopBridge& CoopBridge::Instance() {
    static CoopBridge sInstance;
    return sInstance;
}

bool CoopBridge::MapAndInstallImage() {
    if (m_mapped) return true;
    if (!runtime::HostIsSupported()) {
        Logger::Error("[CoopBridge] Host soh.exe mismatch for zo_image.");
        return false;
    }
    m_image = runtime::MapImage();
    if (!m_image) {
        Logger::Error("[CoopBridge] Failed to allocate zo_image near soh.exe.");
        return false;
    }
    if (!runtime::Install(m_image)) {
        Logger::Error("[CoopBridge] Failed to install zo_image redirects.");
        return false;
    }
    Resolve<void (*)(PackSaverFn)>(static_cast<unsigned char*>(m_image), kOff_ZO_SetPackSaver)(&SaveReceivedPack);
    // Pack voices: after the game computes the notes of an audio tick, swap the samples of the voice channels.
    s_applyPackVoices = Resolve<VoidFn>(static_cast<unsigned char*>(m_image), kOff_ZO_ApplyPackVoices);
    const HookSpec notes{ "Audio_ProcessNotes", soh932::k_Audio_ProcessNotes.rva,
                          soh932::k_Audio_ProcessNotes.prologue, sizeof(soh932::k_Audio_ProcessNotes.prologue) };
    if (!HookEngine::InstallTyped(notes, &Coop_AudioProcessNotesThunk, &s_originalProcessNotes)) {
        Logger::Warn("[CoopBridge] Pack voices disabled: could not hook Audio_ProcessNotes.");
    }
    m_mapped = true;
    Logger::Info("[CoopBridge] Mapped zo_image (" + std::to_string(sizeof(kImage)) + " bytes, " +
                 std::to_string(kRedirectsCount) + " redirects installed).");
    return true;
}

void CoopBridge::OnGameReady(const std::wstring& gameDir) {
    if (!m_mapped || !m_image || m_ready) return;

    using InitFn = void (*)();
    for (size_t i = 0; i < kInitializersCount; ++i) {
        Resolve<InitFn>(m_image, kInitializers[i])();
    }

    const std::string dirUtf8 = WideToUtf8(gameDir);
    using BridgeInitFn = void (*)(const char*, ZOEventCallback);
    Resolve<BridgeInitFn>(m_image, kOff_ZO_InitBridge)(dirUtf8.c_str(), &OnZeldaOnlineEvent);
    m_ready = true;
    Logger::Info("[CoopBridge] ZeldaOnline bridge initialized on game thread.");
}

void CoopBridge::Shutdown() {
    if (m_mapped && m_ready && m_image) {
        Disconnect();
    }
}

void CoopBridge::Connect(const std::string& host, std::uint16_t port, const std::string& nickname) {
    if (!m_mapped || !m_ready || !m_image) return;
    using Fn = void (*)(const char*, std::uint16_t, const char*);
    Resolve<Fn>(m_image, kOff_ZO_Connect)(host.c_str(), port, nickname.c_str());
}

void CoopBridge::Disconnect() {
    if (!m_mapped || !m_ready || !m_image) return;
    using Fn = void (*)();
    Resolve<Fn>(m_image, kOff_ZO_Disconnect)();
}

bool CoopBridge::IsConnected() const {
    if (!m_mapped || !m_ready || !m_image) return false;
    using Fn = int (*)();
    return Resolve<Fn>(m_image, kOff_ZO_IsConnected)() != 0;
}

std::uint32_t CoopBridge::MyNetworkId() const {
    if (!m_mapped || !m_ready || !m_image) return 0;
    using Fn = std::uint32_t (*)();
    return Resolve<Fn>(m_image, kOff_ZO_MyNetworkId)();
}

void CoopBridge::SetIdentity(const std::string& nickname, const std::string& skinRef, float voicePitch, bool pitchEnabled) {
    if (!m_mapped || !m_ready || !m_image) return;
    using Fn = void (*)(const char*, const char*, float, int);
    Resolve<Fn>(m_image, kOff_ZO_SetIdentity)(nickname.c_str(), skinRef.c_str(), voicePitch, pitchEnabled ? 1 : 0);
}

void CoopBridge::SetPartySettings(bool shareItemsAndChests, bool shareAmmoRupeesHp, bool privateDungeons,
                                  bool extraEnemies, bool healthMultiplier) {
    if (!m_mapped || !m_ready || !m_image) return;
    using Fn = void (*)(int, int, int, int, int);
    Resolve<Fn>(m_image, kOff_ZO_SetPartySettings)(
        shareItemsAndChests ? 1 : 0,
        shareAmmoRupeesHp ? 1 : 0,
        privateDungeons ? 1 : 0,
        extraEnemies ? 1 : 0,
        healthMultiplier ? 1 : 0
    );
}

void CoopBridge::SetBehaviorOptions(bool pvpEnabled, bool hidePlayersInCutscenes, bool notifyImportantItems,
                                    int ghostStyle, bool downedRevive, bool coopCutscene,
                                    bool livePause, int downedStyle) {
    if (!m_mapped || !m_ready || !m_image) return;
    using Fn = void (*)(int, int, int, int, int, int, int, int);
    Resolve<Fn>(m_image, kOff_ZO_SetBehaviorOptions)(
        pvpEnabled ? 1 : 0,
        hidePlayersInCutscenes ? 1 : 0,
        notifyImportantItems ? 1 : 0,
        ghostStyle,
        downedRevive ? 1 : 0,
        coopCutscene ? 1 : 0,
        livePause ? 1 : 0,
        downedStyle
    );
}

void CoopBridge::SetSharedSave(bool enabled) {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)(int)>(m_image, kOff_ZO_SetSharedSave)(enabled ? 1 : 0);
}

void CoopBridge::SetDebugFollowPlayer(bool enabled) {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)(int)>(m_image, kOff_ZO_SetDebugFollowPlayer)(enabled ? 1 : 0);
}

void CoopBridge::TeleportToPlayer(std::uint32_t targetNetId) {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)(std::uint32_t)>(m_image, kOff_ZO_TeleportToPlayer)(targetNetId);
}

void CoopBridge::RequestSkinZip(const std::string& resource) {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)(const char*)>(m_image, kOff_ZO_RequestSkinZip)(resource.c_str());
}

std::vector<std::pair<std::string, int>> CoopBridge::SkinDownloads() {
    std::vector<std::pair<std::string, int>> out;
    for (auto it = g_skinDownloads.begin(); it != g_skinDownloads.end();) {
        if (GetTickCount64() - it->second.second > 60000) { it = g_skinDownloads.erase(it); continue; }
        out.emplace_back(it->first, it->second.first);
        ++it;
    }
    return out;
}

void CoopBridge::UnstuckMe() {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)()>(m_image, kOff_ZO_UnstuckMe)();
}

std::string CoopBridge::GetSavePlayerName() const {
    if (!m_mapped || !m_ready || !m_image) return {};
    char buf[32]{};
    Resolve<void (*)(char*, int)>(m_image, kOff_ZO_GetSavePlayerName)(buf, sizeof(buf));
    return std::string(buf);
}

void CoopBridge::DebugWarp(std::int32_t entranceIndex, std::int32_t roomIndex, float x, float y, float z, bool usePos) {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)(std::int32_t, std::int32_t, float, float, float, int)>(m_image, kOff_ZO_DebugWarp)(
        entranceIndex, roomIndex, x, y, z, usePos ? 1 : 0);
}

void CoopBridge::CreateParty() {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)()>(m_image, kOff_ZO_CreateParty)();
}

void CoopBridge::LeaveParty() {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)()>(m_image, kOff_ZO_LeaveParty)();
}

void CoopBridge::InvitePlayer(std::uint32_t targetNetId) {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)(std::uint32_t)>(m_image, kOff_ZO_InvitePlayer)(targetNetId);
}

void CoopBridge::AcceptInvite(std::uint32_t fromNetId, std::uint32_t partyId) {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)(std::uint32_t, std::uint32_t)>(m_image, kOff_ZO_AcceptInvite)(fromNetId, partyId);
}

void CoopBridge::DeclineInvite(std::uint32_t fromNetId, std::uint32_t partyId) {
    if (!m_mapped || !m_ready || !m_image) return;
    Resolve<void (*)(std::uint32_t, std::uint32_t)>(m_image, kOff_ZO_DeclineInvite)(fromNetId, partyId);
}

ZORoomSnapshot CoopBridge::GetSnapshot() const {
    ZORoomSnapshot snap{};
    std::snprintf(snap.statusText, sizeof(snap.statusText), "Desconectado");
    if (!m_mapped || !m_ready || !m_image) return snap;
    Resolve<void (*)(ZORoomSnapshot*)>(m_image, kOff_ZO_GetSnapshot)(&snap);
    return snap;
}

std::vector<RemotePuppetInfo> CoopBridge::RemotePuppetsInWorld(game::CoopActorContext* actorCtx) const {
    std::vector<RemotePuppetInfo> res;
    if (!actorCtx) return res;
    constexpr std::uint8_t kActorCatPlayer = 2;
    game::CoopActor* localPlayer = actorCtx->actorLists[kActorCatPlayer].head;
    for (game::CoopActor* a = localPlayer ? localPlayer->next : nullptr; a != nullptr; a = a->next) {
        if (a->world.pos.y > -9000.0f) {
            res.push_back({ a->world.pos.x, a->world.pos.y, a->world.pos.z });
        }
    }
    return res;
}

} // namespace coop
