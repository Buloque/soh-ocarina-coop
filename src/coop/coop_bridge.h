#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "zo/ZeldaOnlineBridge.hpp"

namespace coop {

namespace game {
struct CoopActorContext;
}

struct RemotePuppetInfo {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

class CoopBridge {
  public:
    static CoopBridge& Instance();

    bool MapAndInstallImage();
    void OnGameReady(const std::wstring& gameDir);
    void Shutdown();

    bool IsImageMapped() const { return m_mapped; }
    bool IsReady() const { return m_ready; }

    void Connect(const std::string& host, std::uint16_t port, const std::string& nickname);
    void Disconnect();
    bool IsConnected() const;
    std::uint32_t MyNetworkId() const;

    void SetIdentity(const std::string& nickname, const std::string& skinRef, float voicePitch, bool pitchEnabled);
    void SetPartySettings(bool shareItemsAndChests, bool shareAmmoRupeesHp, bool privateDungeons = false,
                          bool extraEnemies = false, bool healthMultiplier = false);
    void SetBehaviorOptions(bool pvpEnabled, bool hidePlayersInCutscenes, bool notifyImportantItems, int ghostStyle,
                            bool downedRevive, bool coopCutscene, bool livePause,
                            int downedStyle);
    void SetSharedSave(bool enabled);
    void SetDebugFollowPlayer(bool enabled);
    void TeleportToPlayer(std::uint32_t targetNetId);
    void UnstuckMe();
    void RequestSkinZip(const std::string& resource);
    // Running downloads from other players (file name, percent). Entries leave at 100% or after a minute idle.
    static std::vector<std::pair<std::string, int>> SkinDownloads();
    std::string GetSavePlayerName() const;
    void DebugWarp(std::int32_t entranceIndex, std::int32_t roomIndex, float x, float y, float z, bool usePos);

    void CreateParty();
    void LeaveParty();
    void InvitePlayer(std::uint32_t targetNetId);
    void AcceptInvite(std::uint32_t fromNetId, std::uint32_t partyId);
    void DeclineInvite(std::uint32_t fromNetId, std::uint32_t partyId);

    ZORoomSnapshot GetSnapshot() const;
    std::vector<RemotePuppetInfo> RemotePuppetsInWorld(game::CoopActorContext* actorCtx) const;

  private:
    CoopBridge() = default;

    bool m_mapped = false;
    bool m_ready = false;
    unsigned char* m_image = nullptr;
};

} // namespace coop
