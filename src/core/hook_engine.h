#pragma once

#include <cstddef>
#include <cstdint>

namespace coop {

struct HookSpec {
    const char* name;
    std::uint32_t rva;
    const std::uint8_t* prologue;
    std::size_t prologueLen;
};

class HookEngine {
  public:
    static bool Init(std::uintptr_t imageBase, std::uint32_t imageSize);
    static void Shutdown();

    // Installs a 5-byte relative jump at `spec.rva` -> `detour` (via near stub) and returns
    // a callable trampoline in `outOriginal` that chains to any prior hook or original prologue.
    static bool Install(const HookSpec& spec, const void* detour, void** outOriginal);

    template <typename Fn>
    static bool InstallTyped(const HookSpec& spec, Fn detour, Fn* outOriginal) {
        return Install(spec, reinterpret_cast<const void*>(detour), reinterpret_cast<void**>(outOriginal));
    }

    static std::uintptr_t ImageBase();
};

} // namespace coop
