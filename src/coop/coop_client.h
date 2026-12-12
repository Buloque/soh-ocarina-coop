#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace coop {

struct RemotePlayerState {
    std::uint32_t networkId = 0;
    std::string name = "Player";
    std::string skinId;
    float voicePitch = 1.0f;
    std::int16_t sceneNum = -1;
    std::uint8_t roomIndex = 0;
    std::uint8_t age = 0;
    bool isInParty = false;
    std::uint32_t pendingInvitePartyId = 0;
    float pos[3] = { 0.0f, 0.0f, 0.0f };
    std::int16_t yaw = 0;
};

struct EnemySyncPacket {
    std::uint32_t actorKey = 0;
    std::int16_t actorId = 0;
    std::int8_t room = 0;
    float pos[3] = { 0.0f, 0.0f, 0.0f };
    std::int16_t rotY = 0;
    std::uint8_t health = 0;
    std::uint16_t freezeTimer = 0;
    bool alive = true;
};

class CoopClient {
  public:
    static CoopClient& Instance();

    bool Connect(const std::string& host, std::uint16_t port, const std::string& nickname);
    void Disconnect();

    bool IsConnected() const;
    std::uint32_t MyNetworkId() const;
    std::string StatusText() const;

    void SetLocalIdentity(const std::string& nickname, const std::string& skinId, float voicePitch);
    void UpdateLocalSceneRoom(std::int16_t sceneNum, std::uint8_t roomIndex, std::uint8_t age,
                              const float pos[3], std::int16_t yaw);

    // Party controls
    void CreateParty();
    void LeaveParty();
    void InvitePlayer(std::uint32_t targetNetworkId);
    void AcceptInvite(std::uint32_t partyId);
    void DeclineInvite(std::uint32_t partyId);

    bool HasParty() const;
    std::uint32_t PartyId() const;
    std::string TeamCode() const;

    std::vector<RemotePlayerState> Players() const;
    std::vector<RemotePlayerState> PlayersInSameRoom(std::int16_t sceneNum, std::uint8_t roomIndex) const;
    bool IsRoomAuthority(std::int16_t sceneNum, std::uint8_t roomIndex) const;

    // Enemy Perfect-Sync
    void BroadcastEnemyState(const EnemySyncPacket& pkt);
    void SendEnemyDamage(std::uint32_t actorKey, std::uint8_t damage);
    void SetEnemySyncHandler(std::function<void(const EnemySyncPacket&)> onSync,
                             std::function<void(std::uint32_t, std::uint8_t)> onDamage);

  private:
    CoopClient() = default;
    ~CoopClient();

    void ThreadMain();
    void SendPacket(std::uint8_t packetType, const std::vector<std::uint8_t>& payload);
    void HandlePacket(std::uint8_t packetType, const std::uint8_t* data, std::size_t len);

    mutable std::mutex m_mutex;
    std::string m_host = "127.0.0.1";
    std::uint16_t m_port = 21050;
    std::string m_nickname = "Player";
    std::string m_skinId;
    float m_voicePitch = 1.0f;
    std::int16_t m_sceneNum = -1;
    std::uint8_t m_roomIndex = 0;
    std::uint8_t m_age = 0;

    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_connected{ false };
    std::uint64_t m_socket = ~0ULL;
    std::thread m_thread;
    std::uint32_t m_myNetworkId = 0;
    std::uint32_t m_partyId = 0;
    std::string m_status = "Desconectado";

    std::vector<RemotePlayerState> m_players;
    std::function<void(const EnemySyncPacket&)> m_onEnemySync;
    std::function<void(std::uint32_t, std::uint8_t)> m_onEnemyDamage;
};

} // namespace coop
