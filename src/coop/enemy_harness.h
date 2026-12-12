#pragma once

#include <cstdint>
#include <vector>

namespace coop {

namespace game {
struct CoopActorContext;
}

struct HarnessTargetPlayer {
    std::uint32_t networkId = 0;
    float pos[3] = { 0.0f, 0.0f, 0.0f };
    bool isLocal = false;
};

class EnemyHarness {
  public:
    static bool InstallHooks();
    static void UpdateDummyPositions(game::CoopActorContext* actorCtx);

    static void SetLizalfosSplitEnabled(bool enabled);
    static void SetBossSplitEnabled(bool enabled);
    static bool IsLizalfosSplitEnabled();
    static bool IsBossSplitEnabled();

    // Pure target-assignment helpers (unit-testable without running soh.exe).
    // Returns index into `players` for `enemyIndex` among `enemyCount`, or -1 for vanilla fallback.
    static int AssignLizalfosTarget(std::size_t enemyIndex, std::size_t enemyCount,
                                    const std::vector<HarnessTargetPlayer>& players);

    // For dungeon bosses: splits multi-part bosses (Twinrova Koume/Kotake, Bongo Bongo hands)
    // and cycles/distributes single-entity bosses across players by tick/partIndex.
    static int AssignBossTarget(std::int16_t bossActorId, std::size_t partIndex, std::uint32_t frameTick,
                                const std::vector<HarnessTargetPlayer>& players);
};

} // namespace coop
