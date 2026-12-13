#include "net/steam_relay.h"
#include "net/steam_dll.h"
#include "core/logger.h"
#include "ui/notifications.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace coop {
namespace {

constexpr int kCbLobbyEnter = 504;
constexpr int kCbLobbyChatUpdate = 506;
constexpr int kCbLobbyCreated = 513;
constexpr int kCbCallCompleted = 703;
constexpr int kCbSessionRequest = 1251;
constexpr int kCbSessionFailed = 1252;
constexpr int kCbLobbyJoinRequested = 333;    // {lobby, friend}
constexpr int kCbRichPresenceJoin = 337;      // {friend, char connect[256]}

constexpr int kSendNoNagle = 1;
constexpr int kSendReliable = 8;
constexpr int kMaxPeers = 16;
constexpr int kChunkSize = 16000;
constexpr std::size_t kIdentSize = 160;

#pragma pack(push, 8)
struct CallbackMsg {
    std::int32_t user;
    std::int32_t callback;
    std::uint8_t* param;
    std::int32_t param_size;
};
struct APICallCompleted {
    std::uint64_t call;
    std::int32_t callback;
    std::uint32_t param_size;
};
struct LobbyCreated {
    std::int32_t result;
    std::uint64_t lobby;
};
struct LobbyEnter {
    std::uint64_t lobby;
    std::uint32_t perms;
    bool locked;
    std::uint32_t response;
};
struct LobbyChatUpdate {
    std::uint64_t lobby;
    std::uint64_t user_changed;
    std::uint64_t making_change;
    std::uint32_t state;
};
struct FriendGameInfo {
    std::uint64_t game_id;
    std::uint32_t ip;
    std::uint16_t game_port;
    std::uint16_t query_port;
    std::uint64_t lobby;
};
struct MsgHead {
    const void* data;
    std::int32_t size;
};
#pragma pack(pop)

struct SteamFlatApi {
    bool(__cdecl* IsSteamRunning)() = nullptr;
    int(__cdecl* InitFlat)(char* err) = nullptr;
    void(__cdecl* Shutdown)() = nullptr;
    std::int32_t(__cdecl* GetHSteamPipe)() = nullptr;
    void(__cdecl* DispatchInit)() = nullptr;
    void(__cdecl* RunFrame)(std::int32_t) = nullptr;
    bool(__cdecl* GetNextCallback)(std::int32_t, CallbackMsg*) = nullptr;
    void(__cdecl* FreeLastCallback)(std::int32_t) = nullptr;
    bool(__cdecl* GetAPICallResult)(std::int32_t, std::uint64_t, void*, int, int, bool*) = nullptr;

    void*(__cdecl* User)() = nullptr;
    void*(__cdecl* Matchmaking)() = nullptr;
    void*(__cdecl* Friends)() = nullptr;
    void*(__cdecl* Messages)() = nullptr;
    void*(__cdecl* Utils)() = nullptr;

    std::uint64_t(__cdecl* GetSteamID)(void*) = nullptr;
    std::uint64_t(__cdecl* CreateLobby)(void*, int, int) = nullptr;
    std::uint64_t(__cdecl* JoinLobby)(void*, std::uint64_t) = nullptr;
    void(__cdecl* LeaveLobby)(void*, std::uint64_t) = nullptr;
    bool(__cdecl* SetLobbyData)(void*, std::uint64_t, const char*, const char*) = nullptr;
    const char*(__cdecl* GetLobbyData)(void*, std::uint64_t, const char*) = nullptr;
    std::uint64_t(__cdecl* GetLobbyOwner)(void*, std::uint64_t) = nullptr;
    int(__cdecl* GetNumLobbyMembers)(void*, std::uint64_t) = nullptr;
    std::uint64_t(__cdecl* GetLobbyMemberByIndex)(void*, std::uint64_t, int) = nullptr;
    bool(__cdecl* InviteUserToLobby)(void*, std::uint64_t, std::uint64_t) = nullptr;

    bool(__cdecl* SetRichPresence)(void*, const char*, const char*) = nullptr;
    void(__cdecl* InviteDialog)(void*, std::uint64_t) = nullptr;
    int(__cdecl* GetFriendCount)(void*, int) = nullptr;
    std::uint64_t(__cdecl* GetFriendByIndex)(void*, int, int) = nullptr;
    bool(__cdecl* GetFriendGamePlayed)(void*, std::uint64_t, FriendGameInfo*) = nullptr;
    const char*(__cdecl* GetFriendPersonaName)(void*, std::uint64_t) = nullptr;
    int(__cdecl* GetFriendPersonaState)(void*, std::uint64_t) = nullptr;
    const char*(__cdecl* GetPersonaName)(void*) = nullptr;

    void(__cdecl* IdentSet)(void*, std::uint64_t) = nullptr;
    std::uint64_t(__cdecl* IdentGet)(const void*) = nullptr;
    int(__cdecl* SendMessageToUser)(void*, const void*, const void*, std::uint32_t, int, int) = nullptr;
    int(__cdecl* ReceiveMessages)(void*, int, void**, int) = nullptr;
    bool(__cdecl* AcceptSession)(void*, const void*) = nullptr;
    bool(__cdecl* CloseSession)(void*, const void*) = nullptr;
    void(__cdecl* MessageRelease)(void*) = nullptr;
    void(__cdecl* InitRelay)(void*) = nullptr;
};

SteamFlatApi g_s;
void* g_user = nullptr;
void* g_mm = nullptr;
void* g_friends = nullptr;
void* g_msgs = nullptr;
void* g_utils = nullptr;
std::int32_t g_pipe = 0;

struct TcpStreamLink {
    bool active = false;
    std::uint64_t peerSid = 0;
    std::uint32_t id = 0;
    SOCKET sock = INVALID_SOCKET;
    std::vector<std::uint8_t> outBuf;
    bool closing = false;
};

void SetNonBlocking(SOCKET s) {
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
    int nodelay = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
}

void MakeIdent(std::uint8_t* buf, std::uint64_t sid) {
    std::memset(buf, 0, kIdentSize);
    g_s.IdentSet(buf, sid);
}

void SendSteamFrame(std::uint64_t sid, char type, std::uint32_t id, const std::uint8_t* data, std::size_t len) {
    if (!g_msgs || !g_s.SendMessageToUser || !g_s.IdentSet) return;
    std::uint8_t identBuf[kIdentSize];
    MakeIdent(identBuf, sid);
    std::vector<std::uint8_t> frame(5 + len);
    frame[0] = static_cast<std::uint8_t>(type);
    std::memcpy(frame.data() + 1, &id, 4);
    if (len > 0 && data) {
        std::memcpy(frame.data() + 5, data, len);
    }
    const int ch = (type == 'K' || type == 'B') ? 1 : 0;
    g_s.SendMessageToUser(g_msgs, identBuf, frame.data(), static_cast<std::uint32_t>(frame.size()),
                          kSendReliable | kSendNoNagle, ch);
}

template <typename T>
bool LoadReq(HMODULE m, T& fn, const char* name) {
    fn = reinterpret_cast<T>(GetProcAddress(m, name));
    if (!fn) {
        Logger::Warn(std::string("steam_api64.dll missing symbol: ") + name);
        return false;
    }
    return true;
}

template <typename T>
void LoadOpt(HMODULE m, T& fn, const char* name) {
    fn = reinterpret_cast<T>(GetProcAddress(m, name));
}

} // namespace

SteamRelay& SteamRelay::Instance() {
    static SteamRelay sInstance;
    return sInstance;
}

SteamRelay::~SteamRelay() {
    Shutdown();
}

bool SteamRelay::Init(const std::wstring& gameDir) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_steamInitOk) return true;
        m_gameDir = gameDir;

    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    const std::filesystem::path appIdPath = std::filesystem::path(gameDir) / L"steam_appid.txt";
    if (!std::filesystem::exists(appIdPath)) {
        std::ofstream f(appIdPath);
        if (f.is_open()) {
            f << "480";
        }
    }

    const std::filesystem::path steamDllPath = std::filesystem::path(gameDir) / L"steam_api64.dll";
    ProvideSteamApiDll(steamDllPath);
    HMODULE m = LoadLibraryW(steamDllPath.c_str());
    if (!m) {
        m = LoadLibraryW(L"steam_api64.dll");
    }
    if (!m) {
        m_status = "steam_api64.dll nao encontrada";
        Logger::Warn("steam_api64.dll not found; Steam relay disabled (Direct IP still works).");
        Notifications::Error("steam_api64.dll nao encontrada");
        return false;
    }
    m_steamModule = m;

    bool ok = true;
    ok &= LoadReq(m, g_s.IsSteamRunning, "SteamAPI_IsSteamRunning");
    ok &= LoadReq(m, g_s.InitFlat, "SteamAPI_InitFlat");
    ok &= LoadReq(m, g_s.Shutdown, "SteamAPI_Shutdown");
    ok &= LoadReq(m, g_s.GetHSteamPipe, "SteamAPI_GetHSteamPipe");
    ok &= LoadReq(m, g_s.DispatchInit, "SteamAPI_ManualDispatch_Init");
    ok &= LoadReq(m, g_s.RunFrame, "SteamAPI_ManualDispatch_RunFrame");
    ok &= LoadReq(m, g_s.GetNextCallback, "SteamAPI_ManualDispatch_GetNextCallback");
    ok &= LoadReq(m, g_s.FreeLastCallback, "SteamAPI_ManualDispatch_FreeLastCallback");
    ok &= LoadReq(m, g_s.GetAPICallResult, "SteamAPI_ManualDispatch_GetAPICallResult");
    ok &= LoadReq(m, g_s.User, "SteamAPI_SteamUser_v023");
    ok &= LoadReq(m, g_s.Matchmaking, "SteamAPI_SteamMatchmaking_v009");
    ok &= LoadReq(m, g_s.Friends, "SteamAPI_SteamFriends_v018");
    ok &= LoadReq(m, g_s.Messages, "SteamAPI_SteamNetworkingMessages_SteamAPI_v002");
    ok &= LoadReq(m, g_s.Utils, "SteamAPI_SteamNetworkingUtils_SteamAPI_v004");
    ok &= LoadReq(m, g_s.GetSteamID, "SteamAPI_ISteamUser_GetSteamID");
    ok &= LoadReq(m, g_s.CreateLobby, "SteamAPI_ISteamMatchmaking_CreateLobby");
    ok &= LoadReq(m, g_s.JoinLobby, "SteamAPI_ISteamMatchmaking_JoinLobby");
    ok &= LoadReq(m, g_s.LeaveLobby, "SteamAPI_ISteamMatchmaking_LeaveLobby");
    ok &= LoadReq(m, g_s.SetLobbyData, "SteamAPI_ISteamMatchmaking_SetLobbyData");
    ok &= LoadReq(m, g_s.GetLobbyData, "SteamAPI_ISteamMatchmaking_GetLobbyData");
    ok &= LoadReq(m, g_s.GetLobbyOwner, "SteamAPI_ISteamMatchmaking_GetLobbyOwner");
    ok &= LoadReq(m, g_s.GetNumLobbyMembers, "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers");
    ok &= LoadReq(m, g_s.GetLobbyMemberByIndex, "SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex");
    ok &= LoadReq(m, g_s.SetRichPresence, "SteamAPI_ISteamFriends_SetRichPresence");
    ok &= LoadReq(m, g_s.InviteDialog, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog");
    ok &= LoadReq(m, g_s.GetFriendCount, "SteamAPI_ISteamFriends_GetFriendCount");
    ok &= LoadReq(m, g_s.GetFriendByIndex, "SteamAPI_ISteamFriends_GetFriendByIndex");
    ok &= LoadReq(m, g_s.GetFriendGamePlayed, "SteamAPI_ISteamFriends_GetFriendGamePlayed");
    ok &= LoadReq(m, g_s.GetFriendPersonaName, "SteamAPI_ISteamFriends_GetFriendPersonaName");
    ok &= LoadReq(m, g_s.GetPersonaName, "SteamAPI_ISteamFriends_GetPersonaName");
    ok &= LoadReq(m, g_s.IdentSet, "SteamAPI_SteamNetworkingIdentity_SetSteamID64");
    ok &= LoadReq(m, g_s.IdentGet, "SteamAPI_SteamNetworkingIdentity_GetSteamID64");
    ok &= LoadReq(m, g_s.SendMessageToUser, "SteamAPI_ISteamNetworkingMessages_SendMessageToUser");
    ok &= LoadReq(m, g_s.ReceiveMessages, "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel");
    ok &= LoadReq(m, g_s.AcceptSession, "SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser");
    ok &= LoadReq(m, g_s.CloseSession, "SteamAPI_ISteamNetworkingMessages_CloseSessionWithUser");
    ok &= LoadReq(m, g_s.MessageRelease, "SteamAPI_SteamNetworkingMessage_t_Release");
    LoadOpt(m, g_s.InitRelay, "SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess");
    LoadOpt(m, g_s.InviteUserToLobby, "SteamAPI_ISteamMatchmaking_InviteUserToLobby");
    LoadOpt(m, g_s.GetFriendPersonaState, "SteamAPI_ISteamFriends_GetFriendPersonaState");

    if (!ok) {
        m_status = "steam_api64.dll incompativel";
        return false;
    }

    char err[1024] = "";
    int rc = g_s.InitFlat(err);
    if (rc != 0) {
        m_status = g_s.IsSteamRunning() ? ("Erro Steam: " + std::string(err)) : "Steam nao esta aberta";
        Logger::Warn("SteamAPI_InitFlat failed: " + m_status);
        Notifications::Error(g_s.IsSteamRunning() ? "Erro ao conectar na Steam" : "Steam nao esta aberta");
        return false;
    }

    g_s.DispatchInit();
    g_pipe = g_s.GetHSteamPipe();
    g_user = g_s.User();
    g_mm = g_s.Matchmaking();
    g_friends = g_s.Friends();
    g_msgs = g_s.Messages();
    g_utils = g_s.Utils();

    m_localSteamId = g_s.GetSteamID(g_user);
    const char* pname = g_s.GetPersonaName(g_friends);
    m_localName = (pname && *pname) ? pname : "SteamUser";
    if (g_s.InitRelay) g_s.InitRelay(g_utils);

        m_steamInitOk = true;
        m_status = "Conectado na Steam (" + m_localName + ")";
        Logger::Info("SteamRelay initialized: " + m_status);
    }
    RefreshFriends();
    return true;
}

void SteamRelay::Shutdown() {
    StopRelay();
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_steamInitOk && g_s.Shutdown) {
        g_s.Shutdown();
        m_steamInitOk = false;
    }
    if (m_steamModule) {
        FreeLibrary(static_cast<HMODULE>(m_steamModule));
        m_steamModule = nullptr;
    }
}

bool SteamRelay::IsSteamAvailable() const {
    return m_steamModule != nullptr;
}

bool SteamRelay::IsSteamConnected() const {
    return m_steamInitOk && g_s.IsSteamRunning && g_s.IsSteamRunning();
}

std::string SteamRelay::LocalPersonaName() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_localName;
}

std::uint64_t SteamRelay::LocalSteamId() const {
    return m_localSteamId;
}

void SteamRelay::RefreshFriends() {
    if (!IsSteamConnected() || !g_friends) return;
    std::lock_guard<std::mutex> apiLock(m_steamApiMutex);
    if (!m_threadRunning.load()) {
        PumpCallbacks();
    }

    std::vector<SteamFriendInfo> list;
    const int count = g_s.GetFriendCount(g_friends, 0x04 /* k_EFriendFlagImmediate */);
    for (int i = 0; i < count; ++i) {
        const std::uint64_t sid = g_s.GetFriendByIndex(g_friends, i, 0x04);
        if (!sid) continue;
        const int state = g_s.GetFriendPersonaState ? g_s.GetFriendPersonaState(g_friends, sid) : 1;
        if (state == 0) continue; // only online/away/busy friends

        SteamFriendInfo info{};
        info.steamId = sid;
        const char* name = g_s.GetFriendPersonaName(g_friends, sid);
        info.name = (name && *name) ? name : "?";
        info.personaState = state;

        FriendGameInfo fgi{};
        if (g_s.GetFriendGamePlayed(g_friends, sid, &fgi)) {
            const std::uint32_t appId = static_cast<std::uint32_t>(fgi.game_id & 0xFFFFFFu);
            if (appId == 480 || fgi.lobby != 0) {
                info.inCoop = true;
                info.lobbyId = fgi.lobby;
            }
        }
        list.push_back(std::move(info));
    }

    std::sort(list.begin(), list.end(), [](const SteamFriendInfo& a, const SteamFriendInfo& b) {
        if (a.inCoop != b.inCoop) return a.inCoop > b.inCoop;
        return a.name < b.name;
    });

    std::lock_guard<std::mutex> lock(m_mutex);
    m_friends = std::move(list);
}

std::vector<SteamFriendInfo> SteamRelay::GetOnlineFriends() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_friends;
}

bool SteamRelay::StartHost(std::uint16_t localServerPort) {
    if (!IsSteamConnected()) {
        Notifications::Error("Steam nao conectada");
        return false;
    }
    StopRelay();

    m_targetServerPort = localServerPort;
    m_lobbyId = 0;
    m_lobbyFailed = false;
    m_mode = SteamRelayMode::Hosting;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = "Criando lobby Steam...";
    }

    g_s.CreateLobby(g_mm, 1 /* friends only */, kMaxPeers + 1);
    m_threadRunning = true;
    m_thread = std::thread(&SteamRelay::RelayThreadMain, this);
    return true;
}

bool SteamRelay::StartHostAndInvite(std::uint16_t localServerPort, std::uint64_t friendSteamId) {
    if (!StartHost(localServerPort)) {
        m_pendingInviteFriend = 0;
        return false;
    }
    const std::uint64_t lid = m_lobbyId.load();
    if (lid != 0 && friendSteamId != 0 && g_s.InviteUserToLobby) {
        if (g_s.InviteUserToLobby(g_mm, lid, friendSteamId)) {
            Notifications::Info("Convite enviado para amigo");
        }
    } else {
        m_pendingInviteFriend = friendSteamId;
    }
    return true;
}

bool SteamRelay::StartJoinLobby(std::uint64_t lobbyId) {
    if (!IsSteamConnected() || lobbyId == 0) return false;
    StopRelay();

    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET) {
        Logger::Error("[Steam] Failed to create local relay listen socket.");
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(listenSock, 8) != 0) {
        Logger::Error("[Steam] Failed to bind local relay listen socket.");
        closesocket(listenSock);
        return false;
    }
    int len = sizeof(addr);
    getsockname(listenSock, reinterpret_cast<sockaddr*>(&addr), &len);
    const std::uint16_t boundPort = ntohs(addr.sin_port);
    SetNonBlocking(listenSock);

    m_listenSocket = static_cast<std::uint64_t>(listenSock);
    m_localListenPort = boundPort;
    m_lobbyId = lobbyId;
    m_hostSteamId = 0;
    m_lobbyFailed = false;
    m_mode = SteamRelayMode::Joining;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = "Entrando na sala Steam...";
    }

    Logger::Info("[Steam] Bound local relay listener on 127.0.0.1:" + std::to_string(boundPort) +
                 ", joining lobby " + std::to_string(lobbyId));
    {
        std::lock_guard<std::mutex> apiLock(m_steamApiMutex);
        g_s.JoinLobby(g_mm, lobbyId);
    }
    m_threadRunning = true;
    m_thread = std::thread(&SteamRelay::RelayThreadMain, this);
    return true;
}

bool SteamRelay::StartJoinCode(const std::string& code) {
    if (code.empty()) return false;
    std::uint64_t id = 0;
    try {
        id = std::stoull(code);
    } catch (...) {
        return false;
    }
    return StartJoinLobby(id);
}

void SteamRelay::StopRelay() {
    m_threadRunning = false;
    m_pendingInviteFriend = 0;
    m_pendingJoinConnectPort = 0;
    if (m_thread.joinable()) {
        m_thread.join();
    }
    const std::uint64_t lid = m_lobbyId.exchange(0);
    if (lid && g_mm && g_s.LeaveLobby) {
        g_s.LeaveLobby(g_mm, lid);
    }
    if (g_friends && g_s.SetRichPresence) {
        g_s.SetRichPresence(g_friends, "connect", "");
        g_s.SetRichPresence(g_friends, "status", "");
    }
    m_mode = SteamRelayMode::Idle;
    m_localListenPort = 0;
    if (m_listenSocket != ~0ULL) {
        closesocket(static_cast<SOCKET>(m_listenSocket));
        m_listenSocket = ~0ULL;
    }
    m_peerCount = 0;
    if (m_steamInitOk) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = "Conectado na Steam (" + m_localName + ")";
    }
}

void SteamRelay::PumpIdle() {
    if (m_threadRunning.load()) return;
    std::lock_guard<std::mutex> apiLock(m_steamApiMutex);
    PumpCallbacks();
}

std::uint16_t SteamRelay::ConsumePendingJoinPort() {
    return m_pendingJoinConnectPort.exchange(0);
}

bool SteamRelay::InviteFriend(std::uint64_t friendSteamId) {
    const std::uint64_t lid = m_lobbyId.load();
    if (!IsSteamConnected() || lid == 0 || friendSteamId == 0) return false;
    if (g_s.InviteUserToLobby) {
        if (g_s.InviteUserToLobby(g_mm, lid, friendSteamId)) {
            Notifications::Info("Convite Steam enviado");
            return true;
        }
    }
    if (g_s.InviteDialog) {
        g_s.InviteDialog(g_friends, lid);
        return true;
    }
    return false;
}

void SteamRelay::OpenInviteOverlay() {
    const std::uint64_t lid = m_lobbyId.load();
    if (IsSteamConnected() && lid != 0 && g_s.InviteDialog) {
        g_s.InviteDialog(g_friends, lid);
    }
}

SteamRelayMode SteamRelay::Mode() const { return m_mode.load(); }
std::uint64_t SteamRelay::LobbyId() const { return m_lobbyId.load(); }
std::string SteamRelay::LobbyCode() const {
    const std::uint64_t lid = m_lobbyId.load();
    return lid ? std::to_string(lid) : "";
}
std::uint16_t SteamRelay::LocalRelayPort() const { return m_localListenPort.load(); }
std::string SteamRelay::StatusText() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_status;
}
int SteamRelay::ConnectedPeerCount() const { return m_peerCount.load(); }

void SteamRelay::HandleLobbyCreated(const void* data) {
    const auto* c = static_cast<const LobbyCreated*>(data);
    if (m_mode != SteamRelayMode::Hosting || m_lobbyId.load() != 0 || m_lobbyFailed) return;
    if (c->result != 1) {
        m_lobbyFailed = true;
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = "Falha ao criar lobby Steam";
        Notifications::Error("Falha ao criar sala Steam");
        return;
    }
    m_lobbyId = c->lobby;
    g_s.SetLobbyData(g_mm, c->lobby, "ootsteam", "1");
    g_s.SetLobbyData(g_mm, c->lobby, "ver", "1");
    g_s.SetLobbyData(g_mm, c->lobby, "host", m_localName.c_str());

    char buf[64];
    std::snprintf(buf, sizeof(buf), "+connect_lobby %llu", static_cast<unsigned long long>(c->lobby));
    g_s.SetRichPresence(g_friends, "connect", buf);
    g_s.SetRichPresence(g_friends, "status", "Hospedando Ocarina Co-op");

    std::lock_guard<std::mutex> lock(m_mutex);
    m_status = "Hospedando! Codigo: " + std::to_string(c->lobby);
    Logger::Info("Steam lobby created: " + std::to_string(c->lobby));
    Notifications::Success("Sala Steam criada", std::to_string(c->lobby).c_str(), 4.0f);

    const std::uint64_t invFriend = m_pendingInviteFriend.exchange(0);
    if (invFriend != 0 && g_s.InviteUserToLobby) {
        if (g_s.InviteUserToLobby(g_mm, c->lobby, invFriend)) {
            Notifications::Info("Convite enviado para amigo");
        }
    }
}

void SteamRelay::HandleLobbyEnter(const void* data) {
    const auto* e = static_cast<const LobbyEnter*>(data);
    if (m_mode != SteamRelayMode::Joining || e->lobby != m_lobbyId.load() || m_hostSteamId != 0 || m_lobbyFailed) return;
    if (e->response != 1) {
        m_lobbyFailed = true;
        Logger::Error("[Steam] CB_LOBBY_ENTER failed lobby=" + std::to_string(e->lobby) +
                      " response=" + std::to_string(e->response));
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = "Falha ao entrar no lobby";
        Notifications::Error("Falha ao entrar na sala Steam");
        return;
    }
    m_lobbyId = e->lobby;
    m_hostSteamId = g_s.GetLobbyOwner(g_mm, e->lobby);
    // Two games on one account share the SteamID, so P2P packets never reach the host. Do not leave the lobby here:
    // membership is per account, and leaving would destroy the host's lobby.
    if (m_hostSteamId != 0 && m_hostSteamId == m_localSteamId) {
        m_hostSteamId = 0;
        m_lobbyFailed = true;
        m_lobbyId = 0;
        Logger::Error("[Steam] host and joiner use the same Steam account");
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = "Mesma conta Steam do host: use Conectar ao IP 127.0.0.1";
        Notifications::Error("Mesma conta Steam", "use Conectar ao IP", 10.0f);
        return;
    }
    if (m_hostSteamId != 0) {
        std::uint8_t identBuf[kIdentSize];
        MakeIdent(identBuf, m_hostSteamId);
        g_s.AcceptSession(g_msgs, identBuf);
        SendSteamFrame(m_hostSteamId, 'K', 0, nullptr, 0);
    }
    const std::uint16_t lp = m_localListenPort.load();
    Logger::Info("[Steam] CB_LOBBY_ENTER lobby=" + std::to_string(e->lobby) +
                 " hostSteamId=" + std::to_string(m_hostSteamId) +
                 " localPort=" + std::to_string(lp));
    if (lp != 0) {
        m_pendingJoinConnectPort = lp;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_status = "Conectado ao lobby " + std::to_string(e->lobby);
    Notifications::Success("Entrou na sala Steam");
}

void SteamRelay::HandleLobbyChatUpdate(const void* data) {
    const auto* u = static_cast<const LobbyChatUpdate*>(data);
    if (u->state & (0x2 | 0x4 | 0x8 | 0x10)) {
        std::uint8_t identBuf[kIdentSize];
        MakeIdent(identBuf, u->user_changed);
        g_s.CloseSession(g_msgs, identBuf);
    }
}

void SteamRelay::PumpCallbacks() {
    if (!m_steamInitOk) return;
    CallbackMsg msg{};
    g_s.RunFrame(g_pipe);
    while (g_s.GetNextCallback(g_pipe, &msg)) {
        if (msg.callback == kCbCallCompleted) {
            const auto* done = reinterpret_cast<const APICallCompleted*>(msg.param);
            std::vector<std::uint8_t> buf(done->param_size + 16, 0);
            bool failed = true;
            if (g_s.GetAPICallResult(g_pipe, done->call, buf.data(), static_cast<int>(done->param_size),
                                     done->callback, &failed) && !failed) {
                if (done->callback == kCbLobbyCreated) HandleLobbyCreated(buf.data());
                else if (done->callback == kCbLobbyEnter) HandleLobbyEnter(buf.data());
            }
        } else if (msg.callback == kCbLobbyCreated) {
            HandleLobbyCreated(msg.param);
        } else if (msg.callback == kCbLobbyEnter) {
            HandleLobbyEnter(msg.param);
        } else if (msg.callback == kCbLobbyJoinRequested) {
            m_inviteLobby = *reinterpret_cast<const std::uint64_t*>(msg.param);
        } else if (msg.callback == kCbRichPresenceJoin) {
            const std::string text(reinterpret_cast<const char*>(msg.param) + 8, 255);
            const auto at = text.find("+connect_lobby ");
            if (at != std::string::npos) m_inviteLobby = std::strtoull(text.c_str() + at + 15, nullptr, 10);
        } else if (msg.callback == kCbLobbyChatUpdate) {
            HandleLobbyChatUpdate(msg.param);
        } else if (msg.callback == kCbSessionRequest) {
            const std::uint64_t sid = g_s.IdentGet(msg.param);
            if (m_lobbyId.load() != 0) {
                std::uint8_t identBuf[kIdentSize];
                MakeIdent(identBuf, sid);
                g_s.AcceptSession(g_msgs, identBuf);
                Logger::Info("[Steam] Accepted P2P session from steamId=" + std::to_string(sid));
            }
        }
        g_s.FreeLastCallback(g_pipe);
    }
}

void SteamRelay::RelayThreadMain() {
    std::vector<TcpStreamLink> links;
    std::uint32_t nextStreamId = 1;
    SOCKET listenSock = (m_listenSocket != ~0ULL) ? static_cast<SOCKET>(m_listenSocket) : INVALID_SOCKET;
    std::uint64_t txBytes = 0;
    std::uint64_t rxBytes = 0;
    auto lastKeepAlive = std::chrono::steady_clock::now();
    auto lastStatLog = std::chrono::steady_clock::now();

    std::uint8_t rxBuf[kChunkSize];
    while (m_threadRunning.load()) {
        {
            std::lock_guard<std::mutex> apiLock(m_steamApiMutex);
            PumpCallbacks();
        }

        const auto now = std::chrono::steady_clock::now();
        if (m_mode == SteamRelayMode::Joining && m_hostSteamId != 0 &&
            now - lastKeepAlive >= std::chrono::seconds(1)) {
            lastKeepAlive = now;
            std::lock_guard<std::mutex> apiLock(m_steamApiMutex);
            SendSteamFrame(m_hostSteamId, 'K', 0, nullptr, 0);
        }

        // Accept new local game client if joining
        if (listenSock != INVALID_SOCKET && m_hostSteamId != 0) {
            SOCKET client = accept(listenSock, nullptr, nullptr);
            if (client != INVALID_SOCKET) {
                SetNonBlocking(client);
                TcpStreamLink link{};
                link.active = true;
                link.peerSid = m_hostSteamId;
                link.id = nextStreamId++;
                link.sock = client;
                links.push_back(std::move(link));
                Logger::Info("[Steam] Joiner local TCP accepted -> opening Steam stream id=" +
                             std::to_string(links.back().id));
                std::lock_guard<std::mutex> apiLock(m_steamApiMutex);
                SendSteamFrame(m_hostSteamId, 'O', links.back().id, nullptr, 0);
            }
        }

        // Receive Steam P2P messages (channel 0 data/open/close + channel 1 keep-alive)
        void* msgs[64];
        {
            std::lock_guard<std::mutex> apiLock(m_steamApiMutex);
            int n1 = g_s.ReceiveMessages(g_msgs, 1, msgs, 64);
            for (int i = 0; i < n1; ++i) {
                g_s.MessageRelease(msgs[i]);
            }
            int n = g_s.ReceiveMessages(g_msgs, 0, msgs, 64);
            for (int i = 0; i < n; ++i) {
                const std::uint64_t sid = g_s.IdentGet(static_cast<const char*>(msgs[i]) + 16);
                const auto* head = static_cast<const MsgHead*>(msgs[i]);
                const auto* d = static_cast<const std::uint8_t*>(head->data);
                if (head->size >= 5) {
                    std::uint32_t id = 0;
                    std::memcpy(&id, d + 1, 4);
                    auto it = std::find_if(links.begin(), links.end(), [&](const TcpStreamLink& l) {
                        return l.active && l.peerSid == sid && l.id == id;
                    });
                    if (d[0] == 'O' && m_mode == SteamRelayMode::Hosting) {
                        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                        sockaddr_in a{};
                        a.sin_family = AF_INET;
                        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                        a.sin_port = htons(m_targetServerPort.load());
                        if (s != INVALID_SOCKET && connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0) {
                            SetNonBlocking(s);
                            TcpStreamLink link{};
                            link.active = true;
                            link.peerSid = sid;
                            link.id = id;
                            link.sock = s;
                            links.push_back(std::move(link));
                            Logger::Info("[Steam] Host opened stream id=" + std::to_string(id) +
                                         " for peer=" + std::to_string(sid));
                        } else {
                            Logger::Warn("[Steam] Host failed to connect local server for stream id=" +
                                         std::to_string(id));
                            if (s != INVALID_SOCKET) closesocket(s);
                            SendSteamFrame(sid, 'C', id, nullptr, 0);
                        }
                    } else if (d[0] == 'D' && it != links.end()) {
                        const std::size_t payloadLen = static_cast<std::size_t>(head->size - 5);
                        it->outBuf.insert(it->outBuf.end(), d + 5, d + head->size);
                        rxBytes += payloadLen;
                    } else if (d[0] == 'C' && it != links.end()) {
                        it->closing = true;
                    }
                }
                g_s.MessageRelease(msgs[i]);
            }
        }

        // Pump TCP sockets <-> Steam
        for (auto& l : links) {
            if (!l.active) continue;
            if (!l.outBuf.empty()) {
                int sent = send(l.sock, reinterpret_cast<const char*>(l.outBuf.data()),
                                static_cast<int>(l.outBuf.size()), 0);
                if (sent > 0) {
                    l.outBuf.erase(l.outBuf.begin(), l.outBuf.begin() + sent);
                }
            }
            int recvd = recv(l.sock, reinterpret_cast<char*>(rxBuf), sizeof(rxBuf), 0);
            if (recvd > 0) {
                std::lock_guard<std::mutex> apiLock(m_steamApiMutex);
                SendSteamFrame(l.peerSid, 'D', l.id, rxBuf, static_cast<std::size_t>(recvd));
                txBytes += static_cast<std::size_t>(recvd);
            } else if (recvd == 0 || (recvd < 0 && WSAGetLastError() != WSAEWOULDBLOCK)) {
                std::lock_guard<std::mutex> apiLock(m_steamApiMutex);
                SendSteamFrame(l.peerSid, 'C', l.id, nullptr, 0);
                closesocket(l.sock);
                l.active = false;
            } else if (l.closing && l.outBuf.empty()) {
                closesocket(l.sock);
                l.active = false;
            }
        }
        links.erase(std::remove_if(links.begin(), links.end(), [](const TcpStreamLink& l) { return !l.active; }),
                    links.end());
        m_peerCount = static_cast<int>(links.size());

        if (now - lastStatLog >= std::chrono::seconds(5)) {
            lastStatLog = now;
            if (!links.empty() || txBytes > 0 || rxBytes > 0) {
                Logger::Info("[Steam] Relay stats: streams=" + std::to_string(links.size()) +
                             " txBytes=" + std::to_string(txBytes) +
                             " rxBytes=" + std::to_string(rxBytes));
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    for (auto& l : links) {
        if (l.active && l.sock != INVALID_SOCKET) closesocket(l.sock);
    }
    if (listenSock != INVALID_SOCKET) {
        closesocket(listenSock);
        m_listenSocket = ~0ULL;
    }
}

} // namespace coop
