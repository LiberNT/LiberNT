/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and end of kernelbase
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <winternl.h>

extern BOOL is_wow64;

void init_global_data(void);
void init_locale( HMODULE module );
void WerCleanupRuntimeExceptionModules(void);

const WCHAR windows_dir[] = L"C:\\windows";
const WCHAR system_dir[] = L"C:\\windows\\system32";

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    switch (fdwReason)
    {
        case DLL_PROCESS_ATTACH:
        {
            ULONG_PTR Wow64 = 0;

            if (NT_SUCCESS(NtQueryInformationProcess(NtCurrentProcess(), ProcessWow64Information,
                                                     &Wow64, sizeof(Wow64), NULL)))
                is_wow64 = Wow64 != 0;
            init_global_data();
            init_locale(hinstDLL);
            break;
        }

        case DLL_THREAD_ATTACH:
            break;

        case DLL_THREAD_DETACH:
            break;

        case DLL_PROCESS_DETACH:
            if (!lpvReserved) WerCleanupRuntimeExceptionModules();
            break;
    }

    return TRUE;
}
