#include "coop/coop_client.h"
#include "core/logger.h"
#include "ui/notifications.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <unordered_set>

namespace coop {
namespace {

using json = nlohmann::json;

} // namespace

CoopClient& CoopClient::Instance() {
    static CoopClient sInstance;
    return sInstance;
}

CoopClient::~CoopClient() {
    Disconnect();
}

bool CoopClient::Connect(const std::string& host, std::uint16_t port, const std::string& nickname) {
    Disconnect();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_host = host.empty() ? "127.0.0.1" : host;
        m_port = port;
        if (!nickname.empty()) m_nickname = nickname;
        m_status = "Conectando a " + m_host + ":" + std::to_string(m_port) + "...";
    }
    m_running = true;
    m_thread = std::thread(&CoopClient::ThreadMain, this);
    return true;
}

void CoopClient::Disconnect() {
    m_running = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_socket != ~0ULL) {
            closesocket(static_cast<SOCKET>(m_socket));
            m_socket = ~0ULL;
        }
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_connected = false;
    std::lock_guard<std::mutex> lock(m_mutex);
    m_players.clear();
    m_partyId = 0;
    m_myNetworkId = 0;
    m_status = "Desconectado";
}

bool CoopClient::IsConnected() const { return m_connected.load(); }
std::uint32_t CoopClient::MyNetworkId() const { return m_myNetworkId; }

std::string CoopClient::StatusText() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_status;
}

void CoopClient::SetLocalIdentity(const std::string& nickname, const std::string& skinId, float voicePitch) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_nickname = nickname.empty() ? "Player" : nickname;
    m_skinId = skinId;
    m_voicePitch = voicePitch;

    if (m_connected.load() && m_socket != ~0ULL) {
        const json pkt = {
            { "type", "COOP_IDENTITY" },
            { "name", m_nickname },
            { "skinId", m_skinId },
            { "voicePitch", m_voicePitch },
            { "sceneNum", m_sceneNum },
            { "roomIndex", m_roomIndex },
            { "age", m_age },
        };
        std::string s = pkt.dump();
        s.push_back('\0');
        send(static_cast<SOCKET>(m_socket), s.data(), static_cast<int>(s.size()), 0);
    }
}

void CoopClient::UpdateLocalSceneRoom(std::int16_t sceneNum, std::uint8_t roomIndex, std::uint8_t age,
                                      const float pos[3], std::int16_t yaw) {
    (void)pos;
    (void)yaw;
    std::lock_guard<std::mutex> lock(m_mutex);
    const bool changed = (m_sceneNum != sceneNum || m_roomIndex != roomIndex || m_age != age);
    m_sceneNum = sceneNum;
    m_roomIndex = roomIndex;
    m_age = age;
    if (changed && m_connected.load() && m_socket != ~0ULL) {
        const json pkt = {
            { "type", "COOP_IDENTITY" },
            { "name", m_nickname },
            { "skinId", m_skinId },
            { "voicePitch", m_voicePitch },
            { "sceneNum", m_sceneNum },
            { "roomIndex", m_roomIndex },
            { "age", m_age },
        };
        std::string s = pkt.dump();
        s.push_back('\0');
        send(static_cast<SOCKET>(m_socket), s.data(), static_cast<int>(s.size()), 0);
    }
}

void CoopClient::CreateParty() {
    if (!m_connected.load()) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    m_partyId = m_myNetworkId ? m_myNetworkId : 1;
    if (m_socket != ~0ULL) {
        const json pkt = { { "type", "COOP_PARTY" }, { "action", "create" } };
        std::string s = pkt.dump();
        s.push_back('\0');
        send(static_cast<SOCKET>(m_socket), s.data(), static_cast<int>(s.size()), 0);
    }
}

void CoopClient::LeaveParty() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_partyId = 0;
    if (m_connected.load() && m_socket != ~0ULL) {
        const json pkt = { { "type", "COOP_PARTY" }, { "action", "leave" } };
        std::string s = pkt.dump();
        s.push_back('\0');
        send(static_cast<SOCKET>(m_socket), s.data(), static_cast<int>(s.size()), 0);
    }
}

void CoopClient::InvitePlayer(std::uint32_t targetNetworkId) {
    if (!m_connected.load()) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_socket != ~0ULL) {
        const json pkt = { { "type", "COOP_PARTY" }, { "action", "invite" }, { "targetId", targetNetworkId } };
        std::string s = pkt.dump();
        s.push_back('\0');
        send(static_cast<SOCKET>(m_socket), s.data(), static_cast<int>(s.size()), 0);
    }
}

void CoopClient::AcceptInvite(std::uint32_t partyId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_partyId = partyId;
    for (auto& p : m_players) {
        if (p.pendingInvitePartyId == partyId) p.pendingInvitePartyId = 0;
    }
    if (m_connected.load() && m_socket != ~0ULL) {
        const json pkt = { { "type", "COOP_PARTY" }, { "action", "accept" }, { "partyId", partyId } };
        std::string s = pkt.dump();
        s.push_back('\0');
        send(static_cast<SOCKET>(m_socket), s.data(), static_cast<int>(s.size()), 0);
    }
}

void CoopClient::DeclineInvite(std::uint32_t partyId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& p : m_players) {
        if (p.pendingInvitePartyId == partyId) p.pendingInvitePartyId = 0;
    }
}

bool CoopClient::HasParty() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_partyId != 0;
}

std::uint32_t CoopClient::PartyId() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_partyId;
}

std::string CoopClient::TeamCode() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_partyId == 0) return "";
    char buf[16];
    std::snprintf(buf, sizeof(buf), "OOT-%04X", static_cast<unsigned>(m_partyId & 0xFFFFu));
    return buf;
}

std::vector<RemotePlayerState> CoopClient::Players() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_players;
}

std::vector<RemotePlayerState> CoopClient::PlayersInSameRoom(std::int16_t sceneNum, std::uint8_t roomIndex) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<RemotePlayerState> res;
    for (const auto& p : m_players) {
        if (p.sceneNum == sceneNum && p.roomIndex == roomIndex) {
            res.push_back(p);
        }
    }
    return res;
}

bool CoopClient::IsRoomAuthority(std::int16_t sceneNum, std::uint8_t roomIndex) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_connected.load()) return true;
    std::uint32_t lowestId = m_myNetworkId;
    for (const auto& p : m_players) {
        if (p.sceneNum == sceneNum && p.roomIndex == roomIndex && p.networkId != 0) {
            if (lowestId == 0 || p.networkId < lowestId) {
                lowestId = p.networkId;
            }
        }
    }
    return m_myNetworkId == 0 || m_myNetworkId <= lowestId;
}

void CoopClient::BroadcastEnemyState(const EnemySyncPacket& pkt) {
    if (!m_connected.load()) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_socket == ~0ULL) return;
    const json j = {
        { "type", "COOP_ENEMY_SYNC" },
        { "actorKey", pkt.actorKey },
        { "actorId", pkt.actorId },
        { "room", pkt.room },
        { "pos", { pkt.pos[0], pkt.pos[1], pkt.pos[2] } },
        { "rotY", pkt.rotY },
        { "health", pkt.health },
        { "freezeTimer", pkt.freezeTimer },
        { "alive", pkt.alive }
    };
    std::string s = j.dump();
    s.push_back('\0');
    send(static_cast<SOCKET>(m_socket), s.data(), static_cast<int>(s.size()), 0);
}

void CoopClient::SendEnemyDamage(std::uint32_t actorKey, std::uint8_t damage) {
    if (!m_connected.load()) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_socket == ~0ULL) return;
    const json j = {
        { "type", "COOP_ENEMY_DAMAGE" },
        { "actorKey", actorKey },
        { "damage", damage }
    };
    std::string s = j.dump();
    s.push_back('\0');
    send(static_cast<SOCKET>(m_socket), s.data(), static_cast<int>(s.size()), 0);
}

void CoopClient::SetEnemySyncHandler(std::function<void(const EnemySyncPacket&)> onSync,
                                     std::function<void(std::uint32_t, std::uint8_t)> onDamage) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_onEnemySync = std::move(onSync);
    m_onEnemyDamage = std::move(onDamage);
}

void CoopClient::SendPacket(std::uint8_t, const std::vector<std::uint8_t>&) {}
void CoopClient::HandlePacket(std::uint8_t, const std::uint8_t*, std::size_t) {}

void CoopClient::ThreadMain() {
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    std::string host;
    std::uint16_t port = 21050;
    std::string nickname;
    std::string skinId;
    float voicePitch = 1.0f;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        host = m_host;
        port = m_port;
        nickname = m_nickname;
        skinId = m_skinId;
        voicePitch = m_voicePitch;
    }

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = "Erro ao criar socket TCP";
        return;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), nullptr, &hints, &res) == 0 && res) {
            addr.sin_addr = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
            freeaddrinfo(res);
        }
    }

    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        const int err = WSAGetLastError();
        closesocket(s);
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = "Falha ao conectar em " + host + ":" + std::to_string(port);
        Logger::Warn("[Client] Connect failed: " + m_status + " (WSA=" + std::to_string(err) + ")");
        Notifications::Error("Falha ao conectar ao servidor", host.c_str());
        return;
    }

    u_long nonblock = 1;
    ioctlsocket(s, FIONBIO, &nonblock);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_socket = static_cast<std::uint64_t>(s);
        m_connected = true;
        m_status = "Conectado em " + host + ":" + std::to_string(port);
    }

    Logger::Info("[Client] Connected to " + host + ":" + std::to_string(port) + ", sending COOP_HELLO...");
    Notifications::Success("Conectado ao servidor co-op");

    // Send COOP_HELLO immediately
    {
        const json hello = {
            { "type", "COOP_HELLO" },
            { "name", nickname },
            { "skinId", skinId },
            { "voicePitch", voicePitch },
            { "sceneNum", m_sceneNum },
            { "roomIndex", m_roomIndex },
            { "age", m_age },
        };
        std::string hs = hello.dump();
        hs.push_back('\0');
        send(s, hs.data(), static_cast<int>(hs.size()), 0);
    }

    std::string rxAcc;
    char buf[4096];
    bool firstPeerList = true;

    while (m_running.load()) {
        int n = recv(s, buf, sizeof(buf), 0);
        if (n > 0) {
            rxAcc.append(buf, static_cast<std::size_t>(n));
            std::size_t nul = rxAcc.find('\0');
            while (nul != std::string::npos) {
                std::string raw = rxAcc.substr(0, nul);
                rxAcc.erase(0, nul + 1);
                if (!raw.empty()) {
                    try {
                        json j = json::parse(raw);
                        const std::string type = j.value("type", "");
                        if (type == "COOP_WELCOME") {
                            m_myNetworkId = j.value("coopId", 0u);
                            Logger::Info("[Client] Welcome coopId=" + std::to_string(m_myNetworkId));
                        } else if (type == "COOP_PEER_LIST") {
                            std::vector<RemotePlayerState> nextPeers;
                            for (const auto& item : j.value("peers", json::array())) {
                                RemotePlayerState rp{};
                                rp.networkId = item.value("coopId", 0u);
                                rp.name = item.value("name", "Player");
                                rp.skinId = item.value("skinId", "");
                                rp.voicePitch = item.value("voicePitch", 1.0f);
                                rp.sceneNum = item.value("sceneNum", std::int16_t(-1));
                                rp.roomIndex = item.value("roomIndex", std::uint8_t(0));
                                rp.age = item.value("age", std::uint8_t(0));
                                const std::uint32_t pid = item.value("partyId", 0u);
                                rp.isInParty = (pid != 0);
                                nextPeers.push_back(std::move(rp));
                            }

                            std::lock_guard<std::mutex> lock(m_mutex);
                            if (firstPeerList) {
                                firstPeerList = false;
                                for (const auto& p : nextPeers) {
                                    if (p.networkId != m_myNetworkId) {
                                        Logger::Info("[Client] Existing peer in room: " + p.name);
                                        Notifications::Success(("Conectado com " + p.name).c_str(), nullptr, 5.0f);
                                    }
                                }
                            } else {
                                for (const auto& p : nextPeers) {
                                    if (p.networkId == m_myNetworkId) continue;
                                    const bool existed = std::any_of(m_players.begin(), m_players.end(),
                                                                     [&](const RemotePlayerState& old) {
                                                                         return old.networkId == p.networkId;
                                                                     });
                                    if (!existed) {
                                        Logger::Info("[Client] Peer joined: " + p.name);
                                        Notifications::Success((p.name + " conectou na sala").c_str(), nullptr, 5.0f);
                                    }
                                }
                                for (const auto& old : m_players) {
                                    if (old.networkId == m_myNetworkId) continue;
                                    const bool stillHere = std::any_of(nextPeers.begin(), nextPeers.end(),
                                                                       [&](const RemotePlayerState& p) {
                                                                           return p.networkId == old.networkId;
                                                                       });
                                    if (!stillHere) {
                                        Logger::Info("[Client] Peer left: " + old.name);
                                        Notifications::Info((old.name + " saiu da sala").c_str(), nullptr, 4.0f);
                                    }
                                }
                            }
                            m_players = std::move(nextPeers);
                        } else if (type == "COOP_PARTY_INVITE") {
                            const std::uint32_t fromId = j.value("fromId", 0u);
                            const std::string fromName = j.value("fromName", "Player");
                            const std::uint32_t partyId = j.value("partyId", 0u);
                            Notifications::Info((fromName + " convidou voce para a Party").c_str(), nullptr, 5.0f);
                            std::lock_guard<std::mutex> lock(m_mutex);
                            for (auto& p : m_players) {
                                if (p.networkId == fromId) p.pendingInvitePartyId = partyId;
                            }
                        } else if (type == "COOP_ENEMY_SYNC") {
                            EnemySyncPacket pkt{};
                            pkt.actorKey = j.value("actorKey", 0u);
                            pkt.actorId = j.value("actorId", std::int16_t(0));
                            pkt.room = j.value("room", std::int8_t(0));
                            const auto posArr = j.value("pos", json::array({ 0.0f, 0.0f, 0.0f }));
                            if (posArr.size() >= 3) {
                                pkt.pos[0] = posArr[0].get<float>();
                                pkt.pos[1] = posArr[1].get<float>();
                                pkt.pos[2] = posArr[2].get<float>();
                            }
                            pkt.rotY = j.value("rotY", std::int16_t(0));
                            pkt.health = j.value("health", std::uint8_t(0));
                            pkt.freezeTimer = j.value("freezeTimer", std::uint16_t(0));
                            pkt.alive = j.value("alive", true);

                            std::function<void(const EnemySyncPacket&)> cb;
                            {
                                std::lock_guard<std::mutex> lock(m_mutex);
                                cb = m_onEnemySync;
                            }
                            if (cb) cb(pkt);
                        } else if (type == "COOP_ENEMY_DAMAGE") {
                            const std::uint32_t key = j.value("actorKey", 0u);
                            const std::uint8_t dmg = j.value("damage", std::uint8_t(0));
                            std::function<void(std::uint32_t, std::uint8_t)> cb;
                            {
                                std::lock_guard<std::mutex> lock(m_mutex);
                                cb = m_onEnemyDamage;
                            }
                            if (cb) cb(key, dmg);
                        }
                    } catch (const std::exception& e) {
                        Logger::Warn(std::string("[Client] Malformed JSON: ") + e.what());
                    }
                }
                nul = rxAcc.find('\0');
            }
        } else if (n == 0 || (n < 0 && WSAGetLastError() != WSAEWOULDBLOCK)) {
            Logger::Warn("[Client] Connection closed by server.");
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }

    m_connected = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_socket != ~0ULL) {
            closesocket(static_cast<SOCKET>(m_socket));
            m_socket = ~0ULL;
        }
        m_status = "Desconectado";
    }
}

} // namespace coop
