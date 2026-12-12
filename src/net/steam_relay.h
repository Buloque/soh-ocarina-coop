#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace coop {

struct SteamFriendInfo {
    std::uint64_t steamId = 0;
    std::string name;
    int personaState = 0; // 0=Offline, 1=Online, 2=Busy, 3=Away, etc.
    bool inCoop = false;
    std::uint64_t lobbyId = 0;
};

enum class SteamRelayMode {
    Idle,
    Hosting,
    Joining
};

class SteamRelay {
  public:
    static SteamRelay& Instance();

    bool Init(const std::wstring& gameDir);
    void Shutdown();

    bool IsSteamAvailable() const;
    bool IsSteamConnected() const;
    std::string LocalPersonaName() const;
    std::uint64_t LocalSteamId() const;

    // Refreshes friend list snapshot (safe to call from UI/periodic tick).
    void RefreshFriends();
    std::vector<SteamFriendInfo> GetOnlineFriends() const;

    bool StartHost(std::uint16_t localServerPort);
    bool StartHostAndInvite(std::uint16_t localServerPort, std::uint64_t friendSteamId);
    bool StartJoinLobby(std::uint64_t lobbyId);
    bool StartJoinCode(const std::string& code);
    void StopRelay();
    std::uint16_t ConsumePendingJoinPort();
    // Main thread, a few times per second: runs Steam callbacks while no relay thread does.
    void PumpIdle();
    // Lobby the user accepted an invite to (or chose "join game") in Steam; 0 if none.
    std::uint64_t ConsumeInviteLobby() { return m_inviteLobby.exchange(0); }

    bool InviteFriend(std::uint64_t friendSteamId);
    void OpenInviteOverlay();

    SteamRelayMode Mode() const;
    std::uint64_t LobbyId() const;
    std::string LobbyCode() const;
    std::uint16_t LocalRelayPort() const;
    std::string StatusText() const;
    int ConnectedPeerCount() const;

  private:
    SteamRelay() = default;
    ~SteamRelay();

    void RelayThreadMain();
    void PumpCallbacks();
    void HandleLobbyCreated(const void* data);
    void HandleLobbyEnter(const void* data);
    void HandleLobbyChatUpdate(const void* data);

    mutable std::mutex m_mutex;
    mutable std::mutex m_steamApiMutex;
    std::wstring m_gameDir;
    void* m_steamModule = nullptr;
    bool m_steamInitOk = false;
    std::uint64_t m_localSteamId = 0;
    std::string m_localName = "Desconectado";

    std::atomic<bool> m_threadRunning{ false };
    std::thread m_thread;
    std::uint64_t m_listenSocket = ~0ULL;
    std::atomic<SteamRelayMode> m_mode{ SteamRelayMode::Idle };
    std::atomic<std::uint64_t> m_lobbyId{ 0 };
    std::atomic<std::uint16_t> m_targetServerPort{ 21050 };
    std::atomic<std::uint16_t> m_localListenPort{ 0 };
    std::atomic<std::uint16_t> m_pendingJoinConnectPort{ 0 };
    std::atomic<std::uint64_t> m_pendingInviteFriend{ 0 };
    std::atomic<std::uint64_t> m_inviteLobby{ 0 };
    std::atomic<int> m_peerCount{ 0 };
    std::uint64_t m_hostSteamId = 0;
    bool m_lobbyFailed = false;
    std::string m_status = "Steam nao inicializada";
    std::vector<SteamFriendInfo> m_friends;
};

} // namespace coop
