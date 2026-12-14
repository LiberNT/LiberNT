/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how windows change their size when the caption, menu or border metrics change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winreg.h>

typedef struct _KIND
{
    PCSTR Name;
    DWORD Style;
    DWORD ExStyle;
    INT Show;
    BOOL Caption;
    BOOL Menu;
    BOOL Border;
} KIND;

static const KIND Kinds[] =
{
    { "overlapped", WS_OVERLAPPEDWINDOW, 0, SW_SHOWNOACTIVATE, TRUE, FALSE, TRUE },
    { "hidden", WS_OVERLAPPEDWINDOW, 0, SW_HIDE, TRUE, FALSE, TRUE },
    { "menu", WS_OVERLAPPEDWINDOW, 0, SW_SHOWNOACTIVATE, TRUE, TRUE, TRUE },
    { "tool", WS_OVERLAPPEDWINDOW, WS_EX_TOOLWINDOW, SW_SHOWNOACTIVATE, TRUE, FALSE, TRUE },
    { "scroll bars", WS_OVERLAPPEDWINDOW | WS_HSCROLL | WS_VSCROLL, 0, SW_SHOWNOACTIVATE, TRUE, FALSE, TRUE },
    { "caption only", WS_POPUP | WS_CAPTION, 0, SW_SHOWNOACTIVATE, TRUE, FALSE, TRUE },
    { "popup", WS_POPUP, 0, SW_SHOWNOACTIVATE, FALSE, FALSE, FALSE },
    { "popup with a border", WS_POPUP | WS_BORDER, 0, SW_SHOWNOACTIVATE, FALSE, FALSE, FALSE },
    { "popup with a sizing border", WS_POPUP | WS_THICKFRAME, 0, SW_SHOWNOACTIVATE, FALSE, FALSE, TRUE },
    { "child with a caption", WS_CHILD | WS_CAPTION, 0, SW_SHOWNOACTIVATE, TRUE, FALSE, TRUE },
    { "child with a sizing border", WS_CHILD | WS_THICKFRAME, 0, SW_SHOWNOACTIVATE, FALSE, FALSE, TRUE },
    { "maximized", WS_OVERLAPPEDWINDOW, 0, SW_SHOWMAXIMIZED, FALSE, FALSE, TRUE },
    { "minimized", WS_OVERLAPPEDWINDOW, 0, SW_SHOWMINNOACTIVE, TRUE, FALSE, FALSE },
};

typedef struct _STEP
{
    PCSTR Name;
    INT Caption;
    INT SmallCaption;
    INT Menu;
    INT Scroll;
    INT Border;
} STEP;

static const STEP Steps[] =
{
    { "the same metrics", 0, 0, 0, 0, 0 },
    { "a higher caption", 4, 0, 0, 0, 0 },
    { "a lower caption", -3, 0, 0, 0, 0 },
    { "a higher small caption", 0, 4, 0, 0, 0 },
    { "a higher menu", 0, 0, 6, 0, 0 },
    { "wider scroll bars", 0, 0, 0, 5, 0 },
    { "a wider border", 0, 0, 0, 0, 3 },
    { "all together", 4, 0, 6, 0, 3 },
};

static NONCLIENTMETRICSW Saved;

static VOID
HandleMessages(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static BOOL
SetMetrics(const STEP *Step)
{
    NONCLIENTMETRICSW Metrics = Saved;

    if (Step)
    {
        Metrics.iCaptionHeight += Step->Caption;
        Metrics.iSmCaptionHeight += Step->SmallCaption;
        Metrics.iMenuHeight += Step->Menu;
        Metrics.iScrollWidth += Step->Scroll;
        Metrics.iScrollHeight += Step->Scroll;
        Metrics.iBorderWidth += Step->Border;
    }
    return SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
}

static HWND
OpenWindow(const KIND *Kind, HWND Parent)
{
    HMENU Menu = NULL;
    HWND Window;

    if (Kind->Menu)
    {
        Menu = CreateMenu();
        ok(Menu != NULL, "The menu could not be created: %lu\n", GetLastError());
        if (!Menu)
            return NULL;
        ok(AppendMenuW(Menu, MF_STRING, 1, L"Item"), "The menu item could not be added: %lu\n", GetLastError());
    }
    Window = CreateWindowExW(Kind->ExStyle | WS_EX_NOACTIVATE, L"NcMetricsSize", L"Window", Kind->Style,
                             50, 50, 300, 200, (Kind->Style & WS_CHILD) ? Parent : NULL, Menu, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "The %s window could not be created: %lu\n", Kind->Name, GetLastError());
    if (Window)
        ShowWindow(Window, Kind->Show);
    else if (Menu)
        DestroyMenu(Menu);
    return Window;
}

static VOID
CheckRect(const KIND *Kind, PCSTR When, HWND Window, const RECT *Expected)
{
    RECT Rect = { 0 };

    ok(GetWindowRect(Window, &Rect), "The %s window is gone\n", Kind->Name);
    ok(EqualRect(&Rect, Expected), "%s, %s: the window is at (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", When,
       Kind->Name, Rect.left, Rect.top, Rect.right, Rect.bottom, Expected->left, Expected->top, Expected->right,
       Expected->bottom);
}

static VOID
TestStep(const STEP *Step, HWND Parent)
{
    HWND Windows[_countof(Kinds)] = { NULL };
    RECT Before[_countof(Kinds)] = { { 0 } }, Expected;
    BOOL Ready = TRUE;
    UINT i;

    for (i = 0; i < _countof(Kinds) && Ready; i++)
    {
        Windows[i] = OpenWindow(&Kinds[i], Parent);
        Ready = Windows[i] != NULL;
    }
    HandleMessages();
    for (i = 0; i < _countof(Kinds) && Ready; i++)
    {
        Ready = GetWindowRect(Windows[i], &Before[i]);
        ok(Ready, "The %s window has no size: %lu\n", Kinds[i].Name, GetLastError());
    }
    if (Ready)
    {
        Ready = SetMetrics(Step);
        ok(Ready, "%s: the metrics could not be changed: %lu\n", Step->Name, GetLastError());
    }
    if (!Ready)
        goto Cleanup;
    HandleMessages();
    for (i = 0; i < _countof(Kinds); i++)
    {
        Expected = Before[i];
        if (Kinds[i].Border)
            InflateRect(&Expected, Step->Border, Step->Border);
        if (Kinds[i].Caption)
            Expected.bottom += Step->Caption;
        if (Kinds[i].Menu)
            Expected.bottom += Step->Menu;
        CheckRect(&Kinds[i], Step->Name, Windows[i], &Expected);
    }
    ok(SetMetrics(NULL), "The metrics could not be restored: %lu\n", GetLastError());
    HandleMessages();
    for (i = 0; i < _countof(Kinds); i++)
    {
        if (Kinds[i].Show != SW_SHOWMAXIMIZED)
            CheckRect(&Kinds[i], "The metrics are restored", Windows[i], &Before[i]);
    }

Cleanup:
    for (i = 0; i < _countof(Kinds); i++)
    {
        if (Windows[i])
            DestroyWindow(Windows[i]);
    }
}

typedef struct _OWNER
{
    HWND Window;
    HANDLE Ready;
    HANDLE Resume;
    HANDLE Handled;
    HANDLE Finish;
} OWNER;

static DWORD WINAPI
OwnerThread(PVOID Parameter)
{
    OWNER *Owner = Parameter;

    Owner->Window = OpenWindow(&Kinds[0], NULL);
    HandleMessages();
    SetEvent(Owner->Ready);
    WaitForSingleObject(Owner->Resume, INFINITE);
    HandleMessages();
    SetEvent(Owner->Handled);
    WaitForSingleObject(Owner->Finish, INFINITE);
    if (Owner->Window)
        DestroyWindow(Owner->Window);
    return 0;
}

static VOID
CheckOtherThread(OWNER *Owner, const STEP *First, BOOL Restore)
{
    RECT Expected, Rect = { 0 };
    BOOL Changed, Known;

    Known = GetWindowRect(Owner->Window, &Expected);
    ok(Known, "The window of another thread has no size: %lu\n", GetLastError());
    if (!Known)
        return;
    Changed = SetMetrics(First);
    ok(Changed, "The metrics could not be changed: %lu\n", GetLastError());
    if (!Changed)
        return;
    if (Restore)
    {
        Changed = !SetMetrics(NULL);
        ok(!Changed, "The metrics could not be restored at once: %lu\n", GetLastError());
    }
    if (Restore && Changed)
        goto Cleanup;

    ok(SetEvent(Owner->Resume), "The thread could not be resumed: %lu\n", GetLastError());
    if (WaitForSingleObject(Owner->Handled, INFINITE) != WAIT_OBJECT_0)
    {
        ok(0, "The wait for the messages of the thread failed: %lu\n", GetLastError());
        goto Cleanup;
    }
    if (!Restore)
    {
        InflateRect(&Expected, First->Border, First->Border);
        Expected.bottom += First->Caption;
        CheckRect(&Kinds[0], "The window of another thread", Owner->Window, &Expected);
        goto Cleanup;
    }
    GetWindowRect(Owner->Window, &Rect);
    Expected.bottom -= First->Caption;
    if (broken(EqualRect(&Rect, &Expected)))
        trace("Windows 11 calculates the second change from the size before the first one\n");
    else
    {
        Expected.bottom += First->Caption;
        CheckRect(&Kinds[0], "Changed and restored before the window's thread reads its messages", Owner->Window, &Expected);
    }

Cleanup:
    if (Changed)
        ok(SetMetrics(NULL), "The metrics could not be restored: %lu\n", GetLastError());
}

static BOOL
TestOtherThread(const STEP *First, BOOL Restore)
{
    static OWNER Owner;
    HANDLE Thread = NULL;
    BOOL Joined = TRUE;

    ZeroMemory(&Owner, sizeof(Owner));
    Owner.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Owner.Resume = CreateEventW(NULL, TRUE, FALSE, NULL);
    Owner.Handled = CreateEventW(NULL, TRUE, FALSE, NULL);
    Owner.Finish = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Owner.Ready && Owner.Resume && Owner.Handled && Owner.Finish, "The events could not be created: %lu\n", GetLastError());
    if (Owner.Ready && Owner.Resume && Owner.Handled && Owner.Finish)
    {
        Thread = CreateThread(NULL, 0, OwnerThread, &Owner, 0, NULL);
        ok(Thread != NULL, "The thread could not be started: %lu\n", GetLastError());
    }
    if (Thread)
    {
        if (WaitForSingleObject(Owner.Ready, INFINITE) != WAIT_OBJECT_0)
            ok(0, "The wait for the window of the thread failed: %lu\n", GetLastError());
        else if (Owner.Window)
            CheckOtherThread(&Owner, First, Restore);
        SetEvent(Owner.Resume);
        SetEvent(Owner.Finish);
        Joined = WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0;
        ok(Joined, "The wait for the end of the thread failed: %lu\n", GetLastError());
        CloseHandle(Thread);
    }
    if (!Joined)
        return FALSE;
    if (Owner.Ready)
        CloseHandle(Owner.Ready);
    if (Owner.Resume)
        CloseHandle(Owner.Resume);
    if (Owner.Handled)
        CloseHandle(Owner.Handled);
    if (Owner.Finish)
        CloseHandle(Owner.Finish);
    return TRUE;
}

static
VOID
ReadStoredCaptionWidth(VOID)
{
    WCHAR Value[32];
    DWORD Size = sizeof(Value);
    LONG Width;
    HDC Dc;

    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop\\WindowMetrics", L"CaptionWidth", RRF_RT_REG_SZ, NULL,
                     Value, &Size) != ERROR_SUCCESS)
        return;
    Width = _wtol(Value);
    Dc = GetDC(NULL);
    if (Width)
        Saved.iCaptionWidth = Width < 0 ? MulDiv(-Width, GetDeviceCaps(Dc, LOGPIXELSX), 1440) : Width;
    ReleaseDC(NULL, Dc);
}

START_TEST(NcMetricsSize)
{
    WNDCLASSW Class = { 0 };
    HWND Parent;
    UINT i;

    Saved.cbSize = sizeof(Saved);
    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Saved), &Saved, 0), "The metrics could not be read: %lu\n",
       GetLastError());
    if (!Saved.iCaptionHeight)
        return;
    ReadStoredCaptionWidth();
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"NcMetricsSize";
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered: %lu\n", GetLastError());
    Parent = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, Class.lpszClassName, L"Parent", WS_POPUP | WS_VISIBLE,
                             10, 10, 500, 400, NULL, NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "The parent window could not be created: %lu\n", GetLastError());
    if (Parent)
    {
        for (i = 0; i < _countof(Steps); i++)
            TestStep(&Steps[i], Parent);
        DestroyWindow(Parent);
        if (TestOtherThread(&Steps[1], FALSE) && TestOtherThread(&Steps[7], FALSE))
            TestOtherThread(&Steps[1], TRUE);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
