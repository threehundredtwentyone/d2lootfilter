#include <Windows.h>
#include "ItemFilter.h"
#include "Hooking.h"

BOOL DllAttach() {

#ifdef _DEBUG
    AllocConsole();
    AttachConsole(GetCurrentProcessId());
    freopen_s(reinterpret_cast<FILE**>(stdin), "CONIN$", "r", stdin);
    freopen_s(reinterpret_cast<FILE**>(stdout), "CONOUT$", "w", stdout);
    freopen_s(reinterpret_cast<FILE**>(stderr), "CONOUT$", "w", stderr);
#endif
    const auto version = GetGameVersion();
    if (version == D2Version::ERR || version == D2Version::NONE) {
        OutputDebugStringW(L"d2lootfilter: unsupported game version.");
        return FALSE;
    }
    if (version != D2Version::V114d && (!DLLBASE_D2CLIENT || !DLLBASE_D2COMMON ||
        !DLLBASE_D2GFX || !DLLBASE_D2LANG || !DLLBASE_D2WIN)) {
        OutputDebugStringW(L"d2lootfilter: game modules are not loaded.");
        return FALSE;
    }

    // D2SE 1.13c compatibility test: retain already loaded modules through
    // process exit. Never load a missing game DLL from DllMain.
    if (version == D2Version::V113c) {
        const char* const modules[] = {"D2Client.dll", "D2Common.dll", "D2Gfx.dll",
                                       "D2Lang.dll", "D2Win.dll"};
        for (const char* name : modules) {
            HMODULE module = nullptr;
            if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN, name, &module))
                return FALSE;
        }
    }

    ItemFilter::Initialize();
    return TRUE;
}

BOOL APIENTRY DllMain( HMODULE hModule,
                       DWORD  ul_reason_for_call,
                       LPVOID lpReserved
                     )
{
    switch (ul_reason_for_call)
    {
    case DLL_PROCESS_ATTACH:
        return DllAttach();
    case DLL_PROCESS_DETACH:
        // PlugY can unload us before D2Win destroys its window.
        // On process termination the other DLLs may already be gone.
        if (lpReserved == nullptr) Hooking::RestoreAll();
        break;
    }
    return TRUE;
}

