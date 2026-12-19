/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that running programs are told when a theme changes the light or dark mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/lnttheme.h>
#include <libernt/colorscheme.h>

#define RECEIVER_CLASS L"LntSchemeReceiver"
#define BUSY_CLASS L"LntSchemeBusy"
#define BUSY_READY_CLASS L"LntSchemeBusyReady"
#define BUSY_WINDOWS 6
#define SLOW_CLASS L"LntSchemeSlow"
/* A slow program takes this long for each message, which is most of the time a window may use for both */
#define SLOW_MS 450
#define MSG_QUERY (WM_APP + 1)
#define START_LIMIT 15000
#ifndef DWM_BROADCAST_TOTAL_MS
#define DWM_BROADCAST_TOTAL_MS 2000
#endif
/* Windows that do not answer may hold the broadcast up for this long, and no longer */
#define BUSY_LIMIT (DWM_BROADCAST_TOTAL_MS + 1500)
/* One window that takes SLOW_MS for each of the two messages: the first fits in its time, the second only in part */
#define SLOW_LIMIT 800

static UINT Told;
static DWORD Mode;

static LRESULT CALLBACK
ReceiverProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    switch (Message)
    {
        case WM_SETTINGCHANGE:
            if (lParam && !lstrcmpiW((LPCWSTR)lParam, L"ImmersiveColorSet"))
            {
                Told++;
                Mode = DwmSettingsReadColorScheme();
            }
            break;
        case MSG_QUERY:
            return (LRESULT)(Told << 4 | Mode);
        case WM_CLOSE:
            DestroyWindow(Window);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
SlowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_SETTINGCHANGE)
        Sleep(SLOW_MS);
    else if (Message == WM_CLOSE)
        DestroyWindow(Window);
    else if (Message == WM_DESTROY)
        PostQuitMessage(0);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
Register(PCWSTR Name, WNDPROC Proc)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = Proc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = Name;
    return RegisterClassW(&Class) != 0;
}

static HWND
Create(PCWSTR Name)
{
    return CreateWindowExW(0, Name, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

/* The program that is told: a process of its own, as every running application is */
START_TEST(lntschemereceiver)
{
    MSG Msg;

    if (!Register(RECEIVER_CLASS, ReceiverProc) || !Create(RECEIVER_CLASS))
        return;
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
}

/* A program that answers, but slowly */
START_TEST(lntschemeslow)
{
    MSG Msg;

    if (!Register(SLOW_CLASS, SlowProc) || !Create(SLOW_CLASS))
        return;
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
}

/* Windows of a program that is busy and does not take any message */
START_TEST(lntschemebusy)
{
    UINT i;

    if (!Register(BUSY_CLASS, DefWindowProcW) || !Register(BUSY_READY_CLASS, DefWindowProcW))
        return;
    for (i = 0; i < BUSY_WINDOWS; i++)
        Create(BUSY_CLASS);
    Create(BUSY_READY_CLASS);
    Sleep(20000);
}

static HANDLE
Start(PCWSTR Test, PCWSTR ReadyClass, HWND *Ready)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    ULONGLONG Limit = GetTickCount64() + START_LIMIT;

    *Ready = NULL;
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%s\" %s", Path, Test);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "%ls could not be started: %lu\n", Test, GetLastError());
        return NULL;
    }
    CloseHandle(Process.hThread);
    while (!(*Ready = FindWindowW(ReadyClass, NULL)) && GetTickCount64() < Limit)
        Sleep(50);
    ok(*Ready != NULL, "%ls did not show its window\n", Test);
    return Process.hProcess;
}

static LRESULT
Query(HWND Receiver)
{
    DWORD_PTR Result = ~(DWORD_PTR)0;

    if (!SendMessageTimeoutW(Receiver, MSG_QUERY, 0, 0, SMTO_ABORTIFHUNG, 5000, &Result))
        ok(0, "The receiver did not answer: %lu\n", GetLastError());
    return (LRESULT)Result;
}

START_TEST(lntscheme)
{
    static const struct
    {
        PCWSTR Theme;
        DWORD Mode;
    } Steps[] =
    {
        { L"org.libernt.earzudark", DWM_COLOR_SCHEME_DARK },
        { L"org.libernt.earzu", DWM_COLOR_SCHEME_LIGHT },
        { L"org.kde.breezedark.desktop", DWM_COLOR_SCHEME_DARK },
        { L"org.kde.breeze.desktop", DWM_COLOR_SCHEME_LIGHT },
    };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HANDLE Receiver, Busy, Slow;
    HWND Window, Ready, Slower;
    HRESULT Result;
    UINT i;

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
    Receiver = Start(L"lntschemereceiver", RECEIVER_CLASS, &Window);
    Busy = Start(L"lntschemebusy", BUSY_READY_CLASS, &Ready);
    /* The system counts a window as hung after 5 s, so the busy windows are only met at first */
    if (Busy && Ready)
    {
        const ULONGLONG Begin = GetTickCount64(), Elapsed = (DwmSettingsBroadcastColorScheme(), GetTickCount64() - Begin);

        ok(Elapsed <= BUSY_LIMIT, "Windows that do not answer held the broadcast up for %I64u ms\n", Elapsed);
    }
    if (Busy)
    {
        TerminateProcess(Busy, 0);
        CloseHandle(Busy);
    }

    /* A slow window leaves only part of its time for the second message, and the broadcast must not give it more */
    Slow = Start(L"lntschemeslow", SLOW_CLASS, &Slower);
    if (Slow && Slower)
    {
        const ULONGLONG Begin = GetTickCount64(), Elapsed = (DwmSettingsBroadcastColorScheme(), GetTickCount64() - Begin);

        ok(Elapsed <= SLOW_LIMIT, "A slow window held the broadcast up for %I64u ms\n", Elapsed);
    }
    if (Slow)
    {
        TerminateProcess(Slow, 0);
        CloseHandle(Slow);
    }

    for (i = 0; Receiver && Window && i < ARRAYSIZE(Steps); i++)
    {
        LRESULT Before = Query(Window), After;

        Result = pApply(Steps[i].Theme);
        ok(Result == S_OK, "%ls could not be applied: 0x%08lx\n", Steps[i].Theme, Result);
        ok(DwmSettingsReadColorScheme() == Steps[i].Mode, "%ls did not set mode %lu\n", Steps[i].Theme, Steps[i].Mode);
        After = Query(Window);
        ok((After >> 4) > (Before >> 4), "%ls: the running program was not told about the mode\n", Steps[i].Theme);
        ok((After & 0xF) == Steps[i].Mode, "%ls: the running program last read mode %ld instead of %lu\n",
           Steps[i].Theme, (LONG)(After & 0xF), Steps[i].Mode);
    }

    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Receiver)
    {
        WaitForSingleObject(Receiver, 5000);
        CloseHandle(Receiver);
    }
    Result = Previous[0] ? pApply(Previous) : pClear();
    ok(Result == S_OK, "The previous theme could not be restored: 0x%08lx\n", Result);
}
