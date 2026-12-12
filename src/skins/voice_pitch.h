#pragma once

#include <cstdint>

namespace coop {

class VoicePitch {
  public:
    static bool InstallHook();
    static void SetEnabled(bool enabled);
    static void SetPitchPercent(int percent);
    static bool IsEnabled();
    static int PitchPercent();
    static float Multiplier();
};

} // namespace coop
