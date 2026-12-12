#ifndef ZELDAONLINEROOMWINDOWH
#define ZELDAONLINEROOMWINDOWH

#include <imgui.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "PartySettings.hpp"

namespace ZeldaOnline {

inline std::string SavedHost() {
    std::string host = CVarGetString("gZeldaOnline.Host", "127.0.0.1");
    if (host == "awu.fks.mybluehost.me") {
        host = "127.0.0.1";
    }
    return host;
}

struct SkinOption {
    std::string displayName;
    std::string referenceName;
    float pitch = 1.0f;
};

struct PlayerEntry {
    std::string name;
    uint32_t networkID = 0;
    bool isInParty = false;
    uint32_t pendingInvitePartyID = 0;
    int16_t sceneNum = 0;
    uint8_t roomIndex = 0;
    uint8_t age = 0;
};

enum class PlayerListAction {
    None,
    Invite,
    AcceptInvite,
    DeclineInvite,
    CreateParty,
    LeaveParty,
    PartySettingChanged,
    TeleportTo,
    ChangeSkin,
    ToggleSkinPitch,
    SetPvp,
    ChangeName,
    Connect,
    Disconnect,
    UnstuckMe,
    Chat
};

struct PlayerListActionEvent {
    PlayerListAction action = PlayerListAction::None;
};

struct PlayerListActionEventInvite {
    PlayerListActionEvent actionEvent;
    uint32_t networkID = 0;
    uint32_t partyID = 0;
};

struct PlayerListActionEventText {
    PlayerListActionEvent actionEvent;
    std::string text;
};

struct PlayerListActionEventMultiVar {
    PlayerListActionEvent actionEvent;
    std::string text;
    int32_t intValue = 0;
    float floatValue = 0.0f;
};

struct PlayerListActionEventToggle {
    PlayerListActionEvent actionEvent;
    bool enabled = false;
};

struct PlayerListActionEventConnect {
    PlayerListActionEvent actionEvent;
    std::string host;
    uint16_t port = 0;
    std::string nickname;
    std::string fileServer;
};

using RoomEventCallback = void (*)(int kind, const char* arg1, uint32_t arg2);

enum ZORoomEventKind {
    ZO_EVT_CONNECTED = 1,
    ZO_EVT_DISCONNECTED = 2,
    ZO_EVT_CONNECT_FAILED = 3,
    ZO_EVT_PLAYER_JOINED = 4,
    ZO_EVT_PLAYER_LEFT = 5,
    ZO_EVT_PARTY_INVITE = 6,
    ZO_EVT_SKIN_DOWNLOADING = 7,
    ZO_EVT_SKIN_APPLIED = 8,
    ZO_EVT_INFO = 9,
    ZO_EVT_SKIN_PROGRESS = 12, // text: file name, arg: percent
    ZO_EVT_SKIN_ZIP = 13,      // text: resource of the pack whose .zip was just saved to mods/Skins
    ZO_EVT_ERROR = 10,
    ZO_EVT_IMPORTANT_ITEM = 11,
    ZO_EVT_LOG = 14 // only into the mod log
};

class ZeldaOnlineRoomWindow {
  public:
    static inline ZeldaOnlineRoomWindow* Instance = nullptr;

    static ZeldaOnlineRoomWindow& Ensure() {
        static ZeldaOnlineRoomWindow sWindow;
        Instance = &sWindow;
        return sWindow;
    }

    void SetEventCallback(RoomEventCallback cb) { m_eventCb = cb; }
    void EmitEvent(int kind, const char* arg1 = "", uint32_t arg2 = 0) const {
        if (m_eventCb != nullptr) {
            m_eventCb(kind, arg1 ? arg1 : "", arg2);
        }
    }

    void Show() {}
    void Hide() {}
    void CenterAndExpand() {}
    void BeginAutoConnect() {}

    void SetActionHandler(std::function<void(const PlayerListActionEvent*)> handler) {
        m_onAction = std::move(handler);
    }

    void DispatchAction(const PlayerListActionEvent* e) {
        if (m_onAction && e) {
            m_onAction(e);
        }
    }

    void SetDisplayName(const std::string& name) { m_displayName = name; }
    void SetAvailableSkins(const std::vector<SkinOption>& skins) { m_availableSkins = skins; }
    void SetCurrentSkin(const std::string& skin) { m_currentSkin = skin; }
    const std::string& CurrentSkin() const { return m_currentSkin; }

    void SetHasParty(bool hasParty) { m_hasParty = hasParty; }
    bool HasParty() const { return m_hasParty; }

    int GetPartySize() const {
        int count = 0;
        for (const auto& entry : m_players) {
            if (entry.isInParty) {
                ++count;
            }
        }
        return count > 0 ? count : 1;
    }

    PartySettings& GetPartySettings() { return m_partySettings; }
    const PartySettings& GetPartySettings() const { return m_partySettings; }

    void SetPvpEnabled(bool enabled) { m_pvpEnabled = enabled; }
    bool PvpEnabled() const { return m_pvpEnabled; }

    void SetPartyAdminID(uint32_t networkID) { m_partyAdminID = networkID; }
    uint32_t PartyAdminID() const { return m_partyAdminID; }

    void SetPartyAdmin(bool admin) { m_partyAdmin = admin; }
    bool PartyAdmin() const { return m_partyAdmin; }

    const std::vector<PlayerEntry>& Players() const { return m_players; }

    void AddPlayer(const PlayerEntry& player) {
        if (FindPlayerEntry(player.networkID) != nullptr) {
            UpdateEntry(player.networkID, player.name, player.sceneNum, player.roomIndex, player.age);
            return;
        }
        m_players.push_back(player);
        EmitEvent(ZO_EVT_PLAYER_JOINED, player.name.c_str(), player.networkID);
    }

    void RemovePlayer(uint32_t networkID) {
        for (auto it = m_players.begin(); it != m_players.end(); ++it) {
            if (it->networkID == networkID) {
                std::string name = it->name;
                m_players.erase(it);
                EmitEvent(ZO_EVT_PLAYER_LEFT, name.c_str(), networkID);
                return;
            }
        }
    }

    std::string NameOf(uint32_t networkID) {
        if (auto* e = FindPlayerEntry(networkID)) {
            return e->name;
        }
        return "Player";
    }

    void UpdateEntry(uint32_t networkID, const std::string& name, int sceneIndex, int roomIndex, uint8_t age) {
        if (auto* e = FindPlayerEntry(networkID)) {
            e->name = name;
            e->sceneNum = static_cast<int16_t>(sceneIndex);
            e->roomIndex = static_cast<uint8_t>(roomIndex);
            e->age = age;
        }
    }

    void SetInParty(uint32_t networkID, bool inParty) {
        if (auto* e = FindPlayerEntry(networkID)) {
            e->isInParty = inParty;
        }
    }

    void SetPendingPartyInvite(uint32_t networkID, uint32_t partyID) {
        if (auto* e = FindPlayerEntry(networkID)) {
            e->pendingInvitePartyID = partyID;
            if (partyID != 0) {
                EmitEvent(ZO_EVT_PARTY_INVITE, e->name.c_str(), partyID);
            }
        }
    }

    uint32_t PendingInvitePartyID(uint32_t networkID) {
        if (auto* e = FindPlayerEntry(networkID)) {
            return e->pendingInvitePartyID;
        }
        return 0;
    }

    void ClearPendingInvites() {
        for (auto& e : m_players) {
            e.pendingInvitePartyID = 0;
        }
    }

    void ClearPartyFlags() {
        for (auto& e : m_players) {
            e.isInParty = false;
        }
    }

    void ClearPlayers() { m_players.clear(); }

    void SetConnected(bool connected) {
        const bool was = m_connected;
        m_connected = connected;
        m_connecting = false;
        if (connected && !was) {
            EmitEvent(ZO_EVT_CONNECTED, m_statusText.c_str(), 0);
        } else if (!connected && was) {
            EmitEvent(ZO_EVT_DISCONNECTED, m_statusText.c_str(), 0);
        }
    }

    void SetConnecting(bool connecting) { m_connecting = connecting; }
    bool IsConnected() const { return m_connected; }
    bool IsConnecting() const { return m_connecting; }

    void SetStatus(const std::string& text, const ImVec4& = ImVec4(1.0f, 1.0f, 1.0f, 1.0f)) {
        m_statusText = text;
    }
    const std::string& StatusText() const { return m_statusText; }
    void ClearStatus() { m_statusText.clear(); }

    void Reset() {
        const bool was = m_connected;
        m_connected = false;
        m_connecting = false;
        m_hasParty = false;
        m_partyAdmin = false;
        m_partyAdminID = 0;
        m_players.clear();
        if (was) {
            EmitEvent(ZO_EVT_DISCONNECTED, m_statusText.c_str(), 0);
        }
    }

  private:
    PlayerEntry* FindPlayerEntry(uint32_t networkID) {
        for (auto& e : m_players) {
            if (e.networkID == networkID) {
                return &e;
            }
        }
        return nullptr;
    }

    std::vector<PlayerEntry> m_players;
    std::vector<SkinOption> m_availableSkins;
    std::string m_currentSkin;
    std::string m_displayName;
    std::string m_statusText;
    std::function<void(const PlayerListActionEvent*)> m_onAction;
    RoomEventCallback m_eventCb = nullptr;
    PartySettings m_partySettings;
    bool m_hasParty = false;
    bool m_partyAdmin = false;
    uint32_t m_partyAdminID = 0;
    bool m_pvpEnabled = false;
    bool m_connected = false;
    bool m_connecting = false;
};

} // namespace ZeldaOnline

#endif
