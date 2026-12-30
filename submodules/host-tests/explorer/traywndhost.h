/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Environment for compiling the tray window implementation in host tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef EXPLORER_TRAYWNDHOST_H
#define EXPLORER_TRAYWNDHOST_H

#define _WINSOCKAPI_
#define _WINSOCK2API_
#include <sys/types.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <hostatl.h>

#include "base/shell/explorer/precomp.h"
#include "base/shell/explorer/appbar.cpp"
#include "base/shell/explorer/traywnd.cpp"

const SHELL_THEME_ENGINE *
ShellThemeEngine(VOID)
{
    return NULL;
}

#include <stdio.h>

extern "C" VOID WINAPI InitializeCriticalSection(CRITICAL_SECTION *CriticalSection)
{
    (void)CriticalSection;
}

extern "C" VOID WINAPI DeleteCriticalSection(CRITICAL_SECTION *CriticalSection)
{
    (void)CriticalSection;
}

extern "C" BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR ModuleName, HMODULE *Module)
{
    (void)Flags;
    (void)ModuleName;
    if (Module)
        *Module = (HMODULE)1;
    return TRUE;
}

extern "C" VOID WINAPI OutputDebugStringA(LPCSTR OutputString)
{
    (void)OutputString;
}

extern "C" VOID InitializeSListHead(PSLIST_HEADER ListHead)
{
    (void)ListHead;
}

extern "C" LPVOID WINAPI VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD AllocationType, DWORD Protect)
{
    void *Memory;

    (void)Address;
    (void)AllocationType;
    (void)Protect;
    Memory = mmap(NULL, Size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return Memory == MAP_FAILED ? NULL : Memory;
}

extern "C" BOOL WINAPI VirtualFree(LPVOID Address, SIZE_T Size, DWORD FreeType)
{
    (void)Address;
    (void)Size;
    (void)FreeType;
    return TRUE;
}

extern "C" VOID WINAPI PostQuitMessage(int ExitCode)
{
    (void)ExitCode;
}

extern "C" BOOL WINAPI SetRectEmpty(RECT *Rect)
{
    Rect->left = 0;
    Rect->top = 0;
    Rect->right = 0;
    Rect->bottom = 0;
    return TRUE;
}

extern "C" HRESULT STDAPICALLTYPE GetThemePartSize(HTHEME Theme, HDC hdc, int PartId, int StateId, RECT *Rect,
                                                   THEMESIZE ThemeSize, SIZE *Size)
{
    (void)Theme;
    (void)hdc;
    (void)PartId;
    (void)StateId;
    (void)Rect;
    (void)ThemeSize;
    Size->cx = 5;
    Size->cy = 7;
    return S_OK;
}

extern "C" const GUID IID_IUnknown =
    { 0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
extern "C" const GUID IID_IMenuBand =
    { 0x568804cd, 0xcbd7, 0x11d0, { 0x98, 0x16, 0x00, 0xc0, 0x4f, 0xd9, 0x19, 0x72 } };

TaskbarSettings g_TaskbarSettings;

class CTestAtlModule : public ATL::CAtlModule
{
public:
    HRESULT AddCommonRGSReplacements(IRegistrarBase *) override { return S_OK; }
};

static CTestAtlModule g_TestAtlModule;

static unsigned Checks, Failures;

#define CHECK(e) do { \
    Checks++; \
    if (!(e)) \
    { \
        Failures++; \
        fprintf(stderr, "check failed %s:%d: %s\n", __FILE__, __LINE__, #e); \
    } \
} while (0)

#endif
