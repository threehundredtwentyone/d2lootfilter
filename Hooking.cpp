#include <Windows.h>
#include <cstdint>
#include "Hooking.h"

namespace {
    // All supported game versions install 15 patches of 5-9 bytes each.
    // Plain storage keeps teardown independent of C++ static destruction.
    struct Patch {
        void* address;
        size_t size;
        BYTE original[16];
        BYTE installed[16];
        void* gateway;
    };
    Patch patches[32]{};
    size_t count = 0;

    bool Install(void* address, void* function, size_t size, BYTE opcode, void* gateway = nullptr) {
        if (!address || !function || size < 5 || size > sizeof(Patch::original)
            || count == _countof(patches)) return false;

        DWORD protection;
        if (!VirtualProtect(address, size, PAGE_EXECUTE_READWRITE, &protection)) return false;
        Patch& patch = patches[count++];
        patch.address = address;
        patch.size = size;
        patch.gateway = gateway;
        memcpy(patch.original, address, size);
        memset(patch.installed, 0x90, size);
        patch.installed[0] = opcode;
        const uint32_t offset = reinterpret_cast<uintptr_t>(function) - reinterpret_cast<uintptr_t>(address) - 5;
        memcpy(patch.installed + 1, &offset, sizeof(offset));
        memcpy(address, patch.installed, size);
        FlushInstructionCache(GetCurrentProcess(), address, size);
        VirtualProtect(address, size, protection, &protection);
        return true;
    }
}

void Hooking::RestoreAll() noexcept {
    // Reverse installation order so the window callback is removed first.
    while (count != 0) {
        const Patch& patch = patches[--count];
        DWORD protection;
        if (!VirtualProtect(patch.address, patch.size, PAGE_EXECUTE_READWRITE, &protection)) continue;
        // Leave any subsequent changes by other plug-ins intact.
        const bool ours = memcmp(patch.address, patch.installed, patch.size) == 0;
        if (ours) {
            memcpy(patch.address, patch.original, patch.size);
            FlushInstructionCache(GetCurrentProcess(), patch.address, patch.size);
        }
        VirtualProtect(patch.address, patch.size, protection, &protection);
        if (ours && patch.gateway) VirtualFree(patch.gateway, 0, MEM_RELEASE);
    }
}

void Hooking::TrampolineHook(void* src, void* dst, void** orig, int len) {
    if (!src || !orig || len < 5 || len > static_cast<int>(sizeof(Patch::original))) {
        return;
    }

    // Create the gateway (len + 5 for the overwritten bytes + the jmp)
    void* gateway = VirtualAlloc(0, len + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);

    if (!gateway) return;
    memcpy(gateway, src, len);

    // Get the gateway to destination addy
    uintptr_t  gatewayRelativeAddr = ((uintptr_t)src - (uintptr_t)gateway) - 5;

    // Add the jmp opcode to the end of the gateway
    *(BYTE*)((uintptr_t)gateway + len) = 0xE9;

    // Add the address to the jmp
    *(uintptr_t*)((uintptr_t)gateway + len + 1) = gatewayRelativeAddr;

    FlushInstructionCache(GetCurrentProcess(), gateway, len + 5);
    if (!Install(src, dst, len, 0xE9, gateway)) {
        VirtualFree(gateway, 0, MEM_RELEASE);
        return;
    }

    *orig = gateway;
}

void Hooking::SetCall(void* address, void* function, size_t size) {
    Install(address, function, size, 0xE8);
}

void Hooking::SetJmp(void* address, void* function, size_t size) {
    Install(address, function, size, 0xE9);
}
