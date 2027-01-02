/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for Keyboard Layouts DLL files
 * COPYRIGHT:   Copyright 2022 Stanislav Motylkov <x86corez@gmail.com>
 */

#include "precomp.h"
#include <ndk/kbd.h>
#include <strsafe.h>

typedef PVOID (*PFN_KBDLAYERDESCRIPTOR)(VOID);

/* The tables of a 64-bit system, in the 32-bit layout files too */
typedef struct
{
    ULONGLONG CharModifiers;
    ULONGLONG VkToWcharTable;
    ULONGLONG DeadKey;
    ULONGLONG KeyNames;
    ULONGLONG KeyNamesExt;
    ULONGLONG KeyNamesDead;
    ULONGLONG ScanToVk;
    BYTE ScanToVkCount;
    ULONGLONG ScanToVkE0;
    ULONGLONG ScanToVkE1;
} LAYOUT_TABLES64;

static BOOL IsWow64;

static void testLayout(
    _In_ LPWSTR szFileName,
    _In_ LPWSTR szFilePath)
{
    HMODULE hModule;
    PFN_KBDLAYERDESCRIPTOR pfnKbdLayerDescriptor;
    PKBDTABLES pKbdTbl;
    const LAYOUT_TABLES64 *Tables64;
    const USHORT *ScanToVk;
    BYTE ScanToVkCount;
    USHORT i;

    trace("Testing '%ls'...\n", szFileName);

    hModule = LoadLibraryW(szFilePath);
    if (!hModule)
    {
        ok(FALSE, "LoadLibraryW failed with code %ld\n", GetLastError());
        return;
    }

    pfnKbdLayerDescriptor = (PFN_KBDLAYERDESCRIPTOR)GetProcAddress(hModule, "KbdLayerDescriptor");
    if (!pfnKbdLayerDescriptor)
    {
        ok(FALSE, "KbdLayerDescriptor not found!\n");
        goto Cleanup;
    }

    pKbdTbl = pfnKbdLayerDescriptor();
    if (!pKbdTbl)
    {
        ok(FALSE, "PKBDTABLES is NULL!\n");
        goto Cleanup;
    }

    if (IsWow64)
    {
        Tables64 = (const LAYOUT_TABLES64 *)pKbdTbl;
        ok(((Tables64->CharModifiers | Tables64->VkToWcharTable | Tables64->DeadKey | Tables64->KeyNames |
             Tables64->KeyNamesExt | Tables64->KeyNamesDead | Tables64->ScanToVk | Tables64->ScanToVkE0 |
             Tables64->ScanToVkE1) >> 32) == 0, "%ls does not have pointers of 64 bits\n", szFileName);
        ScanToVk = (const USHORT *)(ULONG_PTR)Tables64->ScanToVk;
        ScanToVkCount = Tables64->ScanToVkCount;
    }
    else
    {
        ScanToVk = pKbdTbl->pusVSCtoVK;
        ScanToVkCount = pKbdTbl->bMaxVSCtoVK;
    }

    if (!ScanToVk || IsBadReadPtr(ScanToVk, ScanToVkCount * sizeof(*ScanToVk)))
    {
        ok(FALSE, "%ls: no pusVSCtoVK table at %p\n", szFileName, ScanToVk);
        goto Cleanup;
    }

    ok(ScanToVkCount >= 96 && ScanToVkCount <= 128, "%ls: pKbdTbl->bMaxVSCtoVK = %u\n", szFileName, ScanToVkCount);

    for (i = 0; i < ScanToVkCount; ++i)
    {
        /* Make sure there are no Virtual Keys with zero value. */
        if (ScanToVk[i] == 0)
            ok(FALSE, "Scan Code %u => Virtual Key %u\n", i, ScanToVk[i]);
    }

Cleanup:
    if (hModule)
        FreeLibrary(hModule);
}

static void testKeyboardLayouts(void)
{
    DWORD dwRet;
    WCHAR szSysPath[MAX_PATH],
          szPattern[MAX_PATH],
          szFilePath[MAX_PATH];
    HANDLE hFindFile = INVALID_HANDLE_VALUE;
    WIN32_FIND_DATAW wfd;
    BOOL bFound = TRUE;
    ULONG Count = 0;

    dwRet = GetSystemDirectoryW(szSysPath, ARRAYSIZE(szSysPath));
    if (!dwRet)
    {
        skip("GetSystemDirectoryW failed with code %ld\n", GetLastError());
        return;
    }

    StringCchCopyW(szPattern, ARRAYSIZE(szPattern), szSysPath);
    StringCchCatW(szPattern, ARRAYSIZE(szPattern), L"\\kbd*.dll");

    for (hFindFile = FindFirstFileW(szPattern, &wfd);
         bFound && (hFindFile != INVALID_HANDLE_VALUE);
         bFound = FindNextFileW(hFindFile, &wfd))
    {
        if (wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;

        StringCchCopyW(szFilePath, ARRAYSIZE(szFilePath), szSysPath);
        StringCchCatW(szFilePath, ARRAYSIZE(szFilePath), L"\\");
        StringCchCatW(szFilePath, ARRAYSIZE(szFilePath), wfd.cFileName);

        testLayout(wfd.cFileName, szFilePath);
        Count++;
    }
    ok(Count != 0, "No keyboard layout in %ls\n", szSysPath);

    if (hFindFile != INVALID_HANDLE_VALUE)
        FindClose(hFindFile);
}

START_TEST(KbdLayout)
{
    IsWow64Process(GetCurrentProcess(), &IsWow64);
    testKeyboardLayouts();
}

#define SWISS_SHIFT 1
#define SWISS_CTRL  2
#define SWISS_ALTGR 4
#define SWISS_CAPS  8

static void CheckSwissKeys(HKL layout)
{
    static const UINT modifiers[] =
    {
        0, SWISS_SHIFT, SWISS_CAPS, SWISS_SHIFT | SWISS_CAPS,
        SWISS_CTRL, SWISS_CTRL | SWISS_CAPS, SWISS_CTRL | SWISS_SHIFT, SWISS_CTRL | SWISS_SHIFT | SWISS_CAPS,
        SWISS_ALTGR, SWISS_ALTGR | SWISS_CAPS, SWISS_ALTGR | SWISS_SHIFT, SWISS_ALTGR | SWISS_SHIFT | SWISS_CAPS,
    };
    static const struct
    {
        UINT scan;
        WCHAR expected[ARRAYSIZE(modifiers)];
    } keys[] =
    {
        {0x1a, {0x00fc, 0x00e8, 0x00dc, 0x00c8, 0x001b, 0x001b, 0, 0, 0x005b, 0x005b, 0, 0}},
        {0x27, {0x00f6, 0x00e9, 0x00d6, 0x00c9, 0, 0, 0, 0, 0, 0, 0, 0}},
        {0x28, {0x00e4, 0x00e0, 0x00c4, 0x00c0, 0, 0, 0, 0, 0x007b, 0x007b, 0, 0}},
        {0x1e, {L'a', L'A', L'A', L'a', 1, 1, 1, 1, 0, 0, 0, 0}},
    };
    UINT key, mode;

    for (key = 0; key < ARRAYSIZE(keys); ++key)
    {
        UINT vk = MapVirtualKeyExW(keys[key].scan, MAPVK_VSC_TO_VK_EX, layout);
        ok(vk != 0, "Swiss German scan %#x has no virtual key\n", keys[key].scan);
        if (vk == 0)
            continue;
        for (mode = 0; mode < ARRAYSIZE(modifiers); ++mode)
        {
            BYTE state[256] = {0};
            WCHAR text[8] = {0};
            UINT mask = modifiers[mode];
            WCHAR expected = keys[key].expected[mode];
            INT length;

            if (mask & SWISS_SHIFT)
                state[VK_SHIFT] = state[VK_LSHIFT] = 0x80;
            if (mask & (SWISS_CTRL | SWISS_ALTGR))
                state[VK_CONTROL] = state[VK_LCONTROL] = 0x80;
            if (mask & SWISS_ALTGR)
                state[VK_MENU] = state[VK_RMENU] = 0x80;
            if (mask & SWISS_CAPS)
                state[VK_CAPITAL] = 1;
            length = ToUnicodeEx(vk, keys[key].scan, state, text, ARRAYSIZE(text), 4, layout);
            ok(length == (expected ? 1 : 0),
               "Swiss German scan %#x mask %#x returned %d\n", keys[key].scan, mask, length);
            if (length == 1 && expected)
                ok(text[0] == expected, "Swiss German scan %#x mask %#x returned U+%04x, expected U+%04x\n",
                   keys[key].scan, mask, text[0], expected);
        }
    }
}

START_TEST(SwissCapsLock)
{
    HKL *loaded, layout;
    BOOL already_loaded = FALSE;
    INT count, i;

    count = GetKeyboardLayoutList(0, NULL);
    loaded = count > 0 ? HeapAlloc(GetProcessHeap(), 0, count * sizeof(*loaded)) : NULL;
    if (!loaded || GetKeyboardLayoutList(count, loaded) != count)
    {
        skip("Could not save the loaded keyboard layouts\n");
        if (loaded)
            HeapFree(GetProcessHeap(), 0, loaded);
        return;
    }

    layout = LoadKeyboardLayoutW(L"00000807", KLF_NOTELLSHELL);
    for (i = 0; i < count; ++i)
        if (loaded[i] == layout)
            already_loaded = TRUE;
    HeapFree(GetProcessHeap(), 0, loaded);

    ok((ULONG_PTR)layout == 0x08070807, "Swiss German layout returned %p\n", layout);
    if ((ULONG_PTR)layout == 0x08070807)
        CheckSwissKeys(layout);

    if (layout && !already_loaded)
        ok(UnloadKeyboardLayout(layout), "Could not unload Swiss German layout, error %lu\n", GetLastError());
}
