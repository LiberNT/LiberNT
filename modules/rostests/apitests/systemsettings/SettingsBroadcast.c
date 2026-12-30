/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings tells every window about a change before it exits
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include <apitest.h>
#include <winreg.h>
#include <winuser.h>

#define PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"

static HANDLE s_Settings;
static LONG s_Armed, s_Holding, s_Reached;

static LRESULT CALLBACK
ListenerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_SETTINGCHANGE && s_Armed && lParam && !lstrcmpW((PCWSTR)lParam, L"ImmersiveColorSet"))
    {
        /* Whichever window is told first keeps the sender busy until Settings is gone */
        if (!InterlockedExchange(&s_Holding, 1))
            WaitForSingleObject(s_Settings, INFINITE);
        else
            InterlockedIncrement(&s_Reached);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
ListenerThread(LPVOID Ready)
{
    HWND Window = CreateWindowExW(0, L"SettingsBroadcast", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL,
                                  GetModuleHandleW(NULL), NULL);
    MSG Message;

    SetEvent((HANDLE)Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    DestroyWindow(Window);
    return Window != NULL;
}

static BOOL
StartChoice(PCWSTR Title, PCWSTR Option, DWORD Flags, PROCESS_INFORMATION *Info)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization \"%s\" \"%s\"", Path, Title, Option);
    return CreateProcessW(Path, Command, NULL, NULL, FALSE, Flags, NULL, NULL, &Startup, Info);
}

static DWORD
Choose(PCWSTR Title, PCWSTR Option)
{
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    if (!StartChoice(Title, Option, 0, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

START_TEST(SettingsBroadcast)
{
    WNDCLASSW Class = { 0, ListenerProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"SettingsBroadcast" };
    HANDLE Threads[2], Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    DWORD ThreadIds[2], Light = 1, Size = sizeof(Light), Code = MAXDWORD;
    PROCESS_INFORMATION Info;
    BOOL WasLight;
    int i;

    ok(Choose(L"Theme", L"LiberNT") == 0, "Settings could not pick the LiberNT theme\n");
    RegGetValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &Light, &Size);
    WasLight = Light != 0;
    RegisterClassW(&Class);
    for (i = 0; i < 2; i++)
    {
        Threads[i] = CreateThread(NULL, 0, ListenerThread, Ready, 0, &ThreadIds[i]);
        WaitForSingleObject(Ready, INFINITE);
    }

    if (StartChoice(L"Theme mode", WasLight ? L"Dark" : L"Light", CREATE_SUSPENDED, &Info))
    {
        s_Settings = Info.hProcess;
        InterlockedExchange(&s_Armed, 1);
        ResumeThread(Info.hThread);
        WaitForSingleObject(Info.hProcess, INFINITE);
        GetExitCodeProcess(Info.hProcess, &Code);
        for (i = 0; i < 2; i++)
            PostThreadMessageW(ThreadIds[i], WM_QUIT, 0, 0);
        WaitForMultipleObjects(2, Threads, TRUE, INFINITE);
        ok(Code == 0, "Settings could not pick the other mode: %lu\n", Code);
        ok(s_Holding == 1, "Settings exited before any window heard of the new mode\n");
        ok(s_Reached >= 1, "Settings exited while a window still had to hear of the new mode\n");
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    else
    {
        ok(FALSE, "systemsettings.exe did not start: %lu\n", GetLastError());
        for (i = 0; i < 2; i++)
            PostThreadMessageW(ThreadIds[i], WM_QUIT, 0, 0);
        WaitForMultipleObjects(2, Threads, TRUE, INFINITE);
    }
    for (i = 0; i < 2; i++)
        CloseHandle(Threads[i]);
    CloseHandle(Ready);
    UnregisterClassW(L"SettingsBroadcast", GetModuleHandleW(NULL));
    ok(Choose(L"Theme mode", WasLight ? L"Light" : L"Dark") == 0, "Settings could not pick the old mode again\n");
}
