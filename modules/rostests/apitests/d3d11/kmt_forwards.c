/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that d3d11's D3DKMT exports resolve to gdi32's implementations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>

typedef LONG (WINAPI *PKMTFUNC)(void *);

START_TEST(kmt_forwards)
{
    static const char *Names[] =
    {
        "D3DKMTCreateAllocation", "D3DKMTCreateContext", "D3DKMTCreateSynchronizationObject", "D3DKMTDestroyContext",
        "D3DKMTDestroySynchronizationObject", "D3DKMTEscape", "D3DKMTGetContextSchedulingPriority",
        "D3DKMTGetDisplayModeList", "D3DKMTGetMultisampleMethodList", "D3DKMTGetRuntimeData",
        "D3DKMTGetSharedPrimaryHandle", "D3DKMTLock", "D3DKMTOpenAdapterFromHdc", "D3DKMTQueryAllocationResidency",
        "D3DKMTRender", "D3DKMTSetAllocationPriority", "D3DKMTSetContextSchedulingPriority", "D3DKMTSetDisplayMode",
        "D3DKMTSetDisplayPrivateDriverFormat", "D3DKMTSetGammaRamp", "D3DKMTSignalSynchronizationObject",
        "D3DKMTUnlock", "D3DKMTWaitForSynchronizationObject", "D3DKMTWaitForVerticalBlankEvent",
    };
    HMODULE D3d11 = LoadLibraryW(L"d3d11.dll"), Gdi32 = LoadLibraryW(L"gdi32.dll"), Win32u = LoadLibraryW(L"win32u.dll");
    PKMTFUNC Escape;
    LONG Status;
    ULONG i;

    ok(Gdi32 != NULL, "loading gdi32 failed\n");
    if (!D3d11 || !Gdi32)
    {
        skip("d3d11.dll is not available: %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        FARPROC FromD3d11 = GetProcAddress(D3d11, Names[i]);
        FARPROC FromGdi32 = GetProcAddress(Gdi32, Names[i]);
        FARPROC FromWin32u = NULL;
        char NtName[96];

        wsprintfA(NtName, "NtGdiDdDDI%s", Names[i] + 6);
        if (Win32u) FromWin32u = GetProcAddress(Win32u, NtName);

        ok(FromD3d11 != NULL, "d3d11 does not export %s\n", Names[i]);
        ok(FromD3d11 == FromGdi32 || (FromWin32u && FromD3d11 == FromWin32u),
           "%s in d3d11 (%p) is neither gdi32's (%p) nor win32u's (%p)\n", Names[i], FromD3d11, FromGdi32, FromWin32u);
    }

    Escape = (PKMTFUNC)GetProcAddress(D3d11, "D3DKMTEscape");
    if (Escape)
    {
        Status = Escape(NULL);
        ok(Status < 0, "D3DKMTEscape(NULL) returned %#lx\n", Status);
        trace("D3DKMTEscape(NULL) returned %#lx\n", Status);
    }
}
