/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window moves with its display before WM_DISPLAYCHANGE, and keeps the place it takes then
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define STORE (CDS_UPDATEREGISTRY | CDS_NORESET)

static WCHAR Names[2][CCHDEVICENAME];
static POINTL Start[2];
static LONG Widths[2], Heights[2];
static HWND Windows[2];
static RECT Heard[2];
static ULONG Changes[2];
static POINT Own;
static HANDLE Ready, Idle;

static LRESULT CALLBACK
WindowProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    ULONG Index = hwnd == Windows[1];

    if (Message == WM_DISPLAYCHANGE)
    {
        if (!GetWindowRect(hwnd, &Heard[Index]))
            SetRectEmpty(&Heard[Index]);
        Changes[Index]++;
        if (Index == 1)
            SetWindowPos(hwnd, NULL, Own.x, Own.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    return DefWindowProcW(hwnd, Message, wParam, lParam);
}

static DWORD WINAPI
WindowThread(PVOID Parameter)
{
    WNDCLASSW Class = { 0 };
    ULONG Index;
    MSG Message;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WindowDisplayMove";
    RegisterClassW(&Class);
    for (Index = 0; Index < 2; Index++)
    {
        Windows[Index] = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, Start[1].x + 100 + 300 * Index,
                                         Start[1].y + 100, 200, 150, NULL, NULL, Class.hInstance, NULL);
    }
    SetEvent(Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
    {
        if (Message.message == WM_APP)
            SetEvent(Idle);
        else
            DispatchMessageW(&Message);
    }
    DestroyWindow(Windows[0]);
    DestroyWindow(Windows[1]);
    return 0;
}

static BOOL
FindDisplays(void)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    ULONG Count = 0, Index, Slot;
    BOOL Primary;

    Device.cb = sizeof(Device);
    for (Index = 0; EnumDisplayDevicesW(NULL, Index, &Device, 0); Index++)
    {
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        if (++Count > 2)
            return FALSE;
        Primary = (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
        Slot = Primary ? 0 : 1;
        lstrcpynW(Names[Slot], Device.DeviceName, CCHDEVICENAME);
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsExW(Names[Slot], ENUM_CURRENT_SETTINGS, &Mode, 0))
            return FALSE;
        Start[Slot].x = Mode.dmPosition.x;
        Start[Slot].y = Mode.dmPosition.y;
        Widths[Slot] = Mode.dmPelsWidth;
        Heights[Slot] = Mode.dmPelsHeight;
    }
    return Count == 2 && Names[0][0] != 0 && Names[1][0] != 0;
}

static void
WaitForWindows(void)
{
    BOOL Posted = PostThreadMessageW(GetWindowThreadProcessId(Windows[0], NULL), WM_APP, 0, 0);

    ok(Posted, "The thread of the windows could not be asked: %lu\n", GetLastError());
    if (Posted)
        WaitForSingleObject(Idle, INFINITE);
}

static void
Place(LONG x, LONG y)
{
    DEVMODEW Mode;

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION;
    Mode.dmPosition.x = x;
    Mode.dmPosition.y = y;
    ok(ChangeDisplaySettingsExW(Names[1], &Mode, NULL, STORE, NULL) == DISP_CHANGE_SUCCESSFUL, "(%ld,%ld) was not stored\n", x, y);
    ok(ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL, "(%ld,%ld) was not applied\n", x, y);
    WaitForWindows();
}

static void
CheckPlace(PCSTR Name, PCSTR What, const RECT *Rect, LONG x, LONG y)
{
    ok(Rect->left == x && Rect->top == y && Rect->right == x + 200 && Rect->bottom == y + 150,
       "%s: %s is (%ld,%ld)-(%ld,%ld), not at (%ld,%ld)\n", Name, What, Rect->left, Rect->top, Rect->right, Rect->bottom, x, y);
}

static void
TestMove(PCSTR Name, LONG FromX, LONG FromY, LONG x, LONG y)
{
    RECT Rect = { 0 };
    ULONG Index;

    Place(FromX, FromY);
    for (Index = 0; Index < 2; Index++)
    {
        ok(SetWindowPos(Windows[Index], NULL, FromX + 100 + 300 * Index, FromY + 100, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE),
           "%s: window %lu could not be placed: %lu\n", Name, Index, GetLastError());
        Changes[Index] = 0;
    }
    Place(x, y);
    for (Index = 0; Index < 2; Index++)
        ok(Changes[Index] != 0, "%s: window %lu did not hear of the change\n", Name, Index);
    CheckPlace(Name, "the window that follows, on WM_DISPLAYCHANGE,", &Heard[0], x + 100, y + 100);
    ok(GetWindowRect(Windows[0], &Rect), "%s: the first window has no rectangle: %lu\n", Name, GetLastError());
    CheckPlace(Name, "the window that follows", &Rect, x + 100, y + 100);
    ok(GetWindowRect(Windows[1], &Rect), "%s: the second window has no rectangle: %lu\n", Name, GetLastError());
    CheckPlace(Name, "the window that takes its own place", &Rect, Own.x, Own.y);
}

START_TEST(WindowDisplayMove)
{
    POINTL First;
    HANDLE Thread = NULL;
    BOOL Posted;

    if (!FindDisplays())
    {
        skip("The test needs exactly two displays on the desktop\n");
        return;
    }
    First = Start[1];
    Own.x = 30;
    Own.y = 40;
    Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Idle = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Ready != NULL && Idle != NULL, "The events could not be created: %lu\n", GetLastError());
    if (Ready == NULL || Idle == NULL)
        goto Cleanup;
    Thread = CreateThread(NULL, 0, WindowThread, NULL, 0, NULL);
    ok(Thread != NULL, "The thread could not be created: %lu\n", GetLastError());
    if (Thread == NULL)
        goto Cleanup;
    WaitForSingleObject(Ready, INFINITE);
    ok(Windows[0] != NULL && Windows[1] != NULL, "The windows could not be created\n");
    if (Windows[0] == NULL || Windows[1] == NULL)
        goto Quit;

    TestMove("right to left", Widths[0], 0, -Widths[1], 0);
    TestMove("left to right", -Widths[1], 0, Widths[0], 0);
    TestMove("right to above", Widths[0], 0, 0, -Heights[1]);
    TestMove("above to below", 0, -Heights[1], 0, Heights[0]);

    Place(Start[1].x, Start[1].y);
    ok(FindDisplays() && Start[1].x == First.x && Start[1].y == First.y, "The second display did not go back to (%ld,%ld)\n", First.x, First.y);

Quit:
    Posted = PostThreadMessageW(GetThreadId(Thread), WM_QUIT, 0, 0);
    ok(Posted, "The thread of the windows could not be ended: %lu\n", GetLastError());
    if (Posted)
        WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);

Cleanup:
    if (Ready != NULL)
        CloseHandle(Ready);
    if (Idle != NULL)
        CloseHandle(Idle);
}
