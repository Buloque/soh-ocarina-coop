#include "skins/voice_pitch.h"
#include "core/hook_engine.h"
#include "core/logger.h"
#include "generated/soh932_symbols.h"

#include <algorithm>
#include <atomic>

namespace coop {
namespace {

using AudioPlaySfxGeneralFn = void (*)(std::uint16_t sfxId, void* pos, std::uint8_t token,
                                       float* freqScale, float* vol, std::int8_t* reverbAdd);
using CVarSetFloatFn = void (*)(const char* name, float value);

AudioPlaySfxGeneralFn g_origPlaySfx = nullptr;
CVarSetFloatFn g_cvarSetFloat = nullptr;
std::atomic<bool> g_enabled{ true };
std::atomic<int> g_percent{ 100 };

// Persistent ring buffer because Audio_PlaySfxGeneral stores `freqScale` by pointer into sSoundRequests[].
float g_freqRing[64]{};
std::atomic<std::uint32_t> g_ringIndex{ 0 };

void ApplyPitchToGame() {
    if (g_cvarSetFloat) {
        const float mult = g_enabled.load() ? (static_cast<float>(g_percent.load()) / 100.0f) : 1.0f;
        g_cvarSetFloat("gAudioEditor.LinkVoiceFreqMultiplier", mult);
    }
}

void Detour_AudioPlaySfxGeneral(std::uint16_t sfxId, void* pos, std::uint8_t token,
                                float* freqScale, float* vol, std::int8_t* reverbAdd) {
    if (g_enabled.load() && g_percent.load() != 100 && (sfxId & 0xFF00u) == 0x6800u) {
        const std::uint32_t slot = g_ringIndex.fetch_add(1) & 63u;
        g_freqRing[slot] = static_cast<float>(g_percent.load()) / 100.0f;
        freqScale = &g_freqRing[slot];
    }
    if (g_origPlaySfx) {
        g_origPlaySfx(sfxId, pos, token, freqScale, vol, reverbAdd);
    }
}

} // namespace

bool VoicePitch::InstallHook() {
    if (soh932::k_CVarSetFloat.rva != 0 && HookEngine::ImageBase() != 0) {
        g_cvarSetFloat = reinterpret_cast<CVarSetFloatFn>(HookEngine::ImageBase() + soh932::k_CVarSetFloat.rva);
    }
    const HookSpec spec{
        "Audio_PlaySfxGeneral",
        soh932::k_Audio_PlaySfxGeneral.rva,
        soh932::k_Audio_PlaySfxGeneral.prologue,
        sizeof(soh932::k_Audio_PlaySfxGeneral.prologue)
    };
    const bool ok = HookEngine::InstallTyped(spec, &Detour_AudioPlaySfxGeneral, &g_origPlaySfx);
    if (!ok) {
        Logger::Warn("VoicePitch hook could not be installed.");
    }
    return ok;
}

void VoicePitch::SetEnabled(bool enabled) {
    g_enabled = enabled;
    ApplyPitchToGame();
}

void VoicePitch::SetPitchPercent(int percent) {
    g_percent = std::clamp(percent, 50, 200);
    ApplyPitchToGame();
}

bool VoicePitch::IsEnabled() { return g_enabled.load(); }
int VoicePitch::PitchPercent() { return g_percent.load(); }
float VoicePitch::Multiplier() { return g_enabled.load() ? (g_percent.load() / 100.0f) : 1.0f; }

} // namespace coop
