/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a window which paints without a pause, or twice in a row, reaches the screen
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include "precomp.h"

#define WINDOW_CX 120
#define WINDOW_CY 80
#define FIRST_COLOR RGB(230, 120, 0)
#define SECOND_COLOR RGB(0, 120, 230)
#define SHOW_LIMIT_MS 5000
#define THREAD_LIMIT_MS 30000
#define TWICE_ROUNDS 5

typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);

typedef struct _REPAINT_CASE
{
    PCSTR Name;
    DWORD PaintMs;
    BOOL InsidePaint;
    BOOL AfterPaint;
} REPAINT_CASE;

typedef struct _PAINTING_THREAD
{
    HANDLE Ready;
    HWND Window;
    DWORD Error;
} PAINTING_THREAD;

static const REPAINT_CASE *Case;
static volatile LONG Color;
static volatile LONG Paints;
static volatile LONG PaintFailures;
static BOOL ReadInPaint;
static COLORREF PixelInPaint;

static COLORREF
ScreenPixel(POINT Point)
{
    HDC Screen = GetDC(NULL);
    COLORREF Pixel;

    if (Screen == NULL)
        return CLR_INVALID;
    Pixel = GetPixel(Screen, Point.x, Point.y);
    ReleaseDC(NULL, Screen);
    return Pixel;
}

static BOOL
PaintWindow(HWND Window)
{
    POINT Point = { WINDOW_CX / 2, WINDOW_CY / 2 };
    PAINTSTRUCT Paint;
    HBRUSH Brush;
    RECT Client;
    BOOL Painted;

    if (BeginPaint(Window, &Paint) == NULL)
        return FALSE;
    Brush = CreateSolidBrush(Color);
    InterlockedIncrement(&Paints);
    Painted = Brush != NULL && GetClientRect(Window, &Client) && FillRect(Paint.hdc, &Client, Brush);
    if (Brush != NULL)
        DeleteObject(Brush);
    if (ReadInPaint)
    {
        GdiFlush();
        PixelInPaint = ClientToScreen(Window, &Point) ? ScreenPixel(Point) : CLR_INVALID;
    }
    if (Case->PaintMs != 0)
        Sleep(Case->PaintMs);
    if (Case->InsidePaint && !InvalidateRect(Window, NULL, FALSE))
        Painted = FALSE;
    if (!EndPaint(Window, &Paint))
        Painted = FALSE;
    if (Case->AfterPaint && !InvalidateRect(Window, NULL, FALSE))
        Painted = FALSE;
    return Painted;
}

static LRESULT CALLBACK
RepaintingProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    switch (Message)
    {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            if (!PaintWindow(Window))
                InterlockedIncrement(&PaintFailures);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
CreateRepaintingWindow(void)
{
    return CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"RepaintingWindow", L"", WS_POPUP,
                           200, 160, WINDOW_CX, WINDOW_CY, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

static DWORD WINAPI
PaintingThread(PVOID Parameter)
{
    PAINTING_THREAD *Painting = Parameter;
    MSG Message;

    Painting->Window = CreateRepaintingWindow();
    Painting->Error = GetLastError();
    SetEvent(Painting->Ready);
    if (Painting->Window == NULL)
        return 0;
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

static BOOL
WaitForColor(POINT Point, COLORREF Expected)
{
    ULONGLONG Start = GetTickCount64();

    do
    {
        if (ScreenPixel(Point) == Expected)
            return TRUE;
        Sleep(50);
    } while (GetTickCount64() - Start < SHOW_LIMIT_MS);
    return FALSE;
}

static void
TestPictures(const REPAINT_CASE *Test, HWND Window)
{
    POINT Point = { WINDOW_CX / 2, WINDOW_CY / 2 };
    COLORREF Before;
    BOOL Ready, Shown;

    Ready = ClientToScreen(Window, &Point);
    ok(Ready, "%s: ClientToScreen failed\n", Test->Name);
    if (!Ready)
        return;
    Before = ScreenPixel(Point);
    Ready = Before != CLR_INVALID && Before != FIRST_COLOR && Before != SECOND_COLOR;
    ok(Ready, "%s: the screen shows 0x%06lx before the window\n", Test->Name, Before);
    if (!Ready)
        return;

    ShowWindow(Window, SW_SHOWNOACTIVATE);
    Ready = IsWindowVisible(Window);
    ok(Ready, "%s: ShowWindow did not show the window\n", Test->Name);
    if (!Ready)
        return;
    Shown = WaitForColor(Point, FIRST_COLOR);
    ok(Paints > 0, "%s: the window did not paint\n", Test->Name);
    ok(Shown, "%s: not on the screen after %ld paints\n", Test->Name, Paints);

    InterlockedExchange(&Paints, 0);
    InterlockedExchange(&Color, SECOND_COLOR);
    Ready = InvalidateRect(Window, NULL, FALSE);
    ok(Ready, "%s: InvalidateRect failed\n", Test->Name);
    if (!Ready)
        return;
    Shown = WaitForColor(Point, SECOND_COLOR);
    ok(Paints > 0, "%s: the window did not paint again\n", Test->Name);
    ok(Shown, "%s: the new picture is not on the screen after %ld paints\n", Test->Name, Paints);
}

static BOOL
TestCase(const REPAINT_CASE *Test)
{
    PAINTING_THREAD Painting = { 0 };
    HANDLE Thread;
    DWORD Wait;

    Case = Test;
    Color = FIRST_COLOR;
    Paints = PaintFailures = 0;
    Painting.Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Painting.Ready != NULL, "%s: CreateEventW failed, error %lu\n", Test->Name, GetLastError());
    if (Painting.Ready == NULL)
        return TRUE;
    Thread = CreateThread(NULL, 0, PaintingThread, &Painting, 0, NULL);
    ok(Thread != NULL, "%s: CreateThread failed, error %lu\n", Test->Name, GetLastError());
    if (Thread == NULL)
    {
        CloseHandle(Painting.Ready);
        return TRUE;
    }
    WaitForSingleObject(Painting.Ready, INFINITE);
    CloseHandle(Painting.Ready);
    ok(Painting.Window != NULL, "%s: CreateWindowExW failed, error %lu\n", Test->Name, Painting.Error);
    if (Painting.Window != NULL)
    {
        TestPictures(Test, Painting.Window);
        ok(PaintFailures == 0, "%s: %ld paints failed\n", Test->Name, PaintFailures);
        ok(PostMessageW(Painting.Window, WM_CLOSE, 0, 0), "%s: PostMessageW failed, error %lu\n", Test->Name,
           GetLastError());
    }
    Wait = WaitForSingleObject(Thread, THREAD_LIMIT_MS);
    ok(Wait == WAIT_OBJECT_0, "%s: the painting thread did not end, wait %lu\n", Test->Name, Wait);
    CloseHandle(Thread);
    return Wait == WAIT_OBJECT_0;
}

static BOOL
PaintTwice(HWND Window, COLORREF NewColor, BOOL Read)
{
    static const RECT Corner = { 0, 0, 10, 10 };
    BOOL Painted;

    Color = NewColor;
    Paints = PaintFailures = 0;
    PixelInPaint = CLR_INVALID;
    ReadInPaint = Read;
    Painted = RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    ReadInPaint = FALSE;
    Painted = Painted && RedrawWindow(Window, &Corner, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    Painted = Painted && Paints == 2 && PaintFailures == 0 && (!Read || PixelInPaint != CLR_INVALID);
    ok(Painted, "%ld paints instead of 2, %ld failed, the screen read 0x%06lx\n", Paints, PaintFailures, PixelInPaint);
    return Painted;
}

static BOOL
TestPaintTwice(HWND Window)
{
    POINT Point = { WINDOW_CX / 2, WINDOW_CY / 2 };
    COLORREF Before;
    BOOL Ready, First, Second;

    Ready = ClientToScreen(Window, &Point);
    ok(Ready, "ClientToScreen failed\n");
    if (!Ready)
        return FALSE;
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    Before = ScreenPixel(Point);
    Ready = IsWindowVisible(Window) && Before != CLR_INVALID && Before != FIRST_COLOR && Before != SECOND_COLOR;
    ok(Ready, "the screen shows 0x%06lx before the first paint\n", Before);
    if (!Ready || !PaintTwice(Window, FIRST_COLOR, FALSE))
        return FALSE;
    First = WaitForColor(Point, FIRST_COLOR);
    ok(First, "a small paint hid the first picture\n");
    if (!PaintTwice(Window, SECOND_COLOR, TRUE))
        return FALSE;
    Second = WaitForColor(Point, SECOND_COLOR);
    ok(Second, "a small paint hid the next picture\n");
    return First && Second;
}

static BOOL
CompositionEnabled(void)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_IS_COMPOSITION_ENABLED IsEnabled;
    BOOL Enabled = FALSE;

    if (DwmApi == NULL)
        return FALSE;
    IsEnabled = (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled");
    if (IsEnabled == NULL || FAILED(IsEnabled(&Enabled)))
        Enabled = FALSE;
    FreeLibrary(DwmApi);
    return Enabled;
}

START_TEST(RepaintingWindow)
{
    static const REPAINT_CASE Cases[] =
    {
        { "one paint", 0, FALSE, FALSE },
        { "invalidated after EndPaint", 0, FALSE, TRUE },
        { "invalidated before EndPaint", 0, TRUE, FALSE },
        { "invalidated before EndPaint, 15 ms paints", 15, TRUE, FALSE },
        { "invalidated before EndPaint, 300 ms paints", 300, TRUE, FALSE },
    };
    WNDCLASSW Class = { 0 };
    BOOL Registered, Passed = TRUE;
    HWND Window;
    MSG Message;
    UINT Index;

    if (!CompositionEnabled())
    {
        skip("Desktop composition is off\n");
        return;
    }
    Class.lpfnWndProc = RepaintingProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"RepaintingWindow";
    Registered = RegisterClassW(&Class) != 0;
    ok(Registered, "RegisterClassW failed, error %lu\n", GetLastError());
    if (!Registered)
        return;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        if (!TestCase(&Cases[Index]))
            return;
    }
    Case = &Cases[0];
    for (Index = 0; Index < TWICE_ROUNDS && Passed; Index++)
    {
        Window = CreateRepaintingWindow();
        ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
        if (Window == NULL)
            break;
        Passed = TestPaintTwice(Window);
        ok(DestroyWindow(Window), "DestroyWindow failed, error %lu\n", GetLastError());
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(UnregisterClassW(L"RepaintingWindow", Class.hInstance), "UnregisterClassW failed, error %lu\n", GetLastError());
}
