/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An open window of This PC counts a drive that comes and goes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include "folderwindow.h"

#define COUNT_LIMIT 60000  /* only a test that fails waits this long */

typedef struct _CHILD_SEARCH
{
    PCWSTR Class;
    HWND Window;
} CHILD_SEARCH;

static BOOL CALLBACK FindChild(HWND Window, LPARAM Parameter)
{
    CHILD_SEARCH *Search = (CHILD_SEARCH *)Parameter;
    WCHAR Class[64];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpiW(Class, Search->Class))
        Search->Window = Window;
    return !Search->Window;
}

static HWND ChildOfClass(HWND Window, PCWSTR Class)
{
    CHILD_SEARCH Search = { Class };

    EnumChildWindows(Window, FindChild, (LPARAM)&Search);
    return Search.Window;
}

/* the view and the count under it, both as the user sees them */
static void ReadCounts(HWND Window, int *Items, int *Said, PWSTR Text, UINT Length)
{
    HWND List = ChildOfClass(Window, WC_LISTVIEWW), Status = ChildOfClass(Window, STATUSCLASSNAMEW);

    *Items = List ? (int)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) : -1;
    Text[0] = UNICODE_NULL;
    if (Status)
        SendMessageW(Status, WM_GETTEXT, Length, (LPARAM)Text);
    *Said = Text[0] >= L'0' && Text[0] <= L'9' ? _wtoi(Text) : -1;
}

/* Expected 0 is any count */
static int AwaitCount(HWND Window, int Expected, PCSTR What)
{
    ULONGLONG End = GetTickCount64() + COUNT_LIMIT;
    int Items, Said;
    WCHAR Text[64];
    BOOL Done;

    do
    {
        ReadCounts(Window, &Items, &Said, Text, _countof(Text));
        Done = Items > 0 && Said == Items && (!Expected || Items == Expected);
        if (!Done)
            SwitchToThread();
    } while (!Done && GetTickCount64() < End);
    if (Expected)
        ok(Items == Expected, "%s: the window shows %d drives, not %d\n", What, Items, Expected);
    ok(Items > 0 && Said == Items, "%s: the window shows %d drives and says '%S'\n", What, Items, Text);
    return Done ? Items : 0;
}

START_TEST(DriveCount)
{
    WCHAR Letter[] = L"Z:", Target[MAX_PATH];
    SHFILEINFOW Info = { 0 };
    PIDLIST_ABSOLUTE Computer = NULL;
    HWINEVENTHOOK Titles = NULL, Fronts = NULL;
    HRESULT hr = CoInitialize(NULL);
    DWORD Drives = GetLogicalDrives();
    HWND Window = NULL;
    int Count;

    ok(SUCCEEDED(hr), "CoInitialize failed (0x%lx)\n", hr);
    if (FAILED(hr))
        return;
    while (Letter[0] > L'C' && (Drives & (1u << (Letter[0] - L'A'))))
        Letter[0]--;
    ok(Letter[0] > L'C', "There is no free letter\n");
    ok(GetWindowsDirectoryW(Target, _countof(Target)) != 0, "GetWindowsDirectoryW failed with %lu\n", GetLastError());
    hr = SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &Computer);
    ok(hr == S_OK, "This PC was not found (0x%lx)\n", hr);
    ok(hr == S_OK && SHGetFileInfoW((PCWSTR)Computer, 0, &Info, sizeof(Info), SHGFI_PIDL | SHGFI_DISPLAYNAME) &&
       Info.szDisplayName[0], "This PC has no name\n");
    CoTaskMemFree(Computer);
    TitleEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    FrontEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    Titles = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    Fronts = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, OnWindowEvent, 0, 0,
                             WINEVENT_OUTOFCONTEXT);
    ok(TitleEvent && FrontEvent && Titles && Fronts, "The windows cannot be watched, error %lu\n", GetLastError());
    if (Letter[0] > L'C' && Target[0] && Info.szDisplayName[0] && TitleEvent && FrontEvent && Titles && Fronts)
        Window = OpenNamedWindow(L"explorer.exe", L"shell:MyComputerFolder", Info.szDisplayName);
    Count = Window ? AwaitCount(Window, 0, "at first") : 0;
    if (Count)
    {
        BOOL Made = DefineDosDeviceW(0, Letter, Target);

        ok(Made, "%S was not made, error %lu\n", Letter, GetLastError());
        if (Made)
        {
            AwaitCount(Window, Count + 1, "with one more");
            ok(DefineDosDeviceW(DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, Letter, Target),
               "%S was not removed, error %lu\n", Letter, GetLastError());
            AwaitCount(Window, Count, "without it");
        }
    }
    if (Window)
        SendMessageW(Window, WM_CLOSE, 0, 0);
    if (Titles)
        UnhookWinEvent(Titles);
    if (Fronts)
        UnhookWinEvent(Fronts);
    if (TitleEvent)
        CloseHandle(TitleEvent);
    if (FrontEvent)
        CloseHandle(FrontEvent);
    CoUninitialize();
}
