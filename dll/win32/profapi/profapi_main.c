/*
 * PROJECT:     ReactOS profapi.dll
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     User profile helper
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winerror.h>

#define NDEBUG
#include <debug.h>

BOOL
WINAPI
DllMain(HINSTANCE hinstDLL, DWORD dwReason, LPVOID lpvReserved)
{
    switch (dwReason)
    {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hinstDLL);
            break;
    }
    return TRUE;
}

HRESULT
WINAPI
ProfApiOrdinal104(PVOID Arg1, PVOID Arg2, PVOID Arg3, PVOID Arg4)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    UNREFERENCED_PARAMETER(Arg3);
    UNREFERENCED_PARAMETER(Arg4);

    DPRINT1("ProfApiOrdinal104: stub\n");
    return E_NOTIMPL;
}

/* Ordinal 114 (public symbols: GetAppContainerRegistryHandleFromName@20). The Windows App SDK framework
 * (Microsoft.Internal.FrameworkUdk.dll) imports it, so without it that DLL does not load. */
HRESULT
WINAPI
GetAppContainerRegistryHandleFromName(PVOID Arg1, PVOID Arg2, PVOID Arg3, PVOID Arg4, PVOID Arg5)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    UNREFERENCED_PARAMETER(Arg3);
    UNREFERENCED_PARAMETER(Arg4);
    UNREFERENCED_PARAMETER(Arg5);

    /* TODO: open the registry of the AppContainer named by the caller; its parameters are undocumented */
    DPRINT1("GetAppContainerRegistryHandleFromName: stub\n");
    return E_NOTIMPL;
}
