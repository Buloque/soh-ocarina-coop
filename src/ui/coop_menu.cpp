#include "skins/skin_pack.h"
#include "ui/coop_menu.h"
#include "coop/coop_bridge.h"
#include "coop/enemy_harness.h"
#include "core/logger.h"
#include "net/embedded_server.h"
#include "net/steam_relay.h"
#include "skins/skin_manager.h"
#include "skins/skin_preview.h"
#include "ui/notifications.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>

namespace coop {
namespace {

constexpr char kModKey[] = "OcarinaCoop";
const SohMenuApi* g_menu = nullptr;
std::wstring g_gameDir;

char g_lobbyCodeBuf[64] = "";
char g_directIpBuf[128] = "127.0.0.1";
char g_portBuf[16] = "21050";
int g_directPort = 21050;
char g_nicknameBuf[64] = "Player";
char g_customNicknameBuf[64] = "Player";
int g_nameSource = 0; // 0 = Steam, 1 = Nome do Save, 2 = Personalizado
int g_pitchEnabled = 1;
int g_pitchPercent = 100;
int g_autoRotatePreview = 1;
int g_previewYawDeg = 20;
int g_previewAge = 0; // 0 = Adulto, 1 = Crianca
int g_shareItemsAndChests = 1;
int g_shareAmmoRupeesHp = 0;
int g_notifyImportantItems = 1;
int g_ghostStyle = 1; // 0 azulado, 1 meio invisível
int g_downedStyle = 0; // ícone de quem caiu: 0 enche ao levantar, 1 esvazia com o tempo
int g_downedRevive = 1;
int g_coopCutscene = 1;
int g_livePause = 1;
int g_pvpEnabled = 0;
int g_hidePlayersInCutscenes = 1;
int g_sharedSave = 1;
int g_teleportOnJoin = 1;
int g_debugFollowPlayer = 0;
int g_logEnabled = 0;
// Bumped when a default changes, so configs saved by older versions receive the new ones once.
constexpr int kDefaultsVersion = 2;
int g_friendRefreshTick = 0;
std::unordered_map<std::uint64_t, std::chrono::steady_clock::time_point> g_inviteCooldowns;

bool CheckAndStartInviteCooldown(std::uint64_t steamId) {
    const auto now = std::chrono::steady_clock::now();
    auto it = g_inviteCooldowns.find(steamId);
    if (it != g_inviteCooldowns.end()) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - it->second).count();
        if (elapsed < 10) {
            const int rem = static_cast<int>(10 - elapsed);
            const std::string msg = "Aguarde " + std::to_string(rem) + "s para convidar novamente";
            Notifications::Info(msg.c_str(), nullptr, 2.5f);
            return false;
        }
    }
    g_inviteCooldowns[steamId] = now;
    return true;
}

void SanitizeNumericPort() {
    std::string digits;
    for (std::size_t i = 0; g_portBuf[i] != '\0'; ++i) {
        if (std::isdigit(static_cast<unsigned char>(g_portBuf[i]))) {
            digits.push_back(g_portBuf[i]);
        }
    }
    if (digits.size() > 5) {
        digits.resize(5);
    }
    int parsed = digits.empty() ? 21050 : std::atoi(digits.c_str());
    parsed = std::clamp(parsed, 1, 65535);
    g_directPort = parsed;
    std::snprintf(g_portBuf, sizeof(g_portBuf), "%s", digits.c_str());
}

void PushIdentityToBridge() {
    const auto& skin = SkinManager::Instance().SelectedSkin();
    std::string skinRef;
    if (!skin.isBuiltIn && !skin.o2rPath.empty()) {
        const std::string fileName = std::filesystem::path(skin.o2rPath).filename().string();
        skinRef = (skin.resource.empty() ? skin.id : skin.resource) + "|" + fileName;
    }
    const float mult = std::clamp(static_cast<float>(g_pitchPercent) / 100.0f, 0.5f, 2.0f);
    CoopBridge::Instance().SetIdentity(g_nicknameBuf, skinRef, mult, g_pitchEnabled != 0);
}

// As party admin the two host options are the party's: after an admin change my own stored values must not
// overwrite them the next time any option is pushed.
void AdoptPartyHostOptions(const ZORoomSnapshot& snap) {
    if (!snap.hasParty || !snap.isPartyAdmin) return;
    g_downedRevive = snap.downedRevive;
    g_coopCutscene = snap.coopCutscene;
    // the server tells players without a party what these boxes show
    EmbeddedServer::Instance().SetDownedRevive(g_downedRevive != 0);
    EmbeddedServer::Instance().SetCoopCutscene(g_coopCutscene != 0);
}

void PushPartySettingsToBridge() {
    CoopBridge::Instance().SetPartySettings(
        g_shareItemsAndChests != 0,
        g_shareAmmoRupeesHp != 0,
        false,
        false,
        false
    );
}

void PushBehaviorOptionsToBridge() {
    CoopBridge::Instance().SetBehaviorOptions(
        g_pvpEnabled != 0,
        g_hidePlayersInCutscenes != 0,
        g_notifyImportantItems != 0,
        g_ghostStyle,
        g_downedRevive != 0,
        g_coopCutscene != 0,
        g_livePause != 0,
        g_downedStyle
    );
    CoopBridge::Instance().SetSharedSave(g_sharedSave != 0);
    EmbeddedServer::Instance().SetCoopCutscene(g_coopCutscene != 0);
    EmbeddedServer::Instance().SetDownedRevive(g_downedRevive != 0);
}

std::string ResolveActiveNickname() {
    if (g_nameSource == 0) {
        if (SteamRelay::Instance().IsSteamConnected()) {
            const std::string steamName = SteamRelay::Instance().LocalPersonaName();
            if (!steamName.empty()) {
                return steamName;
            }
        }
        return "Player";
    }
    if (g_nameSource == 1) {
        const std::string saveName = CoopBridge::Instance().GetSavePlayerName();
        if (!saveName.empty()) {
            return saveName;
        }
        return "Link";
    }
    return (g_customNicknameBuf[0] != '\0') ? std::string(g_customNicknameBuf) : std::string("Player");
}

void SyncActiveNicknameToBridge(bool forcePush = false) {
    const std::string resolved = ResolveActiveNickname();
    if (forcePush || std::strcmp(g_nicknameBuf, resolved.c_str()) != 0) {
        std::snprintf(g_nicknameBuf, sizeof(g_nicknameBuf), "%s", resolved.c_str());
        if (g_menu) {
            g_menu->set_string(kModKey, "Nickname", g_nicknameBuf);
        }
        PushIdentityToBridge();
    }
}

std::filesystem::path PersistentConfigPath() {
    if (g_gameDir.empty()) {
        return std::filesystem::path("OcarinaCoop.cfg");
    }
    return std::filesystem::path(g_gameDir) / L"OcarinaCoop.cfg";
}

void SavePersistentConfig() {
    const auto path = PersistentConfigPath();
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) return;
    out << "NameSource=" << g_nameSource << "\n";
    out << "CustomNickname=" << g_customNicknameBuf << "\n";
    out << "SkinId=" << SkinManager::Instance().SelectedSkin().id << "\n";
    out << "PreviewAge=" << g_previewAge << "\n";
    out << "AutoRotatePreview=" << g_autoRotatePreview << "\n";
    out << "PreviewYawDeg=" << g_previewYawDeg << "\n";
    out << "PitchEnabled=" << g_pitchEnabled << "\n";
    out << "PitchPercent=" << g_pitchPercent << "\n";
    out << "DirectIp=" << g_directIpBuf << "\n";
    out << "DirectPort=" << g_directPort << "\n";
    out << "ShareItemsAndChests=" << g_shareItemsAndChests << "\n";
    out << "ShareAmmoRupeesHp=" << g_shareAmmoRupeesHp << "\n";
    out << "NotifyImportantItems=" << g_notifyImportantItems << "\n";
    out << "SharedSave=" << g_sharedSave << "\n";
    out << "TeleportOnJoin=" << g_teleportOnJoin << "\n";
    out << "PvpEnabled=" << g_pvpEnabled << "\n";
    out << "HidePlayersInCutscenes=" << g_hidePlayersInCutscenes << "\n";
    out << "GhostStyle=" << g_ghostStyle << "\n";
    out << "DownedStyle=" << g_downedStyle << "\n";
    out << "DownedRevive=" << g_downedRevive << "\n";
    out << "CoopCutscene=" << g_coopCutscene << "\n";
    out << "LivePause=" << g_livePause << "\n";
    out << "LogEnabled=" << g_logEnabled << "\n";
    out << "Defaults=" << kDefaultsVersion << "\n";
}

bool LoadPersistentConfig() {
    const auto path = PersistentConfigPath();
    std::ifstream in(path);
    if (!in.is_open()) return false;
    std::string line;
    int defaults = 1;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string val = line.substr(eq + 1);
        if (key == "NameSource") g_nameSource = std::clamp(std::atoi(val.c_str()), 0, 2);
        else if (key == "CustomNickname") std::snprintf(g_customNicknameBuf, sizeof(g_customNicknameBuf), "%s", val.c_str());
        else if (key == "SkinId") SkinManager::Instance().SelectById(val);
        else if (key == "PreviewAge") g_previewAge = std::clamp(std::atoi(val.c_str()), 0, 1);
        else if (key == "AutoRotatePreview") g_autoRotatePreview = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "PreviewYawDeg") g_previewYawDeg = std::clamp(std::atoi(val.c_str()), 0, 360);
        else if (key == "PitchEnabled") g_pitchEnabled = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "PitchPercent") g_pitchPercent = std::clamp(std::atoi(val.c_str()), 50, 200);
        else if (key == "DirectIp" && !val.empty()) std::snprintf(g_directIpBuf, sizeof(g_directIpBuf), "%s", val.c_str());
        else if (key == "DirectPort") {
            g_directPort = std::clamp(std::atoi(val.c_str()), 1, 65535);
            std::snprintf(g_portBuf, sizeof(g_portBuf), "%d", g_directPort);
        }
        else if (key == "ShareItemsAndChests") g_shareItemsAndChests = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "ShareAmmoRupeesHp") g_shareAmmoRupeesHp = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "NotifyImportantItems") g_notifyImportantItems = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "SharedSave") g_sharedSave = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "TeleportOnJoin") g_teleportOnJoin = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "PvpEnabled") g_pvpEnabled = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "HidePlayersInCutscenes") g_hidePlayersInCutscenes = std::atoi(val.c_str()) ? 1 : 0;
            else if (key == "GhostStyle") g_ghostStyle = std::atoi(val.c_str()) ? 1 : 0;
            else if (key == "DownedStyle") g_downedStyle = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "DownedRevive") g_downedRevive = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "CoopCutscene") g_coopCutscene = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "LivePause") g_livePause = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "LogEnabled") g_logEnabled = std::atoi(val.c_str()) ? 1 : 0;
        else if (key == "Defaults") defaults = std::atoi(val.c_str());
    }
    if (defaults < kDefaultsVersion) {
        in.close();
        g_downedRevive = g_coopCutscene = g_livePause = g_ghostStyle = 1;
        g_logEnabled = 0;
        g_menu->set_int(kModKey, "DownedRevive", 1);
        g_menu->set_int(kModKey, "CoopCutscene", 1);
        g_menu->set_int(kModKey, "LivePause", 1);
        g_menu->set_int(kModKey, "GhostStyle", 1);
        g_menu->set_int(kModKey, "LogEnabled", 0);
        SavePersistentConfig();
    }
    return true;
}

// The log option alone, needed before the rest of the config: a start that crashes must still be written down.
bool SavedLogOn() {
    int on = g_menu->get_int(kModKey, "LogEnabled", 0);
    int defaults = kDefaultsVersion;
    std::ifstream in(PersistentConfigPath());
    std::string line;
    if (in.is_open()) defaults = 1;
    while (std::getline(in, line)) {
        if (line.rfind("LogEnabled=", 0) == 0) on = std::atoi(line.c_str() + 11);
        else if (line.rfind("Defaults=", 0) == 0) defaults = std::atoi(line.c_str() + 9);
    }
    return defaults >= kDefaultsVersion && on != 0;
}

void AutoSelectPreviewAge(const SkinInfo& skin) {
    if (!skin.hasAdult && skin.hasChild) {
        g_previewAge = 1;
    } else if (skin.hasAdult && !skin.hasChild) {
        g_previewAge = 0;
    }
}

// Steam work that must happen with the menu closed. A thread timer runs on the game's main thread, between
// frames, when its message loop is pumped (the loader has no per-frame callback).
UINT_PTR g_steamTimer = 0;
void CALLBACK SteamTimer(HWND, UINT, UINT_PTR, DWORD);

void DrawReceivedSkins();
void ClearReceivedSkins();

void OnReady(void*) {
    if (!g_menu) return;

    ClearReceivedSkins(); // before anything is mounted
    Logger::SetEnabled(SavedLogOn());
    CoopBridge::Instance().OnGameReady(g_gameDir);
    SteamRelay::Instance().Init(g_gameDir);
    SkinPreview::Init(g_gameDir);

    g_nameSource = std::clamp(g_menu->get_int(kModKey, "NameSource", 0), 0, 2);
    const std::string savedCustom = g_menu->get_string(kModKey, "CustomNickname", "Player");
    std::snprintf(g_customNicknameBuf, sizeof(g_customNicknameBuf), "%s",
                  savedCustom.empty() ? "Player" : savedCustom.c_str());

    const std::string savedSkin = g_menu->get_string(kModKey, "SkinId", "");
    SkinManager::Instance().SelectById(savedSkin);

    g_pitchEnabled = g_menu->get_int(kModKey, "PitchEnabled", 1);
    g_pitchPercent = std::clamp(g_menu->get_int(kModKey, "PitchPercent", 100), 50, 200);

    g_directPort = std::clamp(g_menu->get_int(kModKey, "DirectPort", 21050), 1, 65535);
    std::snprintf(g_portBuf, sizeof(g_portBuf), "%d", g_directPort);

    g_shareItemsAndChests = g_menu->get_int(kModKey, "ShareItemsAndChests", 1);
    g_shareAmmoRupeesHp = g_menu->get_int(kModKey, "ShareAmmoRupeesHp", 0);
    g_notifyImportantItems = g_menu->get_int(kModKey, "NotifyImportantItems", 1);
    g_pvpEnabled = g_menu->get_int(kModKey, "PvpEnabled", 0);
    g_hidePlayersInCutscenes = g_menu->get_int(kModKey, "HidePlayersInCutscenes", 1);
    g_ghostStyle = g_menu->get_int(kModKey, "GhostStyle", g_ghostStyle);
    g_downedStyle = g_menu->get_int(kModKey, "DownedStyle", g_downedStyle);
    g_downedRevive = g_menu->get_int(kModKey, "DownedRevive", g_downedRevive);
    g_coopCutscene = g_menu->get_int(kModKey, "CoopCutscene", g_coopCutscene);
    g_livePause = g_menu->get_int(kModKey, "LivePause", g_livePause);
    g_sharedSave = g_menu->get_int(kModKey, "SharedSave", 1);
    g_teleportOnJoin = g_menu->get_int(kModKey, "TeleportOnJoin", 1);
    g_logEnabled = g_menu->get_int(kModKey, "LogEnabled", 0);

    if (!LoadPersistentConfig()) {
        SavePersistentConfig();
    }

    AutoSelectPreviewAge(SkinManager::Instance().SelectedSkin());
    EmbeddedServer::Instance().SetTeleportOnJoin(g_teleportOnJoin != 0);
    g_debugFollowPlayer = 0;
    CoopBridge::Instance().SetDebugFollowPlayer(false);
    Logger::SetEnabled(g_logEnabled != 0);

    EnemyHarness::SetLizalfosSplitEnabled(true);
    EnemyHarness::SetBossSplitEnabled(true);

    SyncActiveNicknameToBridge(true);
    PushPartySettingsToBridge();
    PushBehaviorOptionsToBridge();
    if (!g_steamTimer) g_steamTimer = SetTimer(nullptr, 0, 100, SteamTimer);
    Logger::Info("CoopMenu OnReady initialized ZeldaOnline bridge, SteamRelay & SkinPreview.");
}

// --- Layout helpers -------------------------------------------------------
// The loader only offers plain controls, so structure comes from titles, thin
// bars drawn with canvas and blank space.
constexpr float kRuleWidth = 460.0f;
constexpr std::uint32_t kAccent = 0xFF3FB4E8; // 0xAABBGGRR: gold
constexpr std::uint32_t kGood = 0xFF5AC85A;
constexpr std::uint32_t kWarn = 0xFF32C8F0;
constexpr std::uint32_t kBad = 0xFF4A4AD2;

void Bar(float width, float height, std::uint32_t color) {
    if (SOH_MENU_HAS(g_menu, canvas)) {
        g_menu->canvas(width, height, color, nullptr, nullptr, 0);
    }
}

void Space() {
    Bar(1.0f, 8.0f, 0);
}

void Section(const char* title) {
    Space();
    g_menu->text(title);
    Bar(kRuleWidth, 2.0f, kAccent);
}

void Status(std::uint32_t color, const std::string& line) {
    Bar(kRuleWidth, 4.0f, color);
    g_menu->text(line.c_str());
}

// Before joining someone else's room: drop our own connection and stop our embedded server.
void LeaveRoomBeforeJoin() {
    auto& bridge = CoopBridge::Instance();
    // Disconnect() reloads the scene, so only call it when there is a connection or an attempt to drop.
    if (bridge.IsConnected() || bridge.GetSnapshot().connecting) bridge.Disconnect();
    EmbeddedServer::Instance().Stop();
}

void CALLBACK SteamTimer(HWND, UINT, UINT_PTR, DWORD) {
    auto& steam = SteamRelay::Instance();
    auto& bridge = CoopBridge::Instance();
    steam.PumpIdle();
    if (const std::uint64_t lobby = steam.ConsumeInviteLobby()) {
        if (lobby != steam.LobbyId() || !bridge.IsConnected()) {
            LeaveRoomBeforeJoin();
            steam.StartJoinLobby(lobby);
        }
    }
    if (const std::uint16_t pendingPort = steam.ConsumePendingJoinPort()) {
        bridge.Connect("127.0.0.1", pendingPort, g_nicknameBuf);
        PushIdentityToBridge();
    }
}

// Skins other players are wearing: download progress, and a button to keep each one.
void DrawReceivedSkins() {
    namespace fs = std::filesystem;
    for (const auto& [file, percent] : CoopBridge::SkinDownloads()) {
        g_menu->text(("Baixando " + file.substr(0, file.find('.')) + ":  " + std::to_string(percent) + "%").c_str());
        Bar(kRuleWidth * (std::max)(percent, 1) / 100.0f, 10.0f, kGood);
    }
    auto& sm = SkinManager::Instance();
    const fs::path game(g_gameDir);
    std::error_code ec;
    for (fs::directory_iterator it(SkinReceivedDir(game), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string file = it->path().filename().string();
        const bool pack = file.ends_with(kSkinPackSuffix);
        if (!pack && !file.ends_with(".o2r")) continue;
        const std::string resource = file.substr(0, file.size() - std::strlen(pack ? kSkinPackSuffix : ".o2r"));
        const std::string name = pack ? resource.substr(0, resource.rfind('_')) : resource;
        bool installed = false;
        if (pack) {
            for (const auto& s : sm.Skins()) installed = installed || s.resource == resource;
        } else {
            std::error_code ignored;
            installed = fs::exists(game / L"mods" / L"skins" / it->path().filename(), ignored) ||
                        fs::exists(game / L"mods" / it->path().filename(), ignored);
        }
        if (installed) continue;
        const std::string label = "Baixar " + name + " para mods\\Skins##get_" + file;
        if (!g_menu->button(label.c_str())) continue;
        if (pack) {
            CoopBridge::Instance().RequestSkinZip(resource); // the owner must still be online
            Notifications::Info("Pedindo a zip ao dono da skin", name.c_str(), 4.0f);
        } else {
            std::error_code copyError;
            fs::create_directories(game / L"mods" / L"Skins", copyError);
            fs::copy_file(it->path(), game / L"mods" / L"Skins" / it->path().filename(), copyError);
            if (copyError) {
                Notifications::Error("Não foi possível salvar a skin");
            } else {
                sm.Rescan();
                Notifications::Success("Skin salva", name.c_str(), 4.0f);
            }
        }
    }
}

void ClearReceivedSkins() {
    std::error_code ec; // a mounted file may refuse to go: the next start takes it
    if (!g_gameDir.empty()) std::filesystem::remove_all(SkinReceivedDir(std::filesystem::path(g_gameDir)), ec);
}

// --- Pages ----------------------------------------------------------------
void DrawSteamFriendsPage(void*) {
    if (!g_menu) return;
    if (g_nameSource == 1) SyncActiveNicknameToBridge(false);
    auto& steam = SteamRelay::Instance();
    auto& server = EmbeddedServer::Instance();
    auto& bridge = CoopBridge::Instance();

    if (++g_friendRefreshTick >= 90) {
        g_friendRefreshTick = 0;
        steam.RefreshFriends();
    }

    Status(!steam.IsSteamConnected() ? kBad : (bridge.IsConnected() ? kGood : kWarn),
           "Steam: " + steam.StatusText());
    g_menu->text(("Servidor: " + server.StatusText() +
                  "  |  Jogadores via Steam: " + std::to_string(steam.ConnectedPeerCount())).c_str());

    if (!steam.IsSteamConnected()) {
        if (g_menu->button("Reconectar Steam")) {
            if (steam.Init(g_gameDir) &&
                (g_nicknameBuf[0] == '\0' || std::strcmp(g_nicknameBuf, "Player") == 0)) {
                std::snprintf(g_nicknameBuf, sizeof(g_nicknameBuf), "%s", steam.LocalPersonaName().c_str());
                g_menu->set_string(kModKey, "Nickname", g_nicknameBuf);
                PushIdentityToBridge();
            }
        }
    }

    Section("SALA STEAM");
    if (steam.Mode() == SteamRelayMode::Idle) {
        if (g_menu->button("Hospedar via Steam")) {
            if (server.Start(static_cast<std::uint16_t>(g_directPort))) {
                steam.StartHost(static_cast<std::uint16_t>(g_directPort));
                bridge.Connect("127.0.0.1", static_cast<std::uint16_t>(g_directPort), g_nicknameBuf);
                PushIdentityToBridge();
            } else {
                Notifications::Error("Falha ao iniciar servidor embutido");
            }
        }
    } else {
        const std::string code = steam.LobbyCode();
        if (!code.empty()) {
            g_menu->text(("Código da sala:  " + code).c_str());
            if (g_menu->button("Copiar Código da Sala")) {
                if (OpenClipboard(nullptr)) {
                    EmptyClipboard();
                    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, code.size() + 1);
                    if (hg) {
                        std::memcpy(GlobalLock(hg), code.c_str(), code.size() + 1);
                        GlobalUnlock(hg);
                        SetClipboardData(CF_TEXT, hg);
                    }
                    CloseClipboard();
                    Notifications::Info("Código copiado");
                }
            }
        }
        if (g_menu->button("Parar Host / Sair do Relay")) {
            bridge.Disconnect();
            steam.StopRelay();
            server.Stop();
            Notifications::Info("Desconectado da sala");
        }
    }

    Space();
    g_menu->input_text("Código##join", g_lobbyCodeBuf, sizeof(g_lobbyCodeBuf));
    if (g_menu->button("Entrar pelo Código")) {
        const std::uint64_t lobby = std::strtoull(g_lobbyCodeBuf, nullptr, 10);
        const bool validCode = lobby != 0 && std::strspn(g_lobbyCodeBuf, "0123456789") == std::strlen(g_lobbyCodeBuf);
        // LobbyId() stays set after a failed join, so it only counts while we are connected.
        if (validCode && lobby == steam.LobbyId() && bridge.IsConnected()) {
            Notifications::Info("Você já está nessa sala");
        } else {
            if (validCode && steam.IsSteamConnected()) LeaveRoomBeforeJoin();
            if (!steam.StartJoinCode(g_lobbyCodeBuf)) {
                Notifications::Error("Código de sala inválido");
            }
        }
    }

    Section("AMIGOS ONLINE");
    g_menu->text("Clique em um amigo para entrar na sala dele ou convidá-lo.");
    if (g_menu->button("Atualizar Lista")) {
        steam.RefreshFriends();
    }
    Space();
    const auto friends = steam.GetOnlineFriends();
    if (friends.empty()) {
        g_menu->text("Nenhum amigo online visível na Steam.");
    } else {
        int shown = 0;
        for (const auto& f : friends) {
            if (++shown > 16) break;
            if (f.lobbyId != 0) {
                const std::string btn = f.name + "  [Entrar]##f_" + std::to_string(f.steamId);
                if (g_menu->button(btn.c_str())) {
                    if (f.lobbyId == steam.LobbyId() && bridge.IsConnected()) {
                        Notifications::Info("Você já está nessa sala");
                    } else {
                        LeaveRoomBeforeJoin();
                        steam.StartJoinLobby(f.lobbyId);
                    }
                }
            } else if (steam.Mode() == SteamRelayMode::Hosting && steam.LobbyId() != 0) {
                const std::string btn = f.name + "##f_" + std::to_string(f.steamId);
                if (g_menu->button(btn.c_str())) {
                    if (CheckAndStartInviteCooldown(f.steamId)) {
                        steam.InviteFriend(f.steamId);
                    }
                }
            } else {
                const std::string btn = f.name + "##f_" + std::to_string(f.steamId);
                if (g_menu->button(btn.c_str())) {
                    if (CheckAndStartInviteCooldown(f.steamId)) {
                        if (server.Start(static_cast<std::uint16_t>(g_directPort))) {
                            steam.StartHostAndInvite(static_cast<std::uint16_t>(g_directPort), f.steamId);
                            bridge.Connect("127.0.0.1", static_cast<std::uint16_t>(g_directPort), g_nicknameBuf);
                            PushIdentityToBridge();
                        } else {
                            Notifications::Error("Falha ao iniciar servidor embutido");
                        }
                    }
                }
            }
        }
    }

    Section("CONEXÃO DIRETA (IP / LAN)");
    if (g_menu->input_text("Host / IP", g_directIpBuf, sizeof(g_directIpBuf))) {
        SavePersistentConfig();
    }
    if (g_menu->input_text("Porta", g_portBuf, sizeof(g_portBuf))) {
        SanitizeNumericPort();
        g_menu->set_int(kModKey, "DirectPort", g_directPort);
        SavePersistentConfig();
    }
    if (!bridge.IsConnected()) {
        if (g_menu->button("Hospedar IP / LAN")) {
            SanitizeNumericPort();
            if (server.Start(static_cast<std::uint16_t>(g_directPort))) {
                bridge.Connect("127.0.0.1", static_cast<std::uint16_t>(g_directPort), g_nicknameBuf);
                PushIdentityToBridge();
            } else {
                Notifications::Error("Falha ao iniciar servidor LAN");
            }
        }
        if (g_menu->button("Conectar ao IP")) {
            SanitizeNumericPort();
            bridge.Connect(g_directIpBuf, static_cast<std::uint16_t>(g_directPort), g_nicknameBuf);
            PushIdentityToBridge();
        }
    } else {
        if (g_menu->button("Desconectar")) {
            bridge.Disconnect();
            server.Stop();
        }
    }
}

void DrawPartyRoomPage(void*) {
    if (!g_menu) return;
    auto& bridge = CoopBridge::Instance();
    const ZORoomSnapshot snap = bridge.GetSnapshot();
    AdoptPartyHostOptions(snap);

    Status(snap.connected ? kGood : (snap.connecting ? kWarn : kBad),
           snap.connected ? "Conectado" : (snap.connecting ? "Conectando..." : "Desconectado"));

    if (snap.hasParty) {
        if (g_menu->button("Sair da Party")) {
            bridge.LeaveParty();
        }
    } else {
        if (g_menu->button("Criar Party")) {
            bridge.CreateParty();
        }
    }

    Section(("JOGADORES (" + std::to_string(snap.playerCount) + ")").c_str());
    if (snap.playerCount == 0) {
        g_menu->text("Ninguém conectado ainda.");
    }
    for (int i = 0; i < snap.playerCount; ++i) {
        const auto& p = snap.players[i];
        std::string info = std::string(p.name) +
                           (p.networkId == snap.myNetworkId ? " (você)" : "") +
                           (p.isInParty ? "  [Na Party]" : "") +
                           "  -  Cena " + std::to_string(p.sceneNum) +
                           ", Sala " + std::to_string(p.roomIndex);
        g_menu->text(info.c_str());
        if (snap.hasParty && !p.isInParty && p.networkId != snap.myNetworkId) {
            std::string invLabel = "Convidar para Party##" + std::to_string(p.networkId);
            if (g_menu->button(invLabel.c_str())) {
                bridge.InvitePlayer(p.networkId);
            }
        }
        if (p.pendingInvitePartyId != 0) {
            std::string accLabel = "Aceitar Convite##" + std::to_string(p.pendingInvitePartyId);
            if (g_menu->button(accLabel.c_str())) {
                bridge.AcceptInvite(p.networkId, p.pendingInvitePartyId);
            }
        }
    }

    Section("COMPARTILHAMENTO (HOST)");
    if (g_menu->checkbox("Itens, baús e progresso", &g_shareItemsAndChests)) {
        g_menu->set_int(kModKey, "ShareItemsAndChests", g_shareItemsAndChests);
        PushPartySettingsToBridge();
        SavePersistentConfig();
    }
    if (g_menu->checkbox("Rupees, munição e corações", &g_shareAmmoRupeesHp)) {
        g_menu->set_int(kModKey, "ShareAmmoRupeesHp", g_shareAmmoRupeesHp);
        PushPartySettingsToBridge();
        SavePersistentConfig();
    }
    g_menu->text("Inimigos e objetos do mundo são sempre sincronizados.");

    Section("SESSÃO");
    if (g_menu->checkbox("Salvar em conjunto (todos salvam juntos)", &g_sharedSave)) {
        g_menu->set_int(kModKey, "SharedSave", g_sharedSave);
        PushBehaviorOptionsToBridge();
        SavePersistentConfig();
    }
    if (g_menu->checkbox("Trazer quem entrar até mim (host)", &g_teleportOnJoin)) {
        g_menu->set_int(kModKey, "TeleportOnJoin", g_teleportOnJoin);
        EmbeddedServer::Instance().SetTeleportOnJoin(g_teleportOnJoin != 0);
        SavePersistentConfig();
    }
    if (g_menu->checkbox("Notificar itens importantes", &g_notifyImportantItems)) {
        g_menu->set_int(kModKey, "NotifyImportantItems", g_notifyImportantItems);
        PushBehaviorOptionsToBridge();
        SavePersistentConfig();
    }
}

void DrawSkinsProfilePage(void*) {
    if (!g_menu) return;
    auto& sm = SkinManager::Instance();

    SyncActiveNicknameToBridge(false);

    Section("NOME");
    if (g_menu->combo("Origem do nome", &g_nameSource, "Steam\0Nome do Save\0Personalizado\0")) {
        g_menu->set_int(kModKey, "NameSource", g_nameSource);
        SyncActiveNicknameToBridge(true);
        SavePersistentConfig();
    }
    if (g_nameSource == 2) {
        if (g_menu->input_text("Nome personalizado", g_customNicknameBuf, sizeof(g_customNicknameBuf))) {
            g_menu->set_string(kModKey, "CustomNickname", g_customNicknameBuf);
            SyncActiveNicknameToBridge(true);
            SavePersistentConfig();
        }
    }
    g_menu->text(("No jogo você aparece como:  " + std::string(g_nicknameBuf)).c_str());

    Section("VOZ");
    if (g_menu->checkbox("Alterar o tom da voz", &g_pitchEnabled)) {
        g_menu->set_int(kModKey, "PitchEnabled", g_pitchEnabled);
        PushIdentityToBridge();
        SavePersistentConfig();
    }
    if (g_pitchEnabled && g_menu->slider_int("Tom (%)", &g_pitchPercent, 50, 200)) {
        g_menu->set_int(kModKey, "PitchPercent", g_pitchPercent);
        PushIdentityToBridge();
        SavePersistentConfig();
    }
    const std::pair<const char*, int> voices[] = { { "Voz grossa", 50 }, { "Voz normal", 100 }, { "Voz fina", 135 } };
    for (const auto& [label, percent] : voices) {
        if (!g_menu->button(label)) continue;
        g_pitchEnabled = 1;
        g_pitchPercent = percent;
        g_menu->set_int(kModKey, "PitchEnabled", g_pitchEnabled);
        g_menu->set_int(kModKey, "PitchPercent", g_pitchPercent);
        PushIdentityToBridge();
        SavePersistentConfig();
    }

    Section("SKIN");
    int idx = sm.SelectedIndex();
    if (g_menu->combo("Skin", &idx, sm.ComboItems())) {
        sm.SelectByIndex(idx);
        AutoSelectPreviewAge(sm.SelectedSkin());
        g_menu->set_string(kModKey, "SkinId", sm.SelectedSkin().id.c_str());
        PushIdentityToBridge();
        SavePersistentConfig();
    }
    if (g_menu->button("Procurar novas skins (mods\\Skins)")) {
        sm.Rescan();
        Notifications::Info("Skins atualizadas");
    }

    DrawReceivedSkins();

    const auto& cur = sm.SelectedSkin();
    g_menu->text(("Em uso:  " + cur.displayName +
                  (cur.isBuiltIn ? "  [padrão]" : cur.resource.empty() ? "  [personalizada]" : "  [pacote]")).c_str());
    for (const std::string& warning : sm.Warnings()) {
        g_menu->text(warning.c_str());
    }

    Section("PRÉVIA");
    if (g_menu->combo("Idade", &g_previewAge, "Adulto\0Criança\0")) {
        SavePersistentConfig();
    }
    if (g_menu->checkbox("Girar automaticamente", &g_autoRotatePreview)) {
        SavePersistentConfig();
    }
    if (!g_autoRotatePreview) {
        if (g_menu->slider_int("Ângulo", &g_previewYawDeg, 0, 360)) {
            SavePersistentConfig();
        }
    }
    SkinPreview::Draw(g_menu, cur, g_previewAge == 0,
                      g_autoRotatePreview != 0, static_cast<float>(g_previewYawDeg));
}

void DrawSyncCombatPage(void*) {
    if (!g_menu) return;
    const ZORoomSnapshot snap = CoopBridge::Instance().GetSnapshot();
    AdoptPartyHostOptions(snap);

    Status(snap.connected ? kGood : kBad,
           std::string(snap.connected ? "Sincronizando" : "Desconectado") +
               "  |  Atores sincronizados: " + std::to_string(snap.networkedActorCount));
    g_menu->text("Inimigos, pedras, vasos, arbustos, blocos e bombas.");
    g_menu->text("Lizalfos e Stalfos se dividem; chefes alternam o alvo.");

    Section("JOGO");
    if (g_menu->checkbox("PvP (os dois precisam ativar)", &g_pvpEnabled)) {
        g_menu->set_int(kModKey, "PvpEnabled", g_pvpEnabled);
        PushBehaviorOptionsToBridge();
        SavePersistentConfig();
    }
    if (g_menu->checkbox("Ocultar jogadores em baús e cutscenes", &g_hidePlayersInCutscenes)) {
        g_menu->set_int(kModKey, "HidePlayersInCutscenes", g_hidePlayersInCutscenes);
        PushBehaviorOptionsToBridge();
        SavePersistentConfig();
    }

    // host options: a guest only sees what the party admin chose
    const bool loose = snap.connected && !snap.hasParty && !EmbeddedServer::Instance().IsRunning();
    const bool guest = (snap.hasParty && !snap.isPartyAdmin) || loose;
    const bool revive = guest ? snap.downedRevive != 0 : g_downedRevive != 0;
    if (guest) {
        g_menu->text(revive ? "Cair em vez de morrer: ligado (definido pelo host)"
                            : "Cair em vez de morrer: desligado (definido pelo host)");
        g_menu->text(snap.coopCutscene ? "Cutscenes em conjunto: ligado (definido pelo host)"
                                       : "Cutscenes em conjunto: desligado (definido pelo host)");
    } else {
        if (g_menu->checkbox("Cair em vez de morrer (host)", &g_downedRevive)) {
            g_menu->set_int(kModKey, "DownedRevive", g_downedRevive);
            PushBehaviorOptionsToBridge();
            SavePersistentConfig();
        }
        if (g_menu->checkbox("Cutscenes em conjunto e puxar o parceiro (host)", &g_coopCutscene)) {
            g_menu->set_int(kModKey, "CoopCutscene", g_coopCutscene);
            PushBehaviorOptionsToBridge();
            SavePersistentConfig();
        }
    }
    if (revive && g_menu->combo("Ícone de quem caiu", &g_downedStyle,
                                        "Coração que enche, com segundos\0Coração que esvazia com o tempo\0")) {
        g_menu->set_int(kModKey, "DownedStyle", g_downedStyle);
        PushBehaviorOptionsToBridge();
        SavePersistentConfig();
    }

    if (g_menu->checkbox("Inventário com o jogo ao fundo (experimental)", &g_livePause)) {
        g_menu->set_int(kModKey, "LivePause", g_livePause);
        PushBehaviorOptionsToBridge();
        SavePersistentConfig();
    }

    if (g_menu->combo("Visual do fantasma", &g_ghostStyle, "Azulado\0Meio invisível\0")) {
        g_menu->set_int(kModKey, "GhostStyle", g_ghostStyle);
        PushBehaviorOptionsToBridge();
        SavePersistentConfig();
    }

    Section("FICOU PRESO?");
    if (g_menu->button("Voltar para a última porta##sync")) {
        CoopBridge::Instance().UnstuckMe();
        Notifications::Info("Voltando para a última porta", nullptr, 3.0f);
    }

    Section("DIAGNÓSTICO");
    if (g_menu->checkbox("Gravar log", &g_logEnabled)) {
        g_menu->set_int(kModKey, "LogEnabled", g_logEnabled);
        Logger::SetEnabled(g_logEnabled != 0);
        SavePersistentConfig();
    }
    if (g_logEnabled) {
        g_menu->text(("Arquivo: logs/" + Logger::CurrentLogFilename()).c_str());
    }
    if (g_menu->button("Abrir pasta de logs")) {
        const std::filesystem::path logDir = std::filesystem::path(g_gameDir) / L"logs";
        ShellExecuteW(nullptr, L"open", logDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

// --- Debug ----------------------------------------------------------------
struct DebugWarpTarget {
    const char* label;
    std::int32_t entrance;
    std::int32_t room;
    float x, y, z;
    bool usePos;
};

constexpr DebugWarpTarget kBossWarps[] = {
        { "Queen Gohma (Deku Tree)",       0x040F, 0, 0.0f, 0.0f, 0.0f, false },
        { "King Dodongo (Dodongo Cavern)", 0x040B, 0, 0.0f, 0.0f, 0.0f, false },
        { "Barinade (Jabu-Jabu)",          0x0301, 0, 0.0f, 0.0f, 0.0f, false },
        { "Phantom Ganon (Forest)",        0x000C, 0, 0.0f, 0.0f, 0.0f, false },
        { "Volvagia (Fire)",               0x0305, 0, 0.0f, 0.0f, 0.0f, false },
        { "Morpha (Water)",                0x0417, 0, 0.0f, 0.0f, 0.0f, false },
        { "Bongo Bongo (Shadow)",          0x0413, 0, 0.0f, 0.0f, 0.0f, false },
        { "Twinrova (Spirit)",             0x008D, 0, 0.0f, 0.0f, 0.0f, false },
        { "Ganondorf (Castelo)",           0x041F, 0, 0.0f, 0.0f, 0.0f, false },
        { "Ganon (Final)",                 0x0517, 0, 0.0f, 0.0f, 0.0f, false },
};

constexpr DebugWarpTarget kUniqueEnemyWarps[] = {
        { "Lizalfos Par (Dodongo Cavern)", 0x0004, 3, 3560.0f, 100.0f, -1517.0f, true },
        { "Trio Deku Scrub 2-3-1 (Deku Tree)", 0x0000, 9, -650.0f, -1880.0f, -720.0f, true },
        { "Stalfos Par (Forest Temple)", 0x0169, 6, 120.0f, 467.0f, -3150.0f, true },
        { "Dark Link (Water Temple)", 0x0010, 13, -3120.0f, 1040.0f, -2450.0f, true },
        { "Dead Hand (Fundo do Poco)", 0x0098, 4, 960.0f, -20.0f, 210.0f, true },
        { "Dead Hand (Shadow Temple)", 0x0037, 4, -2130.0f, -63.0f, -408.0f, true },
        { "Iron Knuckle (Spirit, sala 10)", 0x0082, 10, -1110.0f, 1003.0f, 1475.0f, true },
        { "Iron Knuckle (Spirit, sala 20)", 0x0082, 20, 1380.0f, 1003.0f, 1473.0f, true },
        { "Nabooru Knuckle (antes da Twinrova)", 0x008D, 1, -1130.0f, 0.0f, 1150.0f, true },
        { "Flare Dancer (Fire Temple, sala 3)", 0x0165, 3, -260.0f, 0.0f, -1030.0f, true },
        { "Flare Dancer (Fire Temple, sala 24)", 0x0165, 24, -2700.0f, 2840.0f, -90.0f, true },
        { "Moblin Gigante (Meadow, adulto)", 0x00FC, 0, -3.0f, 160.0f, -1150.0f, true },
        { "Wolfos (Meadow, crianca)", 0x00FC, 0, 0.0f, 0.0f, 0.0f, false },
        { "White Wolfos (Ice Cavern)", 0x0088, 7, -1220.0f, 287.0f, 830.0f, true },
        { "Gerudo (fale com o carpinteiro)", 0x0486, 1, 1912.0f, 0.0f, -2700.0f, true },
        { "Poe Joelle (Forest Temple)", 0x0169, 12, -560.0f, 827.0f, -3380.0f, true },
        { "Poe Beth (Forest Temple)", 0x0169, 13, 670.0f, 827.0f, -3380.0f, true },
        { "Poe Amy (Forest Temple)", 0x0169, 16, 2000.0f, 403.0f, -1400.0f, true },
        { "Big Octo (precisa trazer a Ruto)", 0x0028, 6, -1080.0f, -1025.0f, -3343.0f, true },
        { "Tentaculo Parasita (Jabu, sala 8)", 0x0028, 8, 1.0f, -340.0f, -5600.0f, true },
};

// A combo with the list and one button: thirty buttons in a column are hard to scan.
template <std::size_t N>
void DrawWarpPicker(const char* comboLabel, const char* buttonLabel, const DebugWarpTarget (&targets)[N],
                    int& selected) {
    std::string items;
    for (const auto& w : targets) {
        items += w.label;
        items += '\0';
    }
    items += '\0';
    g_menu->combo(comboLabel, &selected, items.c_str());
    if (selected < 0 || selected >= static_cast<int>(N)) {
        selected = 0;
    }
    if (g_menu->button(buttonLabel)) {
        const auto& w = targets[selected];
        CoopBridge::Instance().DebugWarp(w.entrance, w.room, w.x, w.y, w.z, w.usePos);
        Notifications::Info("Teleportando...", w.label, 3.0f);
    }
}

struct DebugNotification {
    const char* label;
    void (*fire)();
};

const DebugNotification kDebugNotifications[] = {
    { "Conectado ao servidor", [] { Notifications::Success("Conectado ao servidor co-op"); } },
    { "Desconectado do co-op", [] { Notifications::Info("Desconectado do co-op"); } },
    { "Falha ao conectar", [] { Notifications::Error("Falha ao conectar co-op", "Tempo limite esgotado"); } },
    { "Jogador conectou", [] { Notifications::Success("Jogador conectou na sala", nullptr, 5.0f); } },
    { "Jogador saiu", [] { Notifications::Info("Jogador saiu da sala", nullptr, 4.0f); } },
    { "Convite de Party", [] { Notifications::Info("Jogador convidou para a Party", nullptr, 5.0f); } },
    { "Baixando skin", [] { Notifications::Info("Baixando skin...", "Zelda", 4.0f); } },
    { "Skin aplicada", [] { Notifications::Success("Skin aplicada", "Zelda", 4.0f); } },
    { "Item importante", [] { Notifications::Success("Jogador pegou: Espada Kokiri", nullptr, 4.5f); } },
    { "Jogador salvou", [] { Notifications::Info("Jogador salvou o jogo", nullptr, 4.0f); } },
    { "Jogo salvo em conjunto", [] { Notifications::Success("Jogo salvo em conjunto!", nullptr, 4.0f); } },
    { "Convite Steam enviado", [] { Notifications::Success("Convite enviado", "Amigo", 3.5f); } },
    { "Cooldown de convite", [] { Notifications::Info("Aguarde 10s para convidar novamente", nullptr, 2.5f); } },
};

void DrawDebugPage(void*) {
    if (!g_menu) return;
    const ZORoomSnapshot snap = CoopBridge::Instance().GetSnapshot();
    static int bossIndex = 0;
    static int enemyIndex = 0;
    static int notificationIndex = 0;

    Section("TELEPORTE: CHEFES");
    DrawWarpPicker("Chefe", "Ir para o chefe", kBossWarps, bossIndex);

    Section("TELEPORTE: INIMIGOS ÚNICOS");
    DrawWarpPicker("Inimigo", "Ir para o inimigo", kUniqueEnemyWarps, enemyIndex);
    Space();
    g_menu->text("Carregue um save antes. A idade do Link não muda.");
    g_menu->text("Chefes derrotados e salas limpas aparecem vazios.");

    Section("OUTROS JOGADORES");
    if (g_menu->checkbox("Seguir automaticamente (mesma cena)", &g_debugFollowPlayer)) {
        CoopBridge::Instance().SetDebugFollowPlayer(g_debugFollowPlayer != 0);
        Notifications::Info(g_debugFollowPlayer ? "Auto-Follow ativado" : "Auto-Follow desativado", nullptr, 2.5f);
    }
    int otherCount = 0;
    for (int i = 0; i < snap.playerCount; ++i) {
        const auto& p = snap.players[i];
        if (p.networkId == snap.myNetworkId)
            continue;
        ++otherCount;
        const std::string btn = "Ir até " + std::string(p.name) +
                                " (cena " + std::to_string(p.sceneNum) + ")##tp_" + std::to_string(p.networkId);
        if (g_menu->button(btn.c_str())) {
            CoopBridge::Instance().TeleportToPlayer(p.networkId);
            Notifications::Info(("Teleportando para " + std::string(p.name)).c_str(), nullptr, 3.0f);
        }
        const std::string pull = "Puxar " + std::string(p.name) + " até mim##pull_" + std::to_string(p.networkId);
        if (g_menu->button(pull.c_str())) {
            CoopBridge::Instance().TeleportToPlayer(p.networkId | 0x8000); // the server reads the high bit as "pull"
            Notifications::Info(("Puxando " + std::string(p.name)).c_str(), nullptr, 3.0f);
        }
    }
    if (otherCount == 0) {
        g_menu->text("Nenhum outro jogador online.");
    }
    if (g_menu->button("Voltar para a última porta##dbg")) {
        CoopBridge::Instance().UnstuckMe();
        Notifications::Info("Voltando para a última porta", nullptr, 3.0f);
    }

    Section("TESTE DE NOTIFICAÇÕES");
    std::string items;
    for (const auto& n : kDebugNotifications) {
        items += n.label;
        items += '\0';
    }
    items += '\0';
    g_menu->combo("Notificação", &notificationIndex, items.c_str());
    if (notificationIndex < 0 || notificationIndex >= static_cast<int>(std::size(kDebugNotifications))) {
        notificationIndex = 0;
    }
    if (g_menu->button("Testar esta")) {
        kDebugNotifications[notificationIndex].fire();
    }
    if (g_menu->button("Disparar todas")) {
        for (const auto& n : kDebugNotifications) {
            n.fire();
        }
    }
}

} // namespace

void CoopMenu::Shutdown() {
    if (g_steamTimer) KillTimer(nullptr, g_steamTimer);
    g_steamTimer = 0;
    ClearReceivedSkins();
}

bool CoopMenu::Register(const SohMenuApi* menu, const std::wstring& gameDir) {
    g_menu = menu;
    g_gameDir = gameDir;
    Notifications::Init(menu);
    if (!g_menu) {
        Logger::Warn("SohGetMenuApi() returned NULL; menu tab will not be shown.");
        return false;
    }

    int ok = 1;
    ok &= g_menu->add_page("Co-op", "Steam & Amigos", DrawSteamFriendsPage, nullptr);
    ok &= g_menu->add_page("Co-op", "Party & Sala", DrawPartyRoomPage, nullptr);
    ok &= g_menu->add_page("Co-op", "Skins & Perfil", DrawSkinsProfilePage, nullptr);
    ok &= g_menu->add_page("Co-op", "Sync & Combate", DrawSyncCombatPage, nullptr);
    ok &= g_menu->add_page("Co-op", "Debug", DrawDebugPage, nullptr);
    ok &= g_menu->on_ready(OnReady, nullptr);

    if (ok) {
        Logger::Info("Registered top tab 'Co-op' with 5 pages via SohMenuApi.");
    } else {
        Logger::Warn("One or more 'Co-op' pages failed to register.");
    }
    return ok != 0;
}

const SohMenuApi* CoopMenu::Api() {
    return g_menu;
}

} // namespace coop
