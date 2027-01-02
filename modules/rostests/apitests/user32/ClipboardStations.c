/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the clipboard of a window station that the process leaves
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

typedef struct _STATION_CASE
{
    const char *Name;
    BOOL OtherThread;
    BOOL SameStation;
    BOOL Viewer;
    BOOL CloseFirst;
    BOOL Rendered;
    BOOL RenderNow;
} STATION_CASE;

static const STATION_CASE Cases[] =
{
    { "open" },
    { "open, viewer", FALSE, FALSE, TRUE },
    { "closed", FALSE, FALSE, FALSE, TRUE },
    { "closed, viewer", FALSE, FALSE, TRUE, TRUE },
    { "closed, rendered", FALSE, FALSE, FALSE, TRUE, TRUE },
    { "closed, renders when asked", FALSE, FALSE, FALSE, TRUE, FALSE, TRUE },
    { "open, same station", FALSE, TRUE },
    { "closed, same station", FALSE, TRUE, FALSE, TRUE },
    { "other thread switches, open", TRUE },
    { "other thread switches, closed", TRUE, FALSE, TRUE, TRUE },
    { "other thread switches, renders when asked", TRUE, FALSE, FALSE, TRUE, FALSE, TRUE },
};

static UINT RenderAll;
static UINT Destroyed;
static UINT Updates;
static UINT Draws;
static BOOL RenderNow;
static HWINSTA StationInRender;
static HDESK Desktop;
static HANDLE Ready;
static const STATION_CASE *Case;
static HWND Owner;
static HWINSTA Original;
static HWINSTA Station;

static HGLOBAL
MakeText(void)
{
    HGLOBAL Memory = GlobalAlloc(GMEM_MOVEABLE, 4);

    strcpy(GlobalLock(Memory), "abc");
    GlobalUnlock(Memory);
    return Memory;
}

static LRESULT CALLBACK
OwnerProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_RENDERALLFORMATS:
            RenderAll++;
            StationInRender = GetProcessWindowStation();
            if (RenderNow && OpenClipboard(Window))
            {
                if (GetClipboardOwner() == Window)
                    SetClipboardData(CF_TEXT, MakeText());
                CloseClipboard();
            }
            break;
        case WM_DESTROYCLIPBOARD: Destroyed++; break;
        case WM_CLIPBOARDUPDATE: Updates++; break;
        case WM_DRAWCLIPBOARD: Draws++; break;
        case WM_APP: SetEvent(Ready); break;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void
Pump(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void
CheckState(const char *When, BOOL Open, BOOL Owned, BOOL Viewed, BOOL Text)
{
    ok((GetOpenClipboardWindow() == Owner) == Open, "%s, %s: open window %p\n", Case->Name, When, GetOpenClipboardWindow());
    ok((GetClipboardOwner() == Owner) == Owned, "%s, %s: owner %p\n", Case->Name, When, GetClipboardOwner());
    ok((GetClipboardViewer() == Owner) == Viewed, "%s, %s: viewer %p\n", Case->Name, When, GetClipboardViewer());
    ok(IsClipboardFormatAvailable(CF_TEXT) == Text, "%s, %s: text %d\n", Case->Name, When, IsClipboardFormatAvailable(CF_TEXT));
}

static DWORD WINAPI
OwnClipboard(PVOID Parameter)
{
    MSG Message;

    ok(SetThreadDesktop(Desktop), "No desktop, error %lu\n", GetLastError());
    Owner = CreateWindowExW(0, L"ClipboardStations", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(Owner != NULL, "No window, error %lu\n", GetLastError());
    ok(AddClipboardFormatListener(Owner), "No listener, error %lu\n", GetLastError());
    if (Case->Viewer)
        SetClipboardViewer(Owner);
    ok(OpenClipboard(Owner), "Not opened, error %lu\n", GetLastError());
    ok(EmptyClipboard(), "Not emptied, error %lu\n", GetLastError());
    SetClipboardData(CF_TEXT, Case->Rendered ? MakeText() : NULL);
    if (Case->CloseFirst)
        CloseClipboard();
    Pump();
    RenderAll = Destroyed = Updates = Draws = 0;
    StationInRender = NULL;
    CheckState("before", !Case->CloseFirst, TRUE, Case->Viewer, TRUE);
    if (!Case->OtherThread)
    {
        ok(SetProcessWindowStation(Case->SameStation ? Station : Original), "Not switched, error %lu\n", GetLastError());
        Pump();
    }
    SetEvent(Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

START_TEST(ClipboardStations)
{
    WNDCLASSW Class = { 0 };
    HANDLE Thread;
    DWORD ThreadId;
    UINT Index;
    BOOL Opened;
    BOOL Left;

    Class.lpfnWndProc = OwnerProc;
    Class.lpszClassName = L"ClipboardStations";
    RegisterClassW(&Class);
    Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Original = GetProcessWindowStation();
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Case = &Cases[Index];
        RenderNow = Case->RenderNow;
        Station = CreateWindowStationW(NULL, 0, WINSTA_ALL_ACCESS, NULL);
        ok(SetProcessWindowStation(Station), "Not switched, error %lu\n", GetLastError());
        Desktop = CreateDesktopW(L"ClipboardStations", NULL, NULL, 0, GENERIC_ALL, NULL);
        ok(Desktop != NULL, "No desktop, error %lu\n", GetLastError());
        Thread = CreateThread(NULL, 0, OwnClipboard, NULL, 0, &ThreadId);
        WaitForSingleObject(Ready, INFINITE);
        if (Case->OtherThread)
            ok(SetProcessWindowStation(Original), "Not switched, error %lu\n", GetLastError());
        ok(SetProcessWindowStation(Station), "Not switched, error %lu\n", GetLastError());
        /* Everything posted to the owner before this is handled */
        PostMessageW(Owner, WM_APP, 0, 0);
        WaitForSingleObject(Ready, INFINITE);
        Left = !Case->SameStation;
        CheckState("after the switch", !Left && !Case->CloseFirst, !Left, !Left && Case->Viewer,
                   !Left || Case->Rendered || Case->RenderNow);
        ok(RenderAll == (Left ? 1 : 0), "%s: asked %u times for all formats\n", Case->Name, RenderAll);
        ok(StationInRender == (Left ? Station : NULL), "%s: asked in %p, left %p\n", Case->Name, StationInRender, Station);
        ok(Destroyed == 0, "%s: %u times destroyed\n", Case->Name, Destroyed);
        Updates = Draws = 0;
        Opened = OpenClipboard(NULL);
        ok(Opened == (Left || Case->CloseFirst), "%s: opened %d, error %lu\n", Case->Name, Opened, GetLastError());
        if (Opened)
        {
            EmptyClipboard();
            SetClipboardData(CF_UNICODETEXT, MakeText());
            CloseClipboard();
        }
        PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        ok(Updates == (Left || !Opened ? 0 : 1), "%s: %u updates\n", Case->Name, Updates);
        ok(Draws == 0, "%s: %u draws\n", Case->Name, Draws);
        CheckState("end", FALSE, FALSE, FALSE, Opened);
        SetProcessWindowStation(Original);
        CloseDesktop(Desktop);
        CloseWindowStation(Station);
    }
    CloseHandle(Ready);
    UnregisterClassW(L"ClipboardStations", NULL);
}
