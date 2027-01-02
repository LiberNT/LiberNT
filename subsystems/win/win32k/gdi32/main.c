/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     gdi32.dll: the export surface over gdi32full.dll and win32u.dll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/ntndk.h>

#define GDI_BATCH_LIMIT 20
#define GDI_HANDLE_COUNT 0x10000
#define EDIT_CONTROL_ENTRIES 14

DWORD GdiBatchLimit = GDI_BATCH_LIMIT;
DWORD LpkpEditControlSize = EDIT_CONTROL_ENTRIES;
DWORD gMaxGdiHandleCount = GDI_HANDLE_COUNT;
DWORD gW32PID;
DWORD g_systemCallFilterId;
ULONG_PTR gCookie;
PVOID fpClosePrinter;
PVOID ghICM;
PVOID pGdiDevCaps;
PVOID pGdiSharedHandleTable;
PVOID pGdiSharedMemory;

BOOL APIENTRY NtGdiInit(VOID);

/* The first win32k service call maps the table into the process; user32 makes it once it can answer the window manager */
BOOL
WINAPI
GdiProcessSetup(VOID)
{
    if (!NtGdiInit())
        return FALSE;
    pGdiSharedHandleTable = NtCurrentTeb()->ProcessEnvironmentBlock->GdiSharedHandleTable;
    pGdiSharedMemory = pGdiSharedHandleTable;
    return TRUE;
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_ LPVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);

    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Instance);
        gW32PID = GetCurrentProcessId();
    }

    return TRUE;
}
