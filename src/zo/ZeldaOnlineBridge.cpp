#include "ZeldaOnlineBridge.hpp"
#include "VoicePack.h"
#include "ZeldaOnlineClient.hpp"
#include "ZeldaOnlineRoomWindow.hpp"

#include <ship/Context.h>
#include <ship/window/Window.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include <cstdio>
#include <cstring>

extern "C" {
extern PlayState* gPlayState;
extern SaveContext gSaveContext;
}

using namespace ZeldaOnline;

ZeldaOnlineClient* ZeldaOnlineClient::Instance = nullptr;

namespace {

bool g_bridgeInitialized = false;

void EnsureClientAndWindow() {
    ZeldaOnlineRoomWindow::Ensure();
    if (ZeldaOnlineClient::Instance == nullptr) {
        static ZeldaOnlineClient sClient;
        ZeldaOnlineClient::Instance = &sClient;
    }
}

} // namespace

extern "C" void ZO_InitBridge(const char* gameDir, ZOEventCallback onEvent) {
    EnsureClientAndWindow();
    ZeldaOnlineRoomWindow::Instance->SetEventCallback(onEvent);
    if (gameDir != nullptr && gameDir[0] != '\0') {
        ZeldaOnlineClient::Instance->SetGameDirectory(gameDir);
    }
    if (!g_bridgeInitialized) {
        g_bridgeInitialized = true;
        ZeldaOnlineClient::Instance->Enable();
    }
}

extern "C" void ZO_Connect(const char* host, uint16_t port, const char* nickname) {
    EnsureClientAndWindow();
    if (host != nullptr && host[0] != '\0') {
        CVarSetString("gZeldaOnline.Host", host);
    }
    if (port != 0) {
        CVarSetInteger("gZeldaOnline.Port", static_cast<int32_t>(port));
    }
    if (nickname != nullptr && nickname[0] != '\0') {
        CVarSetString("gZeldaOnline.Nickname", nickname);
    }
    ZeldaOnlineClient::Instance->Connect();
}

extern "C" void ZO_Disconnect(void) {
    if (ZeldaOnlineClient::Instance != nullptr) {
        ZeldaOnlineClient::Instance->Disconnect();
    }
}

extern "C" int ZO_IsConnected(void) {
    return (ZeldaOnlineRoomWindow::Instance != nullptr && ZeldaOnlineRoomWindow::Instance->IsConnected()) ? 1 : 0;
}

extern "C" uint32_t ZO_MyNetworkId(void) {
    return ZeldaOnlineClient::Instance != nullptr ? static_cast<uint32_t>(ZeldaOnlineClient::Instance->MyNetworkID()) : 0u;
}

// The check of a received skin pack needs the zip code of the host plugin.
int (*g_zoPackSaver)(const char*, size_t, const char*, const char*) = nullptr;

extern "C" void ZO_SetPackSaver(int (*saver)(const char*, size_t, const char*, const char*)) {
    g_zoPackSaver = saver;
}

extern "C" void ZO_ApplyPackVoices() {
    VoicePack_ApplyToNotes();
}

extern "C" void ZO_SetIdentity(const char* nickname, const char* skinRef, float voicePitch, int pitchEnabled) {
    EnsureClientAndWindow();
    if (nickname != nullptr && nickname[0] != '\0') {
        PlayerListActionEventText ev{};
        ev.actionEvent.action = PlayerListAction::ChangeName;
        ev.text = nickname;
        ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev.actionEvent);
    }
    if (skinRef != nullptr) {
        PlayerListActionEventMultiVar ev{};
        ev.actionEvent.action = PlayerListAction::ChangeSkin;
        ev.text = skinRef;
        ev.intValue = pitchEnabled ? 1 : 0;
        ev.floatValue = voicePitch > 0.0f ? voicePitch : 1.0f;
        ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev.actionEvent);
    } else if (pitchEnabled) {
        PlayerListActionEventMultiVar ev{};
        ev.actionEvent.action = PlayerListAction::ToggleSkinPitch;
        ev.intValue = 1;
        ev.floatValue = voicePitch > 0.0f ? voicePitch : 1.0f;
        ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev.actionEvent);
    }
}

extern "C" void ZO_SetPartySettings(int shareItemsAndChests, int shareAmmoRupeesHp, int privateDungeons,
                                    int extraEnemies, int healthMultiplier) {
    EnsureClientAndWindow();
    auto& ps = ZeldaOnlineRoomWindow::Instance->GetPartySettings();
    ps.shareItemsAndChests = (shareItemsAndChests != 0);
    ps.storyCoop = (shareItemsAndChests != 0);
    ps.shareAmmoRupeesHp = (shareAmmoRupeesHp != 0);
    ps.privateDungeons = (privateDungeons != 0);
    ps.extraEnemies = (extraEnemies != 0);
    ps.healthMultiplier = (healthMultiplier != 0);

    PlayerListActionEvent ev{};
    ev.action = PlayerListAction::PartySettingChanged;
    ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev);
}

extern "C" void ZO_SetBehaviorOptions(int pvpEnabled, int hidePlayersInCutscenes, int notifyImportantItems,
                                      int ghostStyle, int downedRevive, int coopCutscene, int livePause,
                                      int downedStyle) {
    CVarSetInteger("gZeldaOnline.DownedStyle", downedStyle);
    CVarSetInteger("gZeldaOnline.LivePause", livePause ? 1 : 0);
    CVarSetInteger("gZeldaOnline.CoopCutscene", coopCutscene ? 1 : 0);
    CVarSetInteger("gZeldaOnline.DownedRevive", downedRevive ? 1 : 0);
    CVarSetInteger("gZeldaOnline.GhostStyle", ghostStyle);
    CVarSetInteger("gZeldaOnline.Pvp", pvpEnabled ? 1 : 0);
    CVarSetInteger("gZeldaOnline.HidePlayersInCutscenes", hidePlayersInCutscenes ? 1 : 0);
    CVarSetInteger("gZeldaOnline.NotifyImportantItems", notifyImportantItems ? 1 : 0);

    // the two host options travel with the party settings; a guest keeps what the host sent
    EnsureClientAndWindow();
    auto* window = ZeldaOnlineRoomWindow::Instance;
    if (window->HasParty() && !window->PartyAdmin()) return;
    auto& ps = window->GetPartySettings();
    if (ps.downedRevive == (downedRevive != 0) && ps.coopCutscene == (coopCutscene != 0)) return;
    ps.downedRevive = downedRevive != 0;
    ps.coopCutscene = coopCutscene != 0;
    PlayerListActionEvent ev{};
    ev.action = PlayerListAction::PartySettingChanged;
    window->DispatchAction(&ev);
}

extern "C" void ZO_SetSharedSave(int enabled) {
    CVarSetInteger("gZeldaOnline.SharedSave", enabled ? 1 : 0);
}

extern "C" void ZO_SetDebugFollowPlayer(int enabled) {
    CVarSetInteger("gZeldaOnline.DebugFollowPlayer", enabled ? 1 : 0);
}

extern "C" void ZO_TeleportToPlayer(uint32_t targetNetId) {
    EnsureClientAndWindow();
    PlayerListActionEventInvite ev{};
    ev.actionEvent.action = PlayerListAction::TeleportTo;
    ev.networkID = targetNetId;
    ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev.actionEvent);
}

extern "C" void ZO_RequestSkinZip(const char* resource) {
    EnsureClientAndWindow();
    if (resource) ZeldaOnlineClient::Instance->RequestSkinZip(resource);
}

extern "C" void ZO_UnstuckMe(void) {
    EnsureClientAndWindow();
    PlayerListActionEvent ev{};
    ev.action = PlayerListAction::UnstuckMe;
    ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev);
}

extern "C" void ZO_GetSavePlayerName(char* outBuf, int bufSize) {
    if (outBuf == nullptr || bufSize <= 0) {
        return;
    }
    outBuf[0] = '\0';
    std::string decoded;
    const u8 lang = gSaveContext.ship.filenameLanguage;
    const u8 emptyChar = (lang == 0) ? 0x3E : 0xDF; // 0 = NAME_LANGUAGE_PAL
    int len = 8;
    while (len > 0 && static_cast<u8>(gSaveContext.playerName[len - 1]) == emptyChar) {
        --len;
    }
    for (int i = 0; i < len; ++i) {
        const u8 c = static_cast<u8>(gSaveContext.playerName[i]);
        char ch = ' ';
        if (lang == 0) { // PAL
            if (c == 0x3E) ch = ' ';
            else if (c == 0x40) ch = '.';
            else if (c == 0x3F) ch = '-';
            else if (c < 0x0A) ch = static_cast<char>(c + '0');
            else if (c < 0x24) ch = static_cast<char>(c + '7');
            else if (c < 0x3E) ch = static_cast<char>(c + '=');
        } else { // NTSC_ENG / NTSC_JPN
            if (c == 0xDF) ch = ' ';
            else if (c == 0xEA) ch = '.';
            else if (c == 0xE4) ch = '-';
            else if (c < 0x0A) ch = static_cast<char>(c + '0');
            else if (c >= 0xAB && c < 0xC5) ch = static_cast<char>(c - 0x6A);
            else if (c >= 0xC5 && c < 0xDF) ch = static_cast<char>(c - 0x64);
        }
        decoded.push_back(ch);
    }
    while (!decoded.empty() && decoded.back() == ' ') {
        decoded.pop_back();
    }
    std::snprintf(outBuf, static_cast<size_t>(bufSize), "%s", decoded.c_str());
}

extern "C" void ZO_DebugWarp(int32_t entranceIndex, int32_t roomIndex, float x, float y, float z, int usePos) {
    const bool saveLoaded = (gSaveContext.fileNum >= 0 && gSaveContext.fileNum <= 2) || gSaveContext.fileNum == 0xFF;
    if (gPlayState == nullptr || gSaveContext.gameMode != GAMEMODE_NORMAL || !saveLoaded) {
        return;
    }
    gSaveContext.cutsceneIndex = 0;
    if (usePos == 0) {
        gSaveContext.respawnFlag = 0;
        gPlayState->nextEntranceIndex = entranceIndex;
        gPlayState->transitionTrigger = TRANS_TRIGGER_START;
        gPlayState->transitionType = TRANS_TYPE_FADE_BLACK;
        return;
    }

    gSaveContext.respawnFlag = 1;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].entranceIndex = gPlayState->nextEntranceIndex = entranceIndex;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].roomIndex = static_cast<s8>(roomIndex);
    gSaveContext.respawn[RESPAWN_MODE_DOWN].pos.x = x;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].pos.y = y;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].pos.z = z;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].yaw = 0;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].playerParams = 0x0DFF;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].tempSwchFlags = 0;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].tempCollectFlags = 0;
    gPlayState->transitionTrigger = TRANS_TRIGGER_START;
    gPlayState->transitionType = TRANS_TYPE_INSTANT;
    gSaveContext.nextTransitionType = TRANS_TYPE_FADE_BLACK_FAST;

    static int s_debugWarpHookId = 0;
    s_debugWarpHookId = REGISTER_VB_SHOULD(VB_INFLICT_VOID_DAMAGE, {
        *should = false;
        GameInteractor::Instance->UnregisterGameHookForID<GameInteractor::OnVanillaBehavior>(s_debugWarpHookId);
    });
}

extern "C" void ZO_CreateParty(void) {
    EnsureClientAndWindow();
    PlayerListActionEvent ev{};
    ev.action = PlayerListAction::CreateParty;
    ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev);
}

extern "C" void ZO_LeaveParty(void) {
    EnsureClientAndWindow();
    PlayerListActionEvent ev{};
    ev.action = PlayerListAction::LeaveParty;
    ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev);
}

extern "C" void ZO_InvitePlayer(uint32_t targetNetId) {
    EnsureClientAndWindow();
    PlayerListActionEventInvite ev{};
    ev.actionEvent.action = PlayerListAction::Invite;
    ev.networkID = targetNetId;
    ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev.actionEvent);
}

extern "C" void ZO_AcceptInvite(uint32_t fromNetId, uint32_t partyId) {
    EnsureClientAndWindow();
    PlayerListActionEventInvite ev{};
    ev.actionEvent.action = PlayerListAction::AcceptInvite;
    ev.networkID = fromNetId;
    ev.partyID = partyId;
    ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev.actionEvent);
}

extern "C" void ZO_DeclineInvite(uint32_t fromNetId, uint32_t partyId) {
    EnsureClientAndWindow();
    PlayerListActionEventInvite ev{};
    ev.actionEvent.action = PlayerListAction::DeclineInvite;
    ev.networkID = fromNetId;
    ev.partyID = partyId;
    ZeldaOnlineRoomWindow::Instance->DispatchAction(&ev.actionEvent);
}

extern "C" void ZO_GetSnapshot(ZORoomSnapshot* out) {
    if (out == nullptr) {
        return;
    }
    std::memset(out, 0, sizeof(*out));
    auto* win = ZeldaOnlineRoomWindow::Instance;
    auto* cli = ZeldaOnlineClient::Instance;
    if (win == nullptr) {
        std::snprintf(out->statusText, sizeof(out->statusText), "Desconectado");
        return;
    }

    out->connected = win->IsConnected() ? 1 : 0;
    out->connecting = win->IsConnecting() ? 1 : 0;
    out->hasParty = win->HasParty() ? 1 : 0;
    out->isPartyAdmin = win->PartyAdmin() ? 1 : 0;
    out->partyAdminId = win->PartyAdminID();

    const auto& ps = win->GetPartySettings();
    out->shareItemsAndChests = ps.shareItemsAndChests ? 1 : 0;
    out->shareAmmoRupeesHp = ps.shareAmmoRupeesHp ? 1 : 0;
    out->privateDungeons = ps.privateDungeons ? 1 : 0;
    out->extraEnemies = ps.extraEnemies ? 1 : 0;
    out->healthMultiplier = ps.healthMultiplier ? 1 : 0;
    out->downedRevive =
        (win->HasParty() ? ps.downedRevive : CVarGetInteger("gZeldaOnline.HostDownedRevive", 0) != 0) ? 1 : 0;
    out->coopCutscene =
        (win->HasParty() ? ps.coopCutscene : CVarGetInteger("gZeldaOnline.HostCoopCutscene", 0) != 0) ? 1 : 0;

    std::snprintf(out->statusText, sizeof(out->statusText), "%s", win->StatusText().c_str());
    std::snprintf(out->currentSkin, sizeof(out->currentSkin), "%s", win->CurrentSkin().c_str());

    if (cli != nullptr) {
        out->myNetworkId = static_cast<uint32_t>(cli->MyNetworkID());
        out->networkedActorCount = static_cast<int32_t>(cli->NetworkedActors().size());
    }

    const auto& list = win->Players();
    int count = 0;
    for (const auto& p : list) {
        if (count >= 16) break;
        ZOPlayerPod& dst = out->players[count++];
        dst.networkId = p.networkID;
        std::snprintf(dst.name, sizeof(dst.name), "%s", p.name.c_str());
        dst.sceneNum = p.sceneNum;
        dst.roomIndex = p.roomIndex;
        dst.age = p.age;
        dst.isInParty = p.isInParty ? 1 : 0;
        dst.pendingInvitePartyId = p.pendingInvitePartyID;
    }
    out->playerCount = count;
}
