#include "coop/enemy_sync.h"
#include "coop/anchor_bridge.h"
#include "coop/enemy_harness.h"
#include "coop/game_types.h"
#include "core/hook_engine.h"
#include "core/logger.h"
#include "generated/soh932_symbols.h"

#include <atomic>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace coop {
namespace {

using ActorUpdateAllFn = void (*)(void* play, game::CoopActorContext* actorCtx);

ActorUpdateAllFn g_origActorUpdateAll = nullptr;
std::atomic<bool> g_enabled{ true };
std::atomic<int> g_trackedCount{ 0 };

std::mutex g_syncMutex;
std::unordered_map<std::uint32_t, EnemySyncPacket> g_remoteSnapshots;
std::unordered_map<std::uint32_t, std::uint8_t> g_pendingDamage;
std::unordered_map<std::uint32_t, std::uint8_t> g_lastObservedHealth;

void OnRemoteSync(const EnemySyncPacket& pkt) {
    std::lock_guard<std::mutex> lock(g_syncMutex);
    g_remoteSnapshots[pkt.actorKey] = pkt;
}

void OnRemoteDamage(std::uint32_t key, std::uint8_t dmg) {
    std::lock_guard<std::mutex> lock(g_syncMutex);
    g_pendingDamage[key] += dmg;
}

void ProcessCategory(game::CoopActorContext* actorCtx, std::uint8_t cat, bool isAuthority) {
    for (game::CoopActor* a = actorCtx->actorLists[cat].head; a != nullptr; a = a->next) {
        if (!a->update) continue;
        const std::uint32_t key = EnemySync::ComputeActorKey(a->id, a->room, a->home.pos.x, a->home.pos.y, a->home.pos.z);
        g_trackedCount.fetch_add(1);

        if (isAuthority) {
            {
                std::lock_guard<std::mutex> lock(g_syncMutex);
                auto dmgIt = g_pendingDamage.find(key);
                if (dmgIt != g_pendingDamage.end() && dmgIt->second > 0) {
                    if (a->colChkInfo.health > dmgIt->second) {
                        a->colChkInfo.health -= dmgIt->second;
                    } else {
                        a->colChkInfo.health = 0;
                    }
                    a->colorFilterParams = 0x4000; // red hit flash
                    a->colorFilterTimer = 8;
                    g_pendingDamage.erase(dmgIt);
                }
            }

            EnemySyncPacket pkt{};
            pkt.actorKey = key;
            pkt.actorId = a->id;
            pkt.room = a->room;
            pkt.pos[0] = a->world.pos.x;
            pkt.pos[1] = a->world.pos.y;
            pkt.pos[2] = a->world.pos.z;
            pkt.rotY = a->world.rot.y;
            pkt.health = a->colChkInfo.health;
            pkt.freezeTimer = a->freezeTimer;
            pkt.alive = a->colChkInfo.health > 0;
            CoopClient::Instance().BroadcastEnemyState(pkt);
        } else {
            // Detect local hits on puppet and forward damage to authority.
            std::uint8_t prevHp = a->colChkInfo.health;
            {
                std::lock_guard<std::mutex> lock(g_syncMutex);
                auto hpIt = g_lastObservedHealth.find(key);
                if (hpIt != g_lastObservedHealth.end()) {
                    prevHp = hpIt->second;
                }
                if (a->colChkInfo.health < prevHp) {
                    CoopClient::Instance().SendEnemyDamage(key, prevHp - a->colChkInfo.health);
                }
                auto snapIt = g_remoteSnapshots.find(key);
                if (snapIt != g_remoteSnapshots.end()) {
                    const auto& snap = snapIt->second;
                    a->world.pos.x += (snap.pos[0] - a->world.pos.x) * 0.45f;
                    a->world.pos.y += (snap.pos[1] - a->world.pos.y) * 0.45f;
                    a->world.pos.z += (snap.pos[2] - a->world.pos.z) * 0.45f;
                    a->world.rot.y = snap.rotY;
                    a->shape.rot.y = snap.rotY;
                    a->colChkInfo.health = snap.health;
                    a->freezeTimer = snap.freezeTimer;
                }
                g_lastObservedHealth[key] = a->colChkInfo.health;
            }
        }
    }
}

void Detour_Actor_UpdateAll(void* play, game::CoopActorContext* actorCtx) {
    g_origActorUpdateAll(play, actorCtx);

    AnchorBridge::TickDiagnostics(actorCtx);
    EnemyHarness::UpdateDummyPositions(actorCtx);

    if (!g_enabled.load() || !actorCtx || !CoopClient::Instance().IsConnected()) {
        g_trackedCount = 0;
        return;
    }

    g_trackedCount = 0;
    const bool isAuth = CoopClient::Instance().IsRoomAuthority(0, 0);
    ProcessCategory(actorCtx, game::kActorCatEnemy, isAuth);
    ProcessCategory(actorCtx, game::kActorCatBoss, isAuth);
}

} // namespace

std::uint32_t EnemySync::ComputeActorKey(std::int16_t actorId, std::int8_t room, float homeX, float homeY, float homeZ) {
    std::uint32_t h = 2166136261u;
    auto mix = [&](std::uint32_t v) {
        h ^= v;
        h *= 16777619u;
    };
    mix(static_cast<std::uint16_t>(actorId));
    mix(static_cast<std::uint8_t>(room));
    mix(static_cast<std::uint32_t>(static_cast<std::int32_t>(std::round(homeX))));
    mix(static_cast<std::uint32_t>(static_cast<std::int32_t>(std::round(homeY))));
    mix(static_cast<std::uint32_t>(static_cast<std::int32_t>(std::round(homeZ))));
    return h;
}

bool EnemySync::InstallHook() {
    CoopClient::Instance().SetEnemySyncHandler(&OnRemoteSync, &OnRemoteDamage);
    const HookSpec spec{
        "Actor_UpdateAll",
        soh932::k_Actor_UpdateAll.rva,
        soh932::k_Actor_UpdateAll.prologue,
        sizeof(soh932::k_Actor_UpdateAll.prologue)
    };
    const bool ok = HookEngine::InstallTyped(spec, &Detour_Actor_UpdateAll, &g_origActorUpdateAll);
    if (ok) {
        Logger::Info("EnemySync (Perfect-Sync) hook installed on Actor_UpdateAll.");
    }
    return ok;
}

void EnemySync::SetEnabled(bool enabled) { g_enabled = enabled; }
bool EnemySync::IsEnabled() { return g_enabled.load(); }
int EnemySync::TrackedEnemyCount() { return g_trackedCount.load(); }

} // namespace coop
