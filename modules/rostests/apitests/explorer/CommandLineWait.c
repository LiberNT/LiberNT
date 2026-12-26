/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder window started for a server that does not answer shows up at once
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <strsafe.h>
#include <heldserver.h>
#include <libernt/lnttheme.h>
#include <libernt/colorscheme.h>
#include "../include/waitlimit.h"

typedef HRESULT (WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT (WINAPI *PFN_CLEAR)(VOID);

static const struct
{
    PCWSTR Key, Value;
} ModeValues[] = {
    { REACTOS_PERSONALIZE_KEY, L"AppsUseLightTheme" },
    { REACTOS_PERSONALIZE_KEY, L"SystemUsesLightTheme" },
    { REACTOS_DWM_SETTINGS_KEY, REACTOS_DWM_COLOR_SCHEME },
};

static HANDLE Shown, Gone;
static HWND Window;

static void CALLBACK OnWindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Changed, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32];

    if (Object != OBJID_WINDOW || Child != CHILDID_SELF)
        return;
    if (Event == EVENT_OBJECT_DESTROY && Changed == Window)
        SetEvent(Gone);
    if (Event == EVENT_OBJECT_SHOW && !Window && GetClassNameW(Changed, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"CabinetWClass"))
    {
        Window = Changed;
        SetEvent(Shown);
    }
}

static DWORD WaitWithEvents(const HANDLE *Handles, DWORD Count)
{
    ULONGLONG End = GetTickCount64() + HELD_LIMIT;
    DWORD Result;
    MSG Message;

    while ((Result = WaitWithMessages(Count, Handles, QS_ALLINPUT, End)) == WAIT_OBJECT_0 + Count)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return Result;
}

static DWORD WINAPI AskDesktopThread(PVOID Parameter)
{
    SendMessageW(GetShellWindow(), WM_NULL, 0, 0);
    return 0;
}

static void BroadcastColorMode(void)
{
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet", SMTO_ABORTIFHUNG, 10000, NULL);
}

static void CheckPageColor(PCSTR What)
{
    COLORREF Color, Expected = GetSysColor(COLOR_WINDOW);
    HWND Page = FindWindowExW(Window, NULL, L"CabinetFolderPage", NULL);
    HDC Dc;

    ok(Page != NULL && IsWindowVisible(Page), "%s: The window shows no page\n", What);
    if (!Page)
        return;
    RedrawWindow(Page, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    Dc = GetDC(Page);
    Color = GetPixel(Dc, 4, 4);
    ReleaseDC(Page, Dc);
    ok(Color == Expected, "%s: The page has color %06lx and not that of a folder, %06lx\n", What, Color, Expected);
}

static void TestCommand(PCSTR What, PCWSTR Switch, UCHAR Number, PCWSTR Rest, PCWSTR Name)
{
    WCHAR Title[MAX_PATH] = L"", Path[MAX_PATH], Explorer[MAX_PATH], Command[2 * MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HELD_SERVER Server;
    HANDLE Waits[2], Desktop;
    DWORD Result;

    if (!StartHeldServer(&Server))
    {
        skip("%s: Port 445 of this computer is taken: error %d\n", What, WSAGetLastError());
        return;
    }
    Window = NULL;
    ResetEvent(Shown);
    ResetEvent(Gone);
    HeldServerPath(Number, Rest, Path, ARRAYSIZE(Path));
    GetWindowsDirectoryW(Explorer, ARRAYSIZE(Explorer));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\\explorer.exe\" %s%s", Explorer, Switch, Path);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "%s: CreateProcessW failed with error %lu\n", What, GetLastError());
        EndHeldServer(&Server);
        return;
    }

    Waits[0] = Server.Asked;
    Result = WaitWithEvents(Waits, 1);
    ok(Result == WAIT_OBJECT_0, "%s: The server was not asked, %lu\n", What, Result);
    Waits[1] = Server.Left;
    Desktop = CreateThread(NULL, 0, AskDesktopThread, NULL, 0, NULL);
    Waits[0] = Desktop;
    Result = Desktop ? WaitWithEvents(Waits, ARRAYSIZE(Waits)) : WAIT_FAILED;
    ok(Result == WAIT_OBJECT_0, "%s: The desktop did not answer before the client gave up on the server\n", What);
    Waits[0] = Shown;
    Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
    ok(Result == WAIT_OBJECT_0, "%s: No window showed up before the client gave up on the server\n", What);
    Waits[0] = Process.hProcess;
    Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
    ok(Result == WAIT_OBJECT_0, "%s: The started program waited for the server\n", What);

    Waits[1] = Shown;
    WaitWithEvents(Waits, ARRAYSIZE(Waits));
    if (Window)
    {
        GetWindowTextW(Window, Title, ARRAYSIZE(Title));
        ok(!wcsncmp(Title, Name, wcslen(Name)), "%s: The title is '%S' and not '%S'\n", What, Title, Name);
        CheckPageColor(What);
        PostMessageW(Window, WM_CLOSE, 0, 0);
        Waits[0] = Gone;
        Waits[1] = Server.Left;
        Result = WaitWithEvents(Waits, ARRAYSIZE(Waits));
        ok(Result == WAIT_OBJECT_0, "%s: The window did not close before the client gave up on the server\n", What);
        ok(WaitWithEvents(&Gone, 1) == WAIT_OBJECT_0, "%s: The window does not close\n", What);
    }
    EndHeldServer(&Server);
    if (Desktop)
    {
        WaitWithEvents(&Desktop, 1);
        CloseHandle(Desktop);
    }
    ok(WaitWithEvents(&Process.hProcess, 1) == WAIT_OBJECT_0, "%s: The started program does not end\n", What);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(CommandLineWait)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Theme[MAX_PATH] = L"";
    DWORD Before[ARRAYSIZE(ModeValues)], Size = sizeof(Theme);
    BOOL Present[ARRAYSIZE(ModeValues)];
    HWINEVENTHOOK Hook;
    WSADATA Data;
    LONG Error;
    UINT i;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    Shown = CreateEventW(NULL, TRUE, FALSE, NULL);
    Gone = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_SHOW, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Hook != NULL, "SetWinEventHook failed with error %lu\n", GetLastError());
    ok(pApply != NULL && pClear != NULL, "The theme engine is not there\n");
    RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Theme, &Size);
    for (i = 0; i < ARRAYSIZE(ModeValues); i++)
        Present[i] = DwmSettingsQueryDword(ModeValues[i].Key, ModeValues[i].Value, &Before[i]);
    if (pApply && pClear)
        ok(pClear() == S_OK, "The theme was not cleared\n");
    Error = DwmSettingsWriteColorScheme(DWM_COLOR_SCHEME_LIGHT);
    ok(Error == ERROR_SUCCESS, "The light mode was not set, error %ld\n", Error);
    BroadcastColorMode();
    if (Hook && Shown && Gone)
    {
        TestCommand("folder", L"", 31, L"\\lntheld", L"lntheld");
        TestCommand("select", L"/select,", 32, L"\\lntheld\\folder\\file.txt", L"folder");
    }
    if (Theme[0] && pApply)
        ok(pApply(Theme) == S_OK, "The theme did not come back\n");
    for (i = 0; i < ARRAYSIZE(ModeValues); i++)
    {
        if (Present[i])
            DwmSettingsSetDword(ModeValues[i].Key, ModeValues[i].Value, Before[i]);
        else
            RegDeleteKeyValueW(HKEY_CURRENT_USER, ModeValues[i].Key, ModeValues[i].Value);
    }
    BroadcastColorMode();
    if (Hook)
        UnhookWinEvent(Hook);
    CloseHandle(Gone);
    CloseHandle(Shown);
    WSACleanup();
    if (Engine)
        FreeLibrary(Engine);
}
