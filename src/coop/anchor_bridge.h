#pragma once

#include <cstdint>
#include <string>

namespace coop {

namespace game {
struct CoopActorContext;
}

class AnchorBridge {
  public:
    static bool Init();

    static bool Connect(const std::string& host, std::uint16_t port,
                        const std::string& nickname, const std::string& roomId = "ocarina-coop");
    static void Disconnect();

    static bool IsAvailable();
    static bool IsEnabled();
    static bool IsConnected();
    static int ActiveDummyCount();

    // Called periodically from Actor_UpdateAll to count DummyPlayer puppets and log diagnostics.
    static void TickDiagnostics(game::CoopActorContext* actorCtx);
};

} // namespace coop
