// HITMAN Co-op by Jordan Rodrigues, changed version "Story-Koop". GPL-3.0 with additional terms, see LICENSE.
#include "MouseLock.h"

#include <Windows.h>

#include <atomic>
#include <cstring>

namespace {
std::atomic<bool> g_Held { false };

BOOL WINAPI LockWhileInFront(const RECT* p_Rect) {
    DWORD s_Process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &s_Process);

    if (!p_Rect || s_Process == GetCurrentProcessId()) {
        g_Held = p_Rect != nullptr;
        return ClipCursor(p_Rect);
    }

    MouseLock::Release();
    return TRUE;
}
}

void MouseLock::Release() {
    // Only ours: another program may be keeping it now.
    if (g_Held.exchange(false))
        ClipCursor(nullptr);
}

bool MouseLock::Install() {
    auto* s_Base = reinterpret_cast<uint8_t*>(GetModuleHandleA(nullptr));
    const auto* s_Nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(s_Base + reinterpret_cast<const IMAGE_DOS_HEADER*>(s_Base)->e_lfanew);
    const auto& s_Dir = s_Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];

    if (!s_Dir.VirtualAddress)
        return false;

    for (auto* s_Dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(s_Base + s_Dir.VirtualAddress); s_Dll->Name; ++s_Dll) {
        if (!s_Dll->OriginalFirstThunk || _stricmp(reinterpret_cast<const char*>(s_Base + s_Dll->Name), "user32.dll") != 0)
            continue;

        const auto* s_Name = reinterpret_cast<const IMAGE_THUNK_DATA*>(s_Base + s_Dll->OriginalFirstThunk);
        auto* s_Slot = reinterpret_cast<IMAGE_THUNK_DATA*>(s_Base + s_Dll->FirstThunk);

        for (; s_Name->u1.AddressOfData; ++s_Name, ++s_Slot) {
            if (IMAGE_SNAP_BY_ORDINAL(s_Name->u1.Ordinal) ||
                std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(s_Base + s_Name->u1.AddressOfData)->Name, "ClipCursor") != 0)
                continue;

            DWORD s_Old;

            if (!VirtualProtect(&s_Slot->u1.Function, sizeof(s_Slot->u1.Function), PAGE_READWRITE, &s_Old))
                return false;

            // The game may have locked it before we came.
            g_Held = true;
            InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&s_Slot->u1.Function), reinterpret_cast<LONG64>(&LockWhileInFront));
            VirtualProtect(&s_Slot->u1.Function, sizeof(s_Slot->u1.Function), s_Old, &s_Old);
            return true;
        }
    }

    return false;
}
