#include "coop/enemy_harness.h"
#include "coop/coop_bridge.h"
#include "coop/game_types.h"
#include "core/hook_engine.h"
#include "core/logger.h"
#include "generated/soh932_symbols.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace coop {
namespace {

using ActorUpdateFn = void (*)(game::CoopActor* actor, void* play);

ActorUpdateFn g_origEnZfUpdate = nullptr;
ActorUpdateFn g_origBossGomaUpdate = nullptr;
ActorUpdateFn g_origBossDodongoUpdate = nullptr;
ActorUpdateFn g_origBossVaUpdate = nullptr;
ActorUpdateFn g_origBossFdUpdate = nullptr;
ActorUpdateFn g_origBossTwUpdate = nullptr;
ActorUpdateFn g_origBossGanonUpdate = nullptr;
ActorUpdateFn g_origBossGanon2Update = nullptr;

std::atomic<bool> g_lizalfosSplit{ true };
std::atomic<bool> g_bossSplit{ true };
std::atomic<std::uint32_t> g_bossTick{ 0 };
std::mutex g_dummyMutex;
std::vector<HarnessTargetPlayer> g_dummyPlayers;

std::vector<HarnessTargetPlayer> BuildRoomPlayers(const game::CoopActor* refActor) {
    std::vector<HarnessTargetPlayer> players;
    HarnessTargetPlayer local{};
    local.networkId = CoopBridge::Instance().MyNetworkId();
    local.isLocal = true;
    const float yawRad = static_cast<float>(refActor->yawTowardsPlayer) * (3.14159265f / 32768.0f);
    local.pos[0] = refActor->world.pos.x + std::sin(yawRad) * refActor->xzDistToPlayer;
    local.pos[1] = refActor->world.pos.y - refActor->yDistToPlayer;
    local.pos[2] = refActor->world.pos.z + std::cos(yawRad) * refActor->xzDistToPlayer;
    players.push_back(local);

    {
        std::lock_guard<std::mutex> lock(g_dummyMutex);
        for (const auto& dp : g_dummyPlayers) {
            players.push_back(dp);
        }
    }

    if (players.size() == 1) {
        const auto snap = CoopBridge::Instance().GetSnapshot();
        for (int i = 0; i < snap.playerCount; ++i) {
            const auto& rp = snap.players[i];
            if (rp.networkId == local.networkId) continue;
            if (rp.roomIndex == static_cast<std::uint8_t>(refActor->room)) {
                HarnessTargetPlayer p{};
                p.networkId = rp.networkId;
                p.pos[0] = local.pos[0];
                p.pos[1] = local.pos[1];
                p.pos[2] = local.pos[2];
                p.isLocal = false;
                players.push_back(p);
            }
        }
    }

    std::sort(players.begin(), players.end(),
              [](const HarnessTargetPlayer& a, const HarnessTargetPlayer& b) { return a.networkId < b.networkId; });
    return players;
}

struct SavedTargetVec {
    std::int16_t yawTowardsPlayer;
    float xyzDistToPlayerSq;
    float xzDistToPlayer;
    float yDistToPlayer;
};

void ApplyTempTarget(game::CoopActor* actor, const HarnessTargetPlayer& target, SavedTargetVec& saved) {
    saved.yawTowardsPlayer = actor->yawTowardsPlayer;
    saved.xyzDistToPlayerSq = actor->xyzDistToPlayerSq;
    saved.xzDistToPlayer = actor->xzDistToPlayer;
    saved.yDistToPlayer = actor->yDistToPlayer;

    const float dx = target.pos[0] - actor->world.pos.x;
    const float dy = target.pos[1] - actor->world.pos.y;
    const float dz = target.pos[2] - actor->world.pos.z;
    actor->xzDistToPlayer = std::sqrt(dx * dx + dz * dz);
    actor->yDistToPlayer = -dy;
    actor->xyzDistToPlayerSq = dx * dx + dy * dy + dz * dz;
    actor->yawTowardsPlayer = static_cast<std::int16_t>(std::atan2(dx, dz) * (32768.0f / 3.14159265f));
}

void RestoreTarget(game::CoopActor* actor, const SavedTargetVec& saved) {
    actor->yawTowardsPlayer = saved.yawTowardsPlayer;
    actor->xyzDistToPlayerSq = saved.xyzDistToPlayerSq;
    actor->xzDistToPlayer = saved.xzDistToPlayer;
    actor->yDistToPlayer = saved.yDistToPlayer;
}

void Detour_EnZf_Update(game::CoopActor* zf, void* play) {
    if (!g_lizalfosSplit.load() || !zf || CoopBridge::Instance().IsConnected()) {
        g_origEnZfUpdate(zf, play);
        return;
    }

    const auto players = BuildRoomPlayers(zf);
    if (players.size() < 2) {
        g_origEnZfUpdate(zf, play);
        return;
    }

    // Determine deterministic index of this Lizalfos among active Lizalfos in the room.
    std::vector<game::CoopActor*> zfList;
    zfList.push_back(zf);
    for (game::CoopActor* cur = zf->prev; cur; cur = cur->prev) {
        if (cur->id == game::kActorIdEnZf) zfList.push_back(cur);
    }
    for (game::CoopActor* cur = zf->next; cur; cur = cur->next) {
        if (cur->id == game::kActorIdEnZf) zfList.push_back(cur);
    }
    std::sort(zfList.begin(), zfList.end());
    const auto it = std::find(zfList.begin(), zfList.end(), zf);
    const std::size_t idx = it != zfList.end() ? static_cast<std::size_t>(it - zfList.begin()) : 0;

    const int targetIdx = EnemyHarness::AssignLizalfosTarget(idx, zfList.size(), players);
    if (targetIdx >= 0 && targetIdx < static_cast<int>(players.size()) && !players[targetIdx].isLocal) {
        SavedTargetVec saved{};
        ApplyTempTarget(zf, players[targetIdx], saved);
        g_origEnZfUpdate(zf, play);
        RestoreTarget(zf, saved);
        return;
    }

    g_origEnZfUpdate(zf, play);
}

void RunBossWithHarness(game::CoopActor* boss, void* play, ActorUpdateFn origFn) {
    if (!g_bossSplit.load() || !boss || CoopBridge::Instance().IsConnected()) {
        origFn(boss, play);
        return;
    }
    const auto players = BuildRoomPlayers(boss);
    if (players.size() < 2) {
        origFn(boss, play);
        return;
    }

    const std::uint32_t tick = g_bossTick.fetch_add(1);
    const std::size_t partIdx = static_cast<std::size_t>(boss->params & 0xFF);
    const int targetIdx = EnemyHarness::AssignBossTarget(boss->id, partIdx, tick, players);
    if (targetIdx >= 0 && targetIdx < static_cast<int>(players.size()) && !players[targetIdx].isLocal) {
        SavedTargetVec saved{};
        ApplyTempTarget(boss, players[targetIdx], saved);
        origFn(boss, play);
        RestoreTarget(boss, saved);
        return;
    }
    origFn(boss, play);
}

void Detour_BossGoma(game::CoopActor* a, void* p) { RunBossWithHarness(a, p, g_origBossGomaUpdate); }
void Detour_BossDodongo(game::CoopActor* a, void* p) { RunBossWithHarness(a, p, g_origBossDodongoUpdate); }
void Detour_BossVa(game::CoopActor* a, void* p) { RunBossWithHarness(a, p, g_origBossVaUpdate); }
void Detour_BossFd(game::CoopActor* a, void* p) { RunBossWithHarness(a, p, g_origBossFdUpdate); }
void Detour_BossTw(game::CoopActor* a, void* p) { RunBossWithHarness(a, p, g_origBossTwUpdate); }
void Detour_BossGanon(game::CoopActor* a, void* p) { RunBossWithHarness(a, p, g_origBossGanonUpdate); }
void Detour_BossGanon2(game::CoopActor* a, void* p) { RunBossWithHarness(a, p, g_origBossGanon2Update); }

} // namespace

int EnemyHarness::AssignLizalfosTarget(std::size_t enemyIndex, std::size_t enemyCount,
                                       const std::vector<HarnessTargetPlayer>& players) {
    if (players.size() < 2 || enemyCount == 0) {
        return -1; // vanilla 1-player behavior
    }
    return static_cast<int>(enemyIndex % players.size());
}

int EnemyHarness::AssignBossTarget(std::int16_t bossActorId, std::size_t partIndex, std::uint32_t frameTick,
                                   const std::vector<HarnessTargetPlayer>& players) {
    if (players.size() < 2) {
        return -1;
    }
    // Multi-entity / multi-hand bosses split by partIndex immediately.
    if (bossActorId == game::kActorIdBossTw || bossActorId == game::kActorIdBossSst) {
        return static_cast<int>(partIndex % players.size());
    }
    // Single-entity bosses rotate aggro every 180 update ticks (~9 seconds at 20fps).
    const std::size_t phase = static_cast<std::size_t>((frameTick / 180u) % players.size());
    return static_cast<int>(phase);
}

bool EnemyHarness::InstallHooks() {
    bool ok = true;
    auto installOne = [&](const char* name, const auto& sym, ActorUpdateFn detour, ActorUpdateFn* orig) {
        if (sym.rva == 0) return false;
        const HookSpec spec{ name, sym.rva, sym.prologue, sizeof(sym.prologue) };
        return HookEngine::InstallTyped(spec, detour, orig);
    };

    ok &= installOne("EnZf_Update", soh932::k_EnZf_Update, &Detour_EnZf_Update, &g_origEnZfUpdate);
    installOne("BossGoma_Update", soh932::k_BossGoma_Update, &Detour_BossGoma, &g_origBossGomaUpdate);
    installOne("BossDodongo_Update", soh932::k_BossDodongo_Update, &Detour_BossDodongo, &g_origBossDodongoUpdate);
    installOne("BossVa_Update", soh932::k_BossVa_Update, &Detour_BossVa, &g_origBossVaUpdate);
    installOne("BossFd_Update", soh932::k_BossFd_Update, &Detour_BossFd, &g_origBossFdUpdate);
    installOne("BossTw_Update", soh932::k_BossTw_Update, &Detour_BossTw, &g_origBossTwUpdate);
    installOne("BossGanon_Update", soh932::k_BossGanon_Update, &Detour_BossGanon, &g_origBossGanonUpdate);
    installOne("BossGanon2_Update", soh932::k_BossGanon2_Update, &Detour_BossGanon2, &g_origBossGanon2Update);

    if (ok) {
        Logger::Info("EnemyHarness hooks installed (Lizalfos split + Dungeon Bosses).");
    }
    return ok;
}

void EnemyHarness::UpdateDummyPositions(game::CoopActorContext* actorCtx) {
    std::vector<HarnessTargetPlayer> list;
    std::uint32_t idx = 10000;
    for (const auto& rp : CoopBridge::Instance().RemotePuppetsInWorld(actorCtx)) {
        HarnessTargetPlayer p{};
        p.networkId = idx++;
        p.pos[0] = rp.x;
        p.pos[1] = rp.y;
        p.pos[2] = rp.z;
        p.isLocal = false;
        list.push_back(p);
    }
    std::lock_guard<std::mutex> lock(g_dummyMutex);
    g_dummyPlayers = std::move(list);
}

void EnemyHarness::SetLizalfosSplitEnabled(bool enabled) { g_lizalfosSplit = enabled; }
void EnemyHarness::SetBossSplitEnabled(bool enabled) { g_bossSplit = enabled; }
bool EnemyHarness::IsLizalfosSplitEnabled() { return g_lizalfosSplit.load(); }
bool EnemyHarness::IsBossSplitEnabled() { return g_bossSplit.load(); }

} // namespace coop
