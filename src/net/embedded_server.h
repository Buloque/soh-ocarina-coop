#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace ZeldaOnline {
class OOTServer;
}

namespace coop {

class EmbeddedServer {
  public:
    static EmbeddedServer& Instance();

    bool Start(std::uint16_t port = 21050);
    void Stop();

    bool IsRunning() const;
    std::uint16_t Port() const;
    int PlayerCount() const;
    std::string StatusText() const;
    void SetTeleportOnJoin(bool enabled);
    void SetCoopCutscene(bool enabled);
    void SetDownedRevive(bool enabled);

  private:
    EmbeddedServer() = default;
    ~EmbeddedServer();

    void ThreadMain();

    mutable std::mutex m_mutex;
    std::thread m_thread;
    ZeldaOnline::OOTServer* m_server = nullptr;
    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_stopRequested{ false };
    std::atomic<bool> m_teleportOnJoin{ false };
    std::atomic<bool> m_coopCutscene{ false };
    std::atomic<bool> m_downedRevive{ false };
    std::uint16_t m_port = 21050;
    std::string m_status = "Parado";
};

} // namespace coop
