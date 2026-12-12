#include "core/hook_engine.h"
#include "core/logger.h"

#include <windows.h>

#include <cstring>
#include <vector>

namespace coop {
namespace {

struct InstalledHook {
    std::uint8_t* target = nullptr;
    std::uint8_t originalBytes[16]{};
    std::size_t patchLen = 0;
};

std::uintptr_t g_imageBase = 0;
std::uint32_t g_imageSize = 0;
std::uint8_t* g_cave = nullptr;
std::size_t g_caveUsed = 0;
constexpr std::size_t kCaveCapacity = 64 * 1024;
std::vector<InstalledHook> g_installed;

void WriteAbsoluteJump(std::uint8_t* dst, const void* target) {
    const std::uint8_t jmp[6] = { 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 };
    std::memcpy(dst, jmp, 6);
    std::memcpy(dst + 6, &target, sizeof(target));
}

// Compute minimum whole-instruction length >= 5 bytes for common x64 prologues, or use a safe fixed prefix
// when the caller provides a known-safe length >= 5.
std::size_t SafePatchLength(const std::uint8_t* code, std::size_t maxLen) {
    // Decode common x64 prologue instructions until >= 5 bytes.
    std::size_t off = 0;
    while (off < 5 && off < maxLen) {
        std::uint8_t b = code[off];
        // REX prefix
        std::size_t rex = 0;
        if ((b & 0xF0) == 0x40) {
            rex = 1;
            if (off + 1 >= maxLen) break;
            b = code[off + 1];
        }
        if (b >= 0x50 && b <= 0x57) {
            // push r64
            off += rex + 1;
        } else if (b == 0x89 || b == 0x8B) {
            // mov r/m, r or mov r, r/m with ModRM (+ optional SIB/disp8/disp32)
            if (off + rex + 1 >= maxLen) break;
            std::uint8_t modrm = code[off + rex + 1];
            std::uint8_t mod = (modrm >> 6) & 3;
            std::uint8_t rm = modrm & 7;
            std::size_t insn = rex + 2;
            if (mod != 3 && rm == 4) insn += 1; // SIB
            if (mod == 1) insn += 1;
            else if (mod == 2) insn += 4;
            else if (mod == 0 && rm == 5) insn += 4;
            off += insn;
        } else if (b == 0x83 || b == 0x81) {
            // sub/add rsp, imm8/imm32
            if (off + rex + 1 >= maxLen) break;
            std::uint8_t modrm = code[off + rex + 1];
            std::uint8_t mod = (modrm >> 6) & 3;
            std::uint8_t rm = modrm & 7;
            std::size_t insn = rex + 2;
            if (mod != 3 && rm == 4) insn += 1;
            if (mod == 1) insn += 1;
            else if (mod == 2) insn += 4;
            insn += (b == 0x83) ? 1 : 4;
            off += insn;
        } else if (b == 0x8D) {
            // lea
            if (off + rex + 1 >= maxLen) break;
            std::uint8_t modrm = code[off + rex + 1];
            std::uint8_t mod = (modrm >> 6) & 3;
            std::uint8_t rm = modrm & 7;
            std::size_t insn = rex + 2;
            if (mod != 3 && rm == 4) insn += 1;
            if (mod == 1) insn += 1;
            else if (mod == 2) insn += 4;
            else if (mod == 0 && rm == 5) insn += 4;
            off += insn;
        } else if (b == 0xF3 && off + 1 < maxLen && code[off + 1] == 0x0F) {
            // movss [rsp+disp8], xmm
            if (off + 3 >= maxLen) break;
            std::uint8_t modrm = code[off + 3];
            std::uint8_t mod = (modrm >> 6) & 3;
            std::uint8_t rm = modrm & 7;
            std::size_t insn = 4;
            if (mod != 3 && rm == 4) insn += 1;
            if (mod == 1) insn += 1;
            else if (mod == 2) insn += 4;
            off += insn;
        } else if (b == 0x33 || b == 0x31) {
            // xor r, r
            off += rex + 2;
        } else {
            return 0;
        }
    }
    return (off >= 5 && off <= maxLen) ? off : 0;
}

std::uint8_t* AllocCaveBytes(std::size_t size) {
    if (!g_cave || g_caveUsed + size > kCaveCapacity) {
        return nullptr;
    }
    std::uint8_t* ptr = g_cave + g_caveUsed;
    g_caveUsed += (size + 15) & ~std::size_t(15);
    return ptr;
}

} // namespace

bool HookEngine::Init(std::uintptr_t imageBase, std::uint32_t imageSize) {
    g_imageBase = imageBase;
    g_imageSize = imageSize;
    g_caveUsed = 0;

    for (std::uintptr_t dist = 0x10000; dist < 0x70000000; dist += 0x10000) {
        const std::uintptr_t candidate = imageBase + imageSize + dist;
        if (void* mem = VirtualAlloc(reinterpret_cast<void*>(candidate), kCaveCapacity,
                                     MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)) {
            g_cave = static_cast<std::uint8_t*>(mem);
            return true;
        }
    }
    Logger::Error("HookEngine::Init failed to allocate near code cave");
    return false;
}

void HookEngine::Shutdown() {
    for (auto it = g_installed.rbegin(); it != g_installed.rend(); ++it) {
        DWORD oldProt = 0;
        if (VirtualProtect(it->target, it->patchLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
            std::memcpy(it->target, it->originalBytes, it->patchLen);
            VirtualProtect(it->target, it->patchLen, oldProt, &oldProt);
            FlushInstructionCache(GetCurrentProcess(), it->target, it->patchLen);
        }
    }
    g_installed.clear();
    if (g_cave) {
        VirtualFree(g_cave, 0, MEM_RELEASE);
        g_cave = nullptr;
    }
}

bool HookEngine::Install(const HookSpec& spec, const void* detour, void** outOriginal) {
    if (!g_imageBase || !g_cave || spec.rva == 0 || !detour || !outOriginal) {
        return false;
    }

    std::uint8_t* target = reinterpret_cast<std::uint8_t*>(g_imageBase + spec.rva);

    // Chaining support if another mod already placed an E9 or FF 25 jump at target.
    if (target[0] == 0xE9) {
        std::int32_t rel = 0;
        std::memcpy(&rel, target + 1, 4);
        *outOriginal = target + 5 + rel;
        Logger::Info(std::string("Chaining existing E9 hook on ") + spec.name);
        std::uint8_t* stub = AllocCaveBytes(14);
        if (!stub) return false;
        WriteAbsoluteJump(stub, detour);
        const std::intptr_t newRel = stub - (target + 5);
        std::uint8_t patch[5] = { 0xE9 };
        std::memcpy(patch + 1, &newRel, 4);
        InstalledHook rec{};
        rec.target = target;
        rec.patchLen = 5;
        std::memcpy(rec.originalBytes, target, 5);
        DWORD oldProt = 0;
        if (!VirtualProtect(target, 5, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
        std::memcpy(target, patch, 5);
        VirtualProtect(target, 5, oldProt, &oldProt);
        FlushInstructionCache(GetCurrentProcess(), target, 5);
        g_installed.push_back(rec);
        return true;
    }

    if (target[0] == 0xFF && target[1] == 0x25 && std::memcmp(target + 2, "\0\0\0\0", 4) == 0) {
        void* prev = nullptr;
        std::memcpy(&prev, target + 6, sizeof(prev));
        *outOriginal = prev;
        Logger::Info(std::string("Chaining existing FF 25 hook on ") + spec.name);
        std::uint8_t* stub = AllocCaveBytes(14);
        if (!stub) return false;
        WriteAbsoluteJump(stub, detour);
        const std::intptr_t newRel = stub - (target + 5);
        std::uint8_t patch[5] = { 0xE9 };
        std::memcpy(patch + 1, &newRel, 4);
        InstalledHook rec{};
        rec.target = target;
        rec.patchLen = 5;
        std::memcpy(rec.originalBytes, target, 5);
        DWORD oldProt = 0;
        if (!VirtualProtect(target, 5, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
        std::memcpy(target, patch, 5);
        VirtualProtect(target, 5, oldProt, &oldProt);
        FlushInstructionCache(GetCurrentProcess(), target, 5);
        g_installed.push_back(rec);
        return true;
    }

    if (spec.prologue && spec.prologueLen > 0 && std::memcmp(target, spec.prologue, spec.prologueLen) != 0) {
        Logger::Error(std::string("Prologue mismatch on ") + spec.name);
        return false;
    }

    const std::size_t copyLen = SafePatchLength(target, 16);
    if (copyLen < 5) {
        Logger::Error(std::string("Unsupported prologue instructions on ") + spec.name);
        return false;
    }

    std::uint8_t* trampoline = AllocCaveBytes(copyLen + 14);
    std::uint8_t* detourStub = AllocCaveBytes(14);
    if (!trampoline || !detourStub) {
        Logger::Error(std::string("Code cave exhausted on ") + spec.name);
        return false;
    }

    std::memcpy(trampoline, target, copyLen);
    WriteAbsoluteJump(trampoline + copyLen, target + copyLen);
    *outOriginal = trampoline;

    WriteAbsoluteJump(detourStub, detour);
    const std::intptr_t rel = detourStub - (target + 5);
    std::uint8_t patch[5] = { 0xE9 };
    std::memcpy(patch + 1, &rel, 4);

    InstalledHook rec{};
    rec.target = target;
    rec.patchLen = copyLen;
    std::memcpy(rec.originalBytes, target, copyLen);

    DWORD oldProt = 0;
    if (!VirtualProtect(target, copyLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
        return false;
    }
    std::memcpy(target, patch, 5);
    for (std::size_t i = 5; i < copyLen; ++i) {
        target[i] = 0x90;
    }
    VirtualProtect(target, copyLen, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), target, copyLen);

    g_installed.push_back(rec);
    Logger::Info(std::string("Installed hook on ") + spec.name + " (len=" + std::to_string(copyLen) + ")");
    return true;
}

std::uintptr_t HookEngine::ImageBase() {
    return g_imageBase;
}

} // namespace coop
