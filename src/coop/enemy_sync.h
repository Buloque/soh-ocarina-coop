#pragma once

#include "coop/coop_client.h"

#include <cstdint>

namespace coop {

class EnemySync {
  public:
    static bool InstallHook();
    static void SetEnabled(bool enabled);
    static bool IsEnabled();
    static int TrackedEnemyCount();

    // Deterministic key for an enemy/boss actor based on id, room, and spawn home position.
    static std::uint32_t ComputeActorKey(std::int16_t actorId, std::int8_t room, float homeX, float homeY, float homeZ);
};

} // namespace coop
