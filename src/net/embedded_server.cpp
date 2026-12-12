#include "net/embedded_server.h"
#include "OOTServer.hpp"
#include "core/logger.h"

namespace coop {

EmbeddedServer& EmbeddedServer::Instance() {
    static EmbeddedServer sInstance;
    return sInstance;
}

EmbeddedServer::~EmbeddedServer() {
    Stop();
}

bool EmbeddedServer::Start(std::uint16_t port) {
    Stop();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_port = port;
        m_stopRequested = false;
        m_running = true;
        m_status = "Rodando na porta " + std::to_string(port);
    }

    m_thread = std::thread(&EmbeddedServer::ThreadMain, this);
    return true;
}

void EmbeddedServer::Stop() {
    m_stopRequested = true;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_server != nullptr) {
            m_server->Stop();
        }
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_server = nullptr;
    m_running = false;
    m_status = "Parado";
}

bool EmbeddedServer::IsRunning() const {
    return m_running.load();
}

std::uint16_t EmbeddedServer::Port() const {
    return m_port;
}

int EmbeddedServer::PlayerCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_server ? m_server->AtomicPlayerCount() : 0;
}

std::string EmbeddedServer::StatusText() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_status;
}

void EmbeddedServer::SetCoopCutscene(bool enabled) {
    m_coopCutscene.store(enabled);
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_server != nullptr) {
        m_server->SetCoopCutscene(enabled);
    }
}

void EmbeddedServer::SetDownedRevive(bool enabled) {
    m_downedRevive.store(enabled);
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_server != nullptr) {
        m_server->SetDownedRevive(enabled);
    }
}

void EmbeddedServer::SetTeleportOnJoin(bool enabled) {
    m_teleportOnJoin.store(enabled);
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_server != nullptr) {
        m_server->SetTeleportOnJoin(enabled);
    }
}

void EmbeddedServer::ThreadMain() {
    Logger::Info("[Server] Starting embedded OOTServer on port " + std::to_string(m_port) + "...");

    ZeldaOnline::OOTServer server(static_cast<int>(m_port));
    server.SetTeleportOnJoin(m_teleportOnJoin.load());
    server.SetCoopCutscene(m_coopCutscene.load());
    server.SetDownedRevive(m_downedRevive.load());
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_server = &server;
        if (m_stopRequested.load()) {
            server.Stop();
        }
    }

    const int rc = server.run();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_server = nullptr;
        m_running = false;
        if (rc != 0 && !m_stopRequested.load()) {
            m_status = "Porta " + std::to_string(m_port) + " em uso";
            Logger::Error("[Server] OOTServer exited with code " + std::to_string(rc));
        } else {
            m_status = "Parado";
        }
    }
    Logger::Info("[Server] Embedded OOTServer stopped.");
}

} // namespace coop
