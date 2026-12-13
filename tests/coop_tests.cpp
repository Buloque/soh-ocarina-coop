#include "coop/enemy_harness.h"
#include "net/embedded_server.h"
#include "net/steam_dll.h"
#include "net/oot_server/BytePacking.hpp"
#include "net/oot_server/ByteStream.hpp"
#include "net/oot_server/Packet.hpp"
#include "net/oot_server/PacketTypes.hpp"
#include "skins/model_preview/mesh.h"
#include "skins/model_preview/view.h"
#include "skins/skin_manager.h"
#include "skins/skin_pack.h"
#include "miniz.h"
#include "zo/PartySettings.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <cassert>
#include <cstdlib>
#undef assert
#define assert(expr) do { if (!(expr)) { std::fprintf(stderr, "ASSERT FAILED (%s:%d): %s\n", __FILE__, __LINE__, #expr); std::abort(); } } while (0)
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

void TestSkinScanner() {
    const std::wstring testClientDir = L"test_env\\client1";
    if (!std::filesystem::exists(testClientDir)) {
        std::printf("[SKIP] TestSkinScanner (test_env/client1 missing)\n");
        return;
    }
    auto& sm = coop::SkinManager::Instance();
    sm.Init(testClientDir);
    const auto& skins = sm.Skins();
    // Should contain 1 built-in + 20 custom skins from mods/skins/, excluding VanillaMouseKeyboard.o2r
    assert(skins.size() == 21);
    for (const auto& s : skins) {
        assert(s.id != "VanillaMouseKeyboard");
        assert(s.id != "VanillaMouseHD-PtBr");
    }
    std::printf("[PASS] TestSkinScanner: found %zu skins (1 built-in + 20 custom, excluded non-skins)\n",
                skins.size());
}

void TestSkinPackFromZip() {
    namespace fs = std::filesystem;
    const fs::path testEnv = L"test_env";
    const fs::path zipName = L"hatsune_miku_model_voice_konatizer_noncolorable.zip";
    const fs::path fixture = testEnv / L"fixtures" / zipName;
    if (!fs::exists(fixture)) {
        std::printf("[SKIP] TestSkinPackFromZip (test_env/fixtures zip missing)\n");
        return;
    }
    const fs::path gameDir = fs::temp_directory_path() / L"ocarinacoop_skinpack_test";
    fs::remove_all(gameDir);
    fs::create_directories(gameDir / L"mods" / L"skins"); // lower case on purpose
    fs::copy_file(fixture, gameDir / L"mods" / L"skins" / zipName);

    // Zips that are not packs are ignored without a warning.
    {
        mz_zip_archive other{};
        const std::string otherZip = (gameDir / L"mods" / L"skins" / L"other.zip").string();
        assert(mz_zip_writer_init_file(&other, otherZip.c_str(), 0));
        assert(mz_zip_writer_add_mem(&other, "mymod.o2r", "x", 1, MZ_DEFAULT_COMPRESSION));
        assert(mz_zip_writer_add_mem(&other, "miku-adult-model.txt", "x", 1, MZ_DEFAULT_COMPRESSION));
        assert(mz_zip_writer_finalize_archive(&other));
        mz_zip_writer_end(&other);
        std::ofstream(gameDir / L"mods" / L"skins" / L"broken.zip") << "not a zip";
    }

    std::vector<std::string> problems;
    const auto packs = coop::BuildSkinPacks(gameDir, problems);
    for (const auto& p : problems) std::printf("  problem: %s\n", p.c_str());
    assert(problems.empty() && packs.size() == 1);
    const coop::SkinPack& pack = packs[0];
    assert(pack.name == "hatsune_miku_model_voice_konatizer_noncolorable");
    assert(pack.hasAdult && pack.hasChild && pack.hasVoice);
    assert(pack.resource.size() <= 73);
    // The merged archive is outside mods/, where the game would mount it at boot.
    assert(fs::path(pack.archivePath).parent_path() == coop::SkinPackCacheDir(gameDir));
    for (const auto& entry : fs::recursive_directory_iterator(gameDir / L"mods")) {
        assert(entry.path().extension() != L".o2r");
    }

    std::set<std::string> names;
    std::vector<std::pair<std::string, std::string>> xml;
    mz_zip_archive zip{};
    assert(mz_zip_reader_init_file(&zip, pack.archivePath.c_str(), 0));
    for (unsigned i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
        char name[512];
        mz_zip_reader_get_filename(&zip, i, name, sizeof(name));
        names.insert(name);
        std::size_t size = 0;
        void* data = mz_zip_reader_extract_to_heap(&zip, i, &size, 0);
        if (data && size && *static_cast<char*>(data) == '<') {
            xml.emplace_back(name, std::string(static_cast<char*>(data), size));
        }
        mz_free(data);
    }
    mz_zip_reader_end(&zip);

    const std::string prefix = pack.resource + "/";
    for (const auto& n : names) {
        assert(n.rfind(prefix, 0) == 0);
        assert(n.find("alt/") == std::string::npos);
    }
    assert(names.count(prefix + "objects/object_link_boy/gLinkAdultSkel"));
    assert(names.count(prefix + "objects/object_link_child/gLinkChildSkel"));
    assert(names.count(prefix + "audio/samples/Adult Link - Attack 1_META"));
    assert(names.count(prefix + "audio/samples/Child Link - Attack 1_META"));

    // Every reference is either moved under the prefix (and exists) or points at something the pack does not have.
    int moved = 0, vanilla = 0;
    for (const auto& [name, text] : xml) {
        for (std::size_t at = text.find("=\""); at != std::string::npos; at = text.find("=\"", at + 2)) {
            const std::size_t end = text.find('"', at + 2);
            std::string value = text.substr(at + 2, end - at - 2);
            if (value.rfind("__OTR__", 0) == 0) value.erase(0, 7);
            if (value.rfind(prefix, 0) == 0) {
                assert(names.count(value));
                ++moved;
            } else if (value.find("objects/") != std::string::npos) {
                assert(!names.count(prefix + value));
                ++vanilla;
            }
        }
    }
    assert(moved > 500);
    std::printf("  %zu entries, %d references rewritten, %d left pointing at the game\n", names.size(), moved, vanilla);

    // The second run reuses the cache and gives the same name.
    const auto stamp = fs::last_write_time(pack.archivePath);
    const auto again = coop::BuildSkinPacks(gameDir, problems);
    assert(again.size() == 1 && again[0].resource == pack.resource);
    assert(fs::last_write_time(again[0].archivePath) == stamp);

    // A pack received from another player is accepted only when everything stays under its own prefix.
    {
        std::ifstream in(pack.archivePath, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const fs::path out = gameDir / L"received.o2r";
        const std::string fileName = pack.resource + coop::kSkinPackSuffix;
        assert(coop::SaveReceivedSkinPack(bytes, fileName, out) && fs::exists(out));
        assert(!coop::SaveReceivedSkinPack(bytes, std::string("other_00000000") + coop::kSkinPackSuffix, out));
        assert(!coop::SaveReceivedSkinPack(bytes, "audio.o2r", out));
        mz_zip_archive evil{};
        void* data = nullptr;
        std::size_t size = 0;
        assert(mz_zip_writer_init_heap(&evil, 0, 0));
        assert(mz_zip_writer_add_mem(&evil, "objects/gameplay_keep/x", "x", 1, MZ_DEFAULT_COMPRESSION));
        assert(mz_zip_writer_finalize_heap_archive(&evil, &data, &size));
        assert(!coop::SaveReceivedSkinPack(std::string(static_cast<char*>(data), size), fileName, out));
        mz_zip_writer_end(&evil);
        mz_free(data);
    }

    // Pack files left in mods are reported; a clean mods folder is not.
    assert(!coop::HasLoosePackFiles(gameDir));
    std::ofstream(gameDir / L"mods" / L"skins" / L"miku-adult-voice-konatizer.o2r") << "x";
    assert(coop::HasLoosePackFiles(gameDir));

    // The skin list shows one entry for both ages.
    auto& sm = coop::SkinManager::Instance();
    sm.Init(gameDir.wstring());
    assert(sm.Skins().size() == 2 && sm.Skins()[1].resource == pack.resource);
    assert(sm.Skins()[1].id == "pack:" + pack.name && sm.Warnings().size() == 1);

    // The 3D preview reads the merged archive, both ages (needs the game's oot.o2r).
    model_preview::Pose pose{};
    const fs::path client = testEnv / L"client1";
    if (model_preview::LoadStandingPose(client, pose)) {
        for (const bool adult : { true, false }) {
            const auto mesh = model_preview::LoadMesh(pack.archivePath, adult, pose, client);
            std::printf("  preview %s: %zu triangles, missing=%d textures=%d %s\n", adult ? "adult" : "child",
                        mesh.triangles.size(), static_cast<int>(mesh.missing),
                        static_cast<int>(mesh.missing_textures), mesh.error.c_str());
            assert(mesh.error.empty() && !mesh.triangles.empty() && mesh.missing == 0);
        }
    } else {
        std::printf("  [SKIP] preview (oot.o2r not available)\n");
    }

    fs::remove_all(gameDir);
    std::printf("[PASS] TestSkinPackFromZip\n");
}

void TestEnemyHarnessLizalfosSplit() {
    // 1 player -> vanilla fallback (-1)
    std::vector<coop::HarnessTargetPlayer> p1 = { { 1, { 0, 0, 0 }, true } };
    assert(coop::EnemyHarness::AssignLizalfosTarget(0, 2, p1) == -1);

    // 2 players -> Lizalfos 0 targets player 0, Lizalfos 1 targets player 1
    std::vector<coop::HarnessTargetPlayer> p2 = {
        { 1, { 0, 0, 0 }, true },
        { 2, { 100, 0, 0 }, false },
    };
    assert(coop::EnemyHarness::AssignLizalfosTarget(0, 2, p2) == 0);
    assert(coop::EnemyHarness::AssignLizalfosTarget(1, 2, p2) == 1);

    // 3 players -> distributes across players
    std::vector<coop::HarnessTargetPlayer> p3 = {
        { 1, { 0, 0, 0 }, true },
        { 2, { 100, 0, 0 }, false },
        { 3, { -100, 0, 0 }, false },
    };
    assert(coop::EnemyHarness::AssignLizalfosTarget(0, 2, p3) == 0);
    assert(coop::EnemyHarness::AssignLizalfosTarget(1, 2, p3) == 1);
    assert(coop::EnemyHarness::AssignLizalfosTarget(2, 3, p3) == 2);
    std::printf("[PASS] TestEnemyHarnessLizalfosSplit\n");
}

void TestEnemyHarnessBossSplit() {
    std::vector<coop::HarnessTargetPlayer> p2 = {
        { 1, { 0, 0, 0 }, true },
        { 2, { 100, 0, 0 }, false },
    };
    // Twinrova & Bongo Bongo split by partIndex immediately
    assert(coop::EnemyHarness::AssignBossTarget(0x00DC, 0, 0, p2) == 0);
    assert(coop::EnemyHarness::AssignBossTarget(0x00DC, 1, 0, p2) == 1);
    assert(coop::EnemyHarness::AssignBossTarget(0x00E9, 0, 0, p2) == 0);
    assert(coop::EnemyHarness::AssignBossTarget(0x00E9, 1, 0, p2) == 1);

    // Single-entity boss rotates aggro over time
    assert(coop::EnemyHarness::AssignBossTarget(0x0028, 0, 0, p2) == 0);
    assert(coop::EnemyHarness::AssignBossTarget(0x0028, 0, 180, p2) == 1);
    std::printf("[PASS] TestEnemyHarnessBossSplit\n");
}

void TestPartySettingsDefaults() {
    ZeldaOnline::PartySettings defaults{};
    assert(defaults.storyCoop == true);
    assert(defaults.shareItemsAndChests == true);
    assert(defaults.shareAmmoRupeesHp == false);
    const std::string code = ZeldaOnline::GenerateStoryCode();
    assert(code.size() == 8);
    std::printf("[PASS] TestPartySettingsDefaults\n");
}

void TestEmbeddedServerStartStop() {
    auto& srv = coop::EmbeddedServer::Instance();
    assert(!srv.IsRunning());
    assert(srv.Start(21055));
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    assert(srv.IsRunning());
    assert(srv.Port() == 21055);
    srv.Stop();
    assert(!srv.IsRunning());
    std::printf("[PASS] TestEmbeddedServerStartStop\n");
}

void TestRealO2RModelPreview() {
    const std::wstring gameDir = L"test_env\\client1";
    const std::string zeldaO2r = "test_env\\client1\\mods\\skins\\zelda.o2r";
    const std::string ootO2r = "test_env\\client1\\oot.o2r";
    if (!std::filesystem::exists(zeldaO2r) || !std::filesystem::exists(ootO2r)) {
        std::printf("[SKIP] TestRealO2RModelPreview (test_env files missing)\n");
        return;
    }

    model_preview::Pose pose{};
    assert(model_preview::LoadStandingPose(gameDir, pose));

    const model_preview::Mesh zeldaMesh = model_preview::LoadMesh(zeldaO2r, true, pose, gameDir);
    assert(zeldaMesh.error.empty());
    assert(!zeldaMesh.triangles.empty());
    const model_preview::Image zeldaImg = model_preview::Render(zeldaMesh, 128, model_preview::View{}, 0xFF302820u);
    assert(zeldaImg.rgba.size() == 128 * 128 * 4);

    const std::string noHatO2r = "test_env\\client1\\mods\\skins\\3DSLinkNoHat.o2r";
    assert(std::filesystem::exists(noHatO2r));
    const model_preview::Mesh noHatMesh = model_preview::LoadMesh(noHatO2r, true, pose, gameDir);
    assert(noHatMesh.error.empty());
    assert(!noHatMesh.triangles.empty());
    const model_preview::Image noHatImg = model_preview::Render(noHatMesh, 260, model_preview::View{}, 0xFF302820u);
    assert(noHatImg.rgba.size() == 260 * 260 * 4);

    std::printf("[PASS] TestRealO2RModelPreview: zelda=%zu tris, 3DSLinkNoHat=%zu tris\n",
                zeldaMesh.triangles.size(), noHatMesh.triangles.size());
}

void TestOOTServerAuthAndSkinTransfer() {
    using namespace ZeldaOnline;
    auto& srv = coop::EmbeddedServer::Instance();
    assert(srv.Start(21059));
    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    auto connectTcp = []() {
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        assert(s != INVALID_SOCKET);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(21059);
        assert(connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0);
        return s;
    };

    auto sendPkt = [](SOCKET s, const ByteStream& payload) {
        assert(payload.Length() <= 0xFFFFu);
        PackedUInt2 len(static_cast<unsigned int>(payload.Length()));
        ByteStream framed;
        framed << len << payload;
        const char* p = framed.Text();
        int left = static_cast<int>(framed.Length());
        while (left > 0) {
            int n = send(s, p, left, 0);
            assert(n > 0);
            p += n;
            left -= n;
        }
    };

    auto recvPkt = [](SOCKET s, ByteStream& acc, ByteStream& out) -> bool {
        for (int tries = 0; tries < 100; ++tries) {
            if (acc.BytesLeft() >= 2) {
                PackedUInt2 lenField;
                memcpy(&lenField, acc.Text() + acc.TellRead(), 2);
                const unsigned int plen = lenField.value();
                if (acc.BytesLeft() >= 2 + plen) {
                    acc.SeekRead(2, ByteStream::ORIGIN_CUR);
                    out = acc.Read(plen);
                    return true;
                }
            }
            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(s, &rfds);
            timeval tv{ 0, 20000 };
            if (select(0, &rfds, nullptr, nullptr, &tv) > 0) {
                char buf[65536];
                int n = recv(s, buf, sizeof(buf), 0);
                if (n <= 0) {
                    return false;
                }
                acc.Write(buf, static_cast<unsigned int>(n));
            }
        }
        return false;
    };

    auto recvMatching = [&](SOCKET s, ByteStream& acc, int wantedId) -> ByteStream {
        ByteStream pkt;
        for (int i = 0; i < 40; ++i) {
            assert(recvPkt(s, acc, pkt));
            auto id = pkt.Read<PackedUInt1>().value();
            if (static_cast<int>(id) == wantedId) {
                return pkt;
            }
        }
        assert(false && "Timed out waiting for OOTServer packet");
        return {};
    };

    SOCKET c1 = connectTcp();
    SOCKET c2 = connectTcp();
    ByteStream acc1, acc2;

    auto sendAuth = [&](SOCKET s, uint64_t guid) {
        ByteStream auth = newPacket(CLIENT_PACKET_AUTH);
        auth << std::string("BETA000003");
        auth << PackedUInt1(0u);
        auth << PackedUInt8(guid);
        sendPkt(s, auth);
    };
    sendAuth(c1, 0x1111222233334444ULL);
    sendAuth(c2, 0x5555666677778888ULL);

    ByteStream r1 = recvMatching(c1, acc1, SERVER_PACKET_AUTH_RESPONSE);
    ByteStream r2 = recvMatching(c2, acc2, SERVER_PACKET_AUTH_RESPONSE);
    const uint16_t id1 = static_cast<uint16_t>(r1.Read<PackedUInt2>().value());
    const uint16_t id2 = static_cast<uint16_t>(r2.Read<PackedUInt2>().value());
    assert(id1 != id2);
    for (int i = 0; i < 20 && srv.PlayerCount() != 2; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(srv.PlayerCount() == 2);

    // Client 2 requests Zelda.o2r from peers
    {
        std::string skinName = "Zelda";
        std::string fileName = "zelda.o2r";
        ByteStream req = newPacket(CLIENT_PACKET_SKIN_REQUEST);
        req << PackedUInt1(static_cast<unsigned int>(skinName.size())) << skinName;
        req << PackedUInt1(static_cast<unsigned int>(fileName.size())) << fileName;
        sendPkt(c2, req);
    }

    ByteStream reqPkt = recvMatching(c1, acc1, SERVER_PACKET_SKIN_REQUEST);
    const uint16_t requester = static_cast<uint16_t>(reqPkt.Read<PackedUInt2>().value());
    assert(requester == id2);
    const unsigned int reqSkinLen = reqPkt.Read<PackedUInt1>().value();
    const std::string reqSkin = reqPkt.ReadString(reqSkinLen);
    const unsigned int reqFileLen = reqPkt.Read<PackedUInt1>().value();
    const std::string reqFile = reqPkt.ReadString(reqFileLen);
    assert(reqSkin == "Zelda" && reqFile == "zelda.o2r");

    // Load real zelda.o2r if available
    std::string sourceBytes;
    const std::string zeldaPath = "test_env\\client1\\mods\\skins\\zelda.o2r";
    if (std::filesystem::exists(zeldaPath)) {
        std::ifstream f(zeldaPath, std::ios::binary);
        sourceBytes.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    } else {
        sourceBytes.assign(96 * 1024, 'Z');
    }
    assert(!sourceBytes.empty());

    std::string received(sourceBytes.size(), '\0');
    bool recvOk = true;
    std::thread recvThread([&]() {
        std::size_t got = 0;
        while (got < sourceBytes.size()) {
            ByteStream pkt;
            if (!recvPkt(c2, acc2, pkt)) {
                recvOk = false;
                return;
            }
            const int pktId = static_cast<int>(pkt.Read<PackedUInt1>().value());
            if (pktId != SERVER_PACKET_SKIN_CHUNK) {
                continue;
            }
            const uint16_t sender = static_cast<uint16_t>(pkt.Read<PackedUInt2>().value());
            if (sender != id1) {
                recvOk = false;
                return;
            }
            const auto sLen = pkt.Read<PackedUInt1>().value();
            pkt.ReadString(sLen);
            const auto fLen = pkt.Read<PackedUInt1>().value();
            pkt.ReadString(fLen);
            const uint32_t totalSize = static_cast<uint32_t>(pkt.Read<PackedUInt4>().value());
            const uint32_t offset = static_cast<uint32_t>(pkt.Read<PackedUInt4>().value());
            const uint16_t chunkLen = static_cast<uint16_t>(pkt.Read<PackedUInt2>().value());
            if (totalSize != sourceBytes.size() || offset + chunkLen > received.size()) {
                recvOk = false;
                return;
            }
            std::string bytes = pkt.ReadString(chunkLen);
            memcpy(received.data() + offset, bytes.data(), chunkLen);
            got += chunkLen;
        }
    });

    constexpr std::size_t kChunkSize = 32768;
    for (std::size_t off = 0; off < sourceBytes.size(); off += kChunkSize) {
        const std::size_t len = (std::min)(kChunkSize, sourceBytes.size() - off);
        ByteStream chk = newPacket(CLIENT_PACKET_SKIN_CHUNK);
        chk << PackedUInt2(requester);
        chk << PackedUInt1(static_cast<unsigned int>(reqSkin.size())) << reqSkin;
        chk << PackedUInt1(static_cast<unsigned int>(reqFile.size())) << reqFile;
        chk << PackedUInt4(static_cast<unsigned int>(sourceBytes.size()));
        chk << PackedUInt4(static_cast<unsigned int>(off));
        chk << PackedUInt2(static_cast<unsigned int>(len));
        chk << sourceBytes.substr(off, len);
        sendPkt(c1, chk);
    }

    recvThread.join();
    assert(recvOk && received == sourceBytes);

    // Dark Link duel: a win is relayed to the other player, whatever scene each one is in.
    sendPkt(c1, newPacket(CLIENT_PACKET_DARKLINK_WON));
    ByteStream won = recvMatching(c2, acc2, SERVER_PACKET_DARKLINK_WON);
    assert(won.BytesLeft() >= 2 && won.Read<PackedUInt2>().value() == 1);
    std::printf("[PASS] DarkLinkWon relay\n");

    closesocket(c1);
    closesocket(c2);
    srv.Stop();
    std::printf("[PASS] TestOOTServerAuthAndSkinTransfer (%zu bytes verified)\n", sourceBytes.size());
}

} // namespace

// The mod writes the steam_api64.dll it carries into a game folder that has none, and leaves an existing one alone.
static void TestSteamApiDllProvided() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("coop_steam_" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(dir);
    const fs::path dll = dir / "steam_api64.dll";
    const bool made = coop::ProvideSteamApiDll(dll);
    bool good = made && fs::file_size(dll) > 100000;
    if (good) {
        const HMODULE m = LoadLibraryW(dll.c_str());
        good = m && GetProcAddress(m, "SteamAPI_InitFlat");
        if (m) FreeLibrary(m);
    }
    std::ofstream(dir / "mine.dll") << "x";
    good = good && coop::ProvideSteamApiDll(dir / "mine.dll") && fs::file_size(dir / "mine.dll") == 1;
    size_t files = 0;
    for ([[maybe_unused]] const auto& e : fs::directory_iterator(dir)) ++files;
    good = good && files == 2; // no temporary left behind
    fs::remove_all(dir);
    if (!good) {
        printf("[FAIL] TestSteamApiDllProvided\n");
        exit(1);
    }
    printf("[PASS] TestSteamApiDllProvided\n");
}

int main() {
    TestSteamApiDllProvided();
    // COOP_TEST_SERVE=1: only run a room server, for hands-on testing with two game clients (OOT_SERVER=...).
    if (std::getenv("COOP_TEST_SERVE") != nullptr) {
        coop::EmbeddedServer::Instance().Start(21050);
        std::this_thread::sleep_for(std::chrono::hours(1));
        return 0;
    }

    setvbuf(stdout, nullptr, _IONBF, 0);
    TestSkinScanner();
    TestSkinPackFromZip();
    TestRealO2RModelPreview();
    TestEnemyHarnessLizalfosSplit();
    TestEnemyHarnessBossSplit();
    TestPartySettingsDefaults();
    TestEmbeddedServerStartStop();
    TestOOTServerAuthAndSkinTransfer();
    std::printf("ALL COOP TESTS PASSED!\n");
    return 0;
}
