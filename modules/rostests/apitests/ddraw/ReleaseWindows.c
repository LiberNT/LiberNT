/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Releasing the last DirectDraw reference creates no window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

static LONG WindowsCreated;

static LRESULT CALLBACK CountCreate(int Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HCBT_CREATEWND)
        WindowsCreated++;
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static VOID TestRelease(HWND hWnd, DWORD Level, PCSTR Name)
{
    IDirectDraw7 *DirectDraw = NULL;
    HHOOK Hook;
    HRESULT hr;
    ULONG Ref;

    hr = DirectDrawCreateEx(NULL, (void **)&DirectDraw, &IID_IDirectDraw7, NULL);
    ok(hr == DD_OK, "%s: DirectDrawCreateEx: %#lx\n", Name, hr);
    if (!DirectDraw)
        return;
    hr = IDirectDraw7_SetCooperativeLevel(DirectDraw, hWnd, Level);
    ok(hr == DD_OK, "%s: SetCooperativeLevel: %#lx\n", Name, hr);

    Hook = SetWindowsHookExW(WH_CBT, CountCreate, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "%s: SetWindowsHookExW failed: %lu\n", Name, GetLastError());
    WindowsCreated = 0;
    Ref = IDirectDraw7_Release(DirectDraw);
    ok(Ref == 0, "%s: reference count %lu\n", Name, Ref);
    ok(WindowsCreated == 0, "%s: releasing DirectDraw created %ld windows\n", Name, WindowsCreated);
    if (Hook)
        UnhookWindowsHookEx(Hook);
}

START_TEST(ReleaseWindows)
{
    HWND hWnd;

    hWnd = CreateWindowExW(0, L"static", NULL, WS_POPUP | WS_VISIBLE, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return;
    TestRelease(hWnd, DDSCL_NORMAL, "normal");
    TestRelease(hWnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN, "exclusive");
    DestroyWindow(hWnd);
}
