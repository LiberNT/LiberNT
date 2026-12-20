/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a window that is busy while the theme changes hears about it afterwards
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/lnttheme.h>

static HANDLE Ready, Release, Done;
static LONG Changes;

static LRESULT CALLBACK
BusyProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_THEMECHANGED)
        InterlockedIncrement(&Changes);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
BusyThread(PVOID Param)
{
    HWND *Window = Param;
    MSG Message;

    *Window = CreateWindowExW(0, L"LntBusyWindow", L"", WS_POPUP, 0, 0, 16, 16, NULL, NULL, GetModuleHandleW(NULL), NULL);
    SetEvent(Ready);
    WaitForSingleObject(Release, INFINITE);
    while (MsgWaitForMultipleObjects(1, &Done, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    if (*Window)
        DestroyWindow(*Window);
    return 0;
}

START_TEST(lntbusywindow)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WNDCLASSW Class = { 0 };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HWND Window = NULL;
    HANDLE Thread;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
    {
        Previous[0] = 0;
    }
    Class.lpfnWndProc = BusyProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntBusyWindow";
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered, error %lu\n", GetLastError());
    Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    Done = CreateEventW(NULL, TRUE, FALSE, NULL);

    /* The second selection of the same theme leaves the window frames alone, which would wait for the busy thread */
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Thread = CreateThread(NULL, 0, BusyThread, &Window, 0, NULL);
    ok(Thread != NULL, "The busy thread could not be created, error %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Ready, INFINITE);
        ok(Window != NULL, "The busy window could not be created\n");
        ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied again\n");
        ok(Changes == 0, "The busy window heard about %ld theme changes before it was released\n", Changes);
        SetEvent(Release);
        SendMessageW(Window, WM_NULL, 0, 0);
        ok(Changes > 0, "The window that was busy never heard about the theme change\n");
        SetEvent(Done);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }

    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    CloseHandle(Ready);
    CloseHandle(Release);
    CloseHandle(Done);
    UnregisterClassW(L"LntBusyWindow", GetModuleHandleW(NULL));
}
