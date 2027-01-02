/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test FindWindowEx with names, and the kernel memory it uses for a name that cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <psapi.h>
#include <ndk/rtlfuncs.h>

#define WINDOWS 1000
#define CALLS 4000

typedef HWND (NTAPI *PNTUSERFINDWINDOWEX)(HWND, HWND, PUNICODE_STRING, PUNICODE_STRING, DWORD);
typedef BOOL (WINAPI *PGETPERFORMANCEINFO)(PPERFORMANCE_INFORMATION, DWORD);

static void CheckNotFound(HWND Parent, PCWSTR ClassName, PCWSTR WindowName, const char *Case)
{
    HWND Window;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Window = FindWindowExW(Parent, NULL, ClassName, WindowName);
    Error = GetLastError();
    ok(Window == NULL, "%s: found %p\n", Case, Window);
    ok(Error == 0xdeadbeef, "%s: the last error became %lu\n", Case, Error);
}

START_TEST(FindWindowExBadName)
{
    PNTUSERFINDWINDOWEX pNtUserFindWindowEx;
    PGETPERFORMANCEINFO pGetPerformanceInfo;
    PERFORMANCE_INFORMATION Before = { sizeof(Before) }, After = { sizeof(After) };
    UNICODE_STRING Name;
    HWND hTop, hChild, hMessage;
    PVOID Page;
    ULONG i, Found = 0;
    SIZE_T Growth;

    pNtUserFindWindowEx = (PVOID)GetProcAddress(LoadLibraryW(L"win32u.dll"), "NtUserFindWindowEx");
    pGetPerformanceInfo = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32GetPerformanceInfo");
    if (!pNtUserFindWindowEx || !pGetPerformanceInfo)
    {
        skip("No NtUserFindWindowEx or K32GetPerformanceInfo\n");
        return;
    }

    hTop = CreateWindowExW(0, L"STATIC", L"FindWindowExBadName top", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    hChild = CreateWindowExW(0, L"STATIC", L"FindWindowExBadName child", WS_CHILD, 0, 0, 1, 1, hTop, NULL, NULL, NULL);
    hMessage = CreateWindowExW(0, L"STATIC", L"FindWindowExBadName message", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    ok(hTop && hChild && hMessage, "No windows: %p %p %p\n", hTop, hChild, hMessage);
    ok(FindWindowW(NULL, L"FindWindowExBadName top") == hTop, "The top-level window was not found by its name\n");
    ok(FindWindowW(L"STATIC", L"FindWindowExBadName top") == hTop, "The top-level window was not found by class and name\n");
    ok(FindWindowW(NULL, L"findwindowexbadname TOP") == hTop, "The name was not compared without case\n");
    ok(FindWindowW(NULL, L"FindWindowExBadName none") == NULL, "An unknown name was found\n");
    ok(FindWindowExW(hTop, NULL, L"STATIC", L"FindWindowExBadName child") == hChild, "The child window was not found\n");
    ok(FindWindowExW(hTop, NULL, NULL, L"FindWindowExBadName top") == NULL, "The parent was found among its children\n");
    ok(FindWindowExW(HWND_MESSAGE, NULL, NULL, L"FindWindowExBadName message") == hMessage, "The message-only window was not found\n");
    CheckNotFound(NULL, L"LiberNTNoSuchClass", NULL, "unknown class");
    CheckNotFound(NULL, L"LiberNTNoSuchClass", L"x", "unknown class and name");
    CheckNotFound(HWND_MESSAGE, L"LiberNTNoSuchClass", NULL, "unknown message-only class");
    CheckNotFound(NULL, L"STATIC", L"FindWindowExBadName none", "known class, unknown name");
    CheckNotFound(NULL, NULL, L"FindWindowExBadName none", "unknown name");

    for (i = 0; i < WINDOWS; i++)
        CreateWindowExW(0, L"STATIC", L"x", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);

    Page = VirtualAlloc(NULL, 0x1000, MEM_RESERVE, PAGE_NOACCESS);
    ok(Page != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    Name.Buffer = Page;
    Name.Length = Name.MaximumLength = 2 * sizeof(WCHAR);

    pNtUserFindWindowEx(NULL, NULL, NULL, &Name, 0);
    ok(pGetPerformanceInfo(&Before, sizeof(Before)), "GetPerformanceInfo failed: %lu\n", GetLastError());
    for (i = 0; i < CALLS; i++)
    {
        if (pNtUserFindWindowEx(NULL, NULL, NULL, &Name, 0))
            Found++;
    }
    ok(Found == 0, "%lu calls found a window\n", Found);
    ok(pGetPerformanceInfo(&After, sizeof(After)), "GetPerformanceInfo failed: %lu\n", GetLastError());

    Growth = After.KernelTotal > Before.KernelTotal ? After.KernelTotal - Before.KernelTotal : 0;
    ok(Growth < 1024, "%lu calls took %Iu pages of kernel memory\n", (ULONG)CALLS, (size_t)Growth);
    trace("paged %Iu -> %Iu, nonpaged %Iu -> %Iu pages\n", (size_t)Before.KernelPaged, (size_t)After.KernelPaged,
          (size_t)Before.KernelNonpaged, (size_t)After.KernelNonpaged);
}
