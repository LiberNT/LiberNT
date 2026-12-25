/*
 * PROJECT:     LiberNT Universal C Runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DLL entry point that also keeps the per-thread state of __CxxFrameHandler4
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>

BOOL WINAPI __acrt_DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved);
BOOL msvcrt_init_handler4(void);
void msvcrt_attach_handler4(void);
void msvcrt_free_handler4(void);

BOOL
WINAPI
UcrtbaseDllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ LPVOID Reserved)
{
    BOOL Result = __acrt_DllMain(Instance, Reason, Reserved);

    switch (Reason)
    {
        case DLL_PROCESS_ATTACH:
            return Result && msvcrt_init_handler4();

        case DLL_THREAD_ATTACH:
            msvcrt_attach_handler4();
            break;

        case DLL_PROCESS_DETACH:
            if (Reserved == NULL)
                msvcrt_free_handler4();
            break;
    }
    return Result;
}
