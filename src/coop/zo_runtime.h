// Maps the prelinked image next to soh.exe, applies the run-time relocations and redirects the host functions.
// soh.exe on disk is never written; only this process's memory changes.
#pragma once
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

struct Pointer {
    unsigned offset;
    unsigned rva;
    long long addend;
};
struct Absolute {
    unsigned offset;
    long long own;
};
struct Relative {
    unsigned offset;
    unsigned extra;
    unsigned rva;
    long long addend;
};
struct Redirect {
    const char* name;
    unsigned rva;
    unsigned entry;
};

#include "zo_image.h"

namespace runtime {

inline unsigned char* Host() {
    return reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
}

inline bool HostIsSupported() {
    const unsigned char* base = Host();
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return nt->FileHeader.TimeDateStamp == kHostTimeDateStamp && nt->OptionalHeader.SizeOfImage == kHostSizeOfImage;
}

// rel32 operands must reach the host, so the image has to live within 2 GB of it.
inline unsigned char* AllocateNearHost(size_t size) {
    const uintptr_t host = reinterpret_cast<uintptr_t>(Host());
    for (uintptr_t address = host + kHostSizeOfImage; address < host + 0x70000000ull; address += 0x10000) {
        void* memory = VirtualAlloc(reinterpret_cast<void*>(address), size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (memory != nullptr) {
            return static_cast<unsigned char*>(memory);
        }
    }
    return nullptr;
}

inline unsigned char* MapImage() {
    unsigned char* image = AllocateNearHost(sizeof(kImage));
    if (image == nullptr) {
        return nullptr;
    }
    memcpy(image, kImage, sizeof(kImage));
    unsigned char* host = Host();
    for (size_t i = 0; i < kHostThunksCount; ++i) {
        const uint64_t value = reinterpret_cast<uint64_t>(host + kHostThunks[i].rva);
        memcpy(image + kHostThunks[i].offset, &value, 8);
    }
    for (size_t i = 0; i < kAbsoluteCount; ++i) {
        const uint64_t value = reinterpret_cast<uint64_t>(image + kAbsolute[i].own);
        memcpy(image + kAbsolute[i].offset, &value, 8);
    }
    for (size_t i = 0; i < kImports64Count; ++i) {
        const uint64_t value = reinterpret_cast<uint64_t>(host + kImports64[i].rva + kImports64[i].addend);
        memcpy(image + kImports64[i].offset, &value, 8);
    }
    for (size_t i = 0; i < kRelativeCount; ++i) {
        const Relative& r = kRelative[i];
        const int32_t value = static_cast<int32_t>((host + r.rva + r.addend) - (image + r.offset + r.extra));
        memcpy(image + r.offset, &value, 4);
    }
    for (size_t i = 0; i < kImageRelativeCount; ++i) {
        const Pointer& r = kImageRelative[i];
        const int32_t value = static_cast<int32_t>((host + r.rva + r.addend) - image);
        memcpy(image + r.offset, &value, 4);
    }
    DWORD previous = 0;
    VirtualProtect(image, kCodeEnd, PAGE_EXECUTE_READ, &previous);
    VirtualProtect(image + kCodeEnd, kReadOnlyEnd - kCodeEnd, PAGE_READONLY, &previous);
    RtlAddFunctionTable(reinterpret_cast<PRUNTIME_FUNCTION>(image + kFunctionTable), kFunctionCount,
                        reinterpret_cast<DWORD64>(image));
    FlushInstructionCache(GetCurrentProcess(), image, kCodeEnd);
    return image;
}

using NtGetNextThreadFn = LONG(NTAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);

struct OtherThreads {
    HANDLE handles[512];
    size_t count = 0;

    // Nothing here may allocate: a suspended thread can hold the heap lock.
    void Suspend() {
        const auto next = reinterpret_cast<NtGetNextThreadFn>(
            GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread"));
        HANDLE previous = nullptr;
        HANDLE thread = nullptr;
        while (next != nullptr && count < 512 &&
               next(GetCurrentProcess(), previous,
                    THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, 0, 0,
                    &thread) >= 0) {
            previous = thread;
            if (GetThreadId(thread) != GetCurrentThreadId()) {
                SuspendThread(thread);
                handles[count++] = thread;
            }
        }
    }

    bool AnyInside(const unsigned char* begin, size_t size) const {
        for (size_t i = 0; i < count; ++i) {
            CONTEXT context{};
            context.ContextFlags = CONTEXT_CONTROL;
            if (GetThreadContext(handles[i], &context)) {
                const auto* ip = reinterpret_cast<const unsigned char*>(context.Rip);
                if (ip > begin && ip < begin + size) {
                    return true;
                }
            }
        }
        return false;
    }

    void Resume() {
        for (size_t i = 0; i < count; ++i) {
            ResumeThread(handles[i]);
            CloseHandle(handles[i]);
        }
        count = 0;
    }
};

// Points a hook slot of the image (still writable data inside the code pages) at a plugin function.
inline void SetHook(unsigned char* image, unsigned slot, void* function) {
    DWORD previous = 0;
    VirtualProtect(image + slot, 8, PAGE_EXECUTE_READWRITE, &previous);
    memcpy(image + slot, &function, 8);
    VirtualProtect(image + slot, 8, previous, &previous);
}

inline bool WriteBranch(unsigned char* target, unsigned char opcode, const unsigned char* destination) {
    unsigned char code[5] = { opcode };
    const int32_t distance = static_cast<int32_t>(destination - (target + 5));
    memcpy(code + 1, &distance, 4);
    DWORD previous = 0;
    if (!VirtualProtect(target, 5, PAGE_EXECUTE_READWRITE, &previous)) {
        return false;
    }
    memcpy(target, code, 5);
    VirtualProtect(target, 5, previous, &previous);
    FlushInstructionCache(GetCurrentProcess(), target, 5);
    return true;
}

// Writes a 5-byte jump at the start of each redirected host function, with the other threads stopped.
inline bool Install(unsigned char* image) {
    static OtherThreads threads;
    for (int attempt = 0; attempt < 200; ++attempt) {
        threads.Suspend();
        bool busy = false;
        for (size_t i = 0; i < kRedirectsCount; ++i) {
            busy = busy || threads.AnyInside(Host() + kRedirects[i].rva, 5);
        }
        if (!busy) {
            for (size_t i = 0; i < kRedirectsCount; ++i) {
                WriteBranch(Host() + kRedirects[i].rva, 0xE9, image + kRedirects[i].entry);
            }
            threads.Resume();
            return true;
        }
        threads.Resume();
        Sleep(5);
    }
    return false;
}

} // namespace runtime
