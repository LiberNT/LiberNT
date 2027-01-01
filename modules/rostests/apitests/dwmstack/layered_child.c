/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A layered child window blends with its parent wherever it goes and whatever covers it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <dwmapi.h>
#include <tlhelp32.h>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 2
#endif

#define WHITE RGB(255, 255, 255)
#define GREEN RGB(0, 160, 0)
#define RED RGB(200, 0, 0)
#define BLUE RGB(0, 0, 200)

static UINT CompositionChanges;

static LRESULT CALLBACK
ColorProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_DWMCOMPOSITIONCHANGED)
        CompositionChanges++;
    if (Message == WM_ERASEBKGND)
    {
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));
        RECT Rect;

        GetClientRect(Window, &Rect);
        FillRect((HDC)WParam, &Rect, Brush);
        DeleteObject(Brush);
        return 1;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HWND
Create(HWND Parent, DWORD ExStyle, DWORD Style, COLORREF Color, LONG X, LONG Y, LONG Width, LONG Height)
{
    BOOL NoTransition = TRUE;
    HWND Window = CreateWindowExW(ExStyle, L"LiberNTLayeredChild", NULL, Style, X, Y, Width, Height, Parent, NULL,
                                  GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "No window: %lu\n", GetLastError());
    SetWindowLongPtrW(Window, GWLP_USERDATA, Color);
    if (!(Style & WS_CHILD))
        DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    return Window;
}

static COLORREF
Mix(COLORREF Above, COLORREF Beneath, LONG Alpha)
{
    return RGB((GetRValue(Above) * Alpha + GetRValue(Beneath) * (255 - Alpha)) / 255,
               (GetGValue(Above) * Alpha + GetGValue(Beneath) * (255 - Alpha)) / 255,
               (GetBValue(Above) * Alpha + GetBValue(Beneath) * (255 - Alpha)) / 255);
}

static BOOL
IsNear(COLORREF Left, COLORREF Right)
{
    return abs(GetRValue(Left) - GetRValue(Right)) <= 4 && abs(GetGValue(Left) - GetGValue(Right)) <= 4 &&
           abs(GetBValue(Left) - GetBValue(Right)) <= 4;
}

static void
Settle(HWND Parent)
{
    RedrawWindow(Parent, NULL, NULL, RDW_ERASENOW | RDW_UPDATENOW | RDW_ALLCHILDREN);
    DwmFlush();
    DwmFlush();
}

static void
Check(HWND Parent, LONG X, LONG Y, COLORREF Expected, PCSTR Step)
{
    POINT Point = { X, Y };
    COLORREF Color;
    HDC Screen;

    ClientToScreen(Parent, &Point);
    Screen = GetDC(NULL);
    Color = GetPixel(Screen, Point.x, Point.y);
    ReleaseDC(NULL, Screen);
    ok(IsNear(Color, Expected), "%s: the pixel at %ld,%ld is 0x%06lx instead of 0x%06lx\n", Step, X, Y, Color, Expected);
}

static void
CheckPrinted(HWND Parent, LONG X, LONG Y, COLORREF Expected, PCSTR Step)
{
    HDC Screen = GetDC(NULL);
    HDC Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 300, 200);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    COLORREF Color;

    ok(PrintWindow(Parent, Memory, PW_RENDERFULLCONTENT), "%s: PrintWindow failed: %lu\n", Step, GetLastError());
    Color = GetPixel(Memory, X, Y);
    ok(IsNear(Color, Expected), "%s: the printed pixel is 0x%06lx instead of 0x%06lx\n", Step, Color, Expected);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void
TestPlaces(DWORD ParentStyle)
{
    COLORREF Blend = Mix(RED, GREEN, 128);
    HWND Parent, Child, Above, Nested, Other;
    HRGN Region;

    Parent = Create(NULL, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, WS_POPUP | ParentStyle, GREEN, 200, 160,
                    300, 200);
    ShowWindow(Parent, SW_SHOWNOACTIVATE);
    Child = Create(Parent, WS_EX_LAYERED, WS_CHILD | WS_VISIBLE, RED, 20, 20, 60, 60);
    Settle(Parent);
    Check(Parent, 50, 50, GREEN, "no attributes");
    ok(SetLayeredWindowAttributes(Child, 0, 128, LWA_ALPHA), "No attributes: %lu\n", GetLastError());
    Settle(Parent);
    Check(Parent, 50, 50, Blend, "attributes");
    Check(Parent, 90, 50, GREEN, "beside it");
    CheckPrinted(Parent, 50, 50, Blend, "print");

    SetLayeredWindowAttributes(Child, 0, 64, LWA_ALPHA);
    Settle(Parent);
    Check(Parent, 50, 50, Mix(RED, GREEN, 64), "another alpha");
    SetLayeredWindowAttributes(Child, 0, 128, LWA_ALPHA);

    SetWindowPos(Child, NULL, 120, 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle(Parent);
    Check(Parent, 50, 50, GREEN, "moved away");
    Check(Parent, 150, 50, Blend, "moved");
    SetWindowPos(Child, NULL, 0, 0, 100, 100, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle(Parent);
    Check(Parent, 130, 30, Blend, "larger, old part");
    Check(Parent, 210, 110, Blend, "larger, new part");

    Above = Create(Parent, 0, WS_CHILD, BLUE, 150, 50, 30, 30);
    SetWindowPos(Above, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    Settle(Parent);
    Check(Parent, 160, 60, BLUE, "sibling above");
    Check(Parent, 130, 30, Blend, "beside the sibling above");
    SetWindowPos(Above, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Settle(Parent);
    Check(Parent, 160, 60, Mix(RED, BLUE, 128), "sibling beneath");
    DestroyWindow(Above);
    Settle(Parent);
    Check(Parent, 160, 60, Blend, "sibling gone");

    SetWindowPos(Child, NULL, 250, 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle(Parent);
    Check(Parent, 270, 50, Blend, "partly outside, inner part");
    Check(Parent, 320, 50, WHITE, "partly outside, outer part");
    SetWindowPos(Child, NULL, -50, 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(Child, NULL, 0, 0, 140, 100, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle(Parent);
    Check(Parent, 80, 50, Blend, "resized while partly outside");
    SetWindowPos(Child, NULL, 20, 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle(Parent);
    Check(Parent, 30, 50, Blend, "inside again, left part");
    Check(Parent, 150, 50, Blend, "inside again, right part");

    Nested = Create(Child, WS_EX_LAYERED, WS_CHILD | WS_VISIBLE, BLUE, 10, 10, 40, 40);
    SetLayeredWindowAttributes(Nested, 0, 128, LWA_ALPHA);
    Settle(Parent);
    Check(Parent, 50, 50, Mix(BLUE, Blend, 64), "nested");
    Check(Parent, 100, 50, Blend, "beside the nested one");
    DestroyWindow(Nested);
    Settle(Parent);
    Check(Parent, 50, 50, Blend, "nested one gone");

    Region = CreateRectRgn(0, 0, 20, 20);
    SetWindowRgn(Child, Region, TRUE);
    Settle(Parent);
    Check(Parent, 30, 30, Blend, "inside the region");
    Check(Parent, 60, 60, GREEN, "outside the region");
    SetWindowRgn(Child, NULL, TRUE);
    Settle(Parent);
    Check(Parent, 60, 60, Blend, "region gone");

    ShowWindow(Child, SW_HIDE);
    Settle(Parent);
    Check(Parent, 50, 50, GREEN, "hidden");
    ShowWindow(Child, SW_SHOWNA);
    Settle(Parent);
    Check(Parent, 50, 50, Blend, "shown");

    SetLayeredWindowAttributes(Child, RED, 0, LWA_COLORKEY);
    Settle(Parent);
    Check(Parent, 50, 50, GREEN, "color key");
    SetLayeredWindowAttributes(Child, 0, 128, LWA_ALPHA);

    Other = Create(NULL, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, WS_POPUP | ParentStyle, BLUE, 520, 160,
                   200, 200);
    ShowWindow(Other, SW_SHOWNOACTIVATE);
    ok(SetParent(Child, Other) == Parent, "SetParent failed: %lu\n", GetLastError());
    Settle(Parent);
    Settle(Other);
    Check(Parent, 50, 50, GREEN, "given to another parent");
    Check(Other, 50, 50, Mix(RED, BLUE, 128), "taken from another parent");
    ok(SetParent(Child, Parent) == Other, "SetParent failed: %lu\n", GetLastError());
    DestroyWindow(Other);
    Settle(Parent);
    Check(Parent, 50, 50, Blend, "given back");

    SetWindowLongW(Parent, GWL_EXSTYLE, GetWindowLongW(Parent, GWL_EXSTYLE) | WS_EX_LAYERED);
    SetLayeredWindowAttributes(Parent, 0, 128, LWA_ALPHA);
    Settle(Parent);
    Check(Parent, 50, 50, Mix(RED, Mix(GREEN, WHITE, 128), 64), "blended parent");
    CheckPrinted(Parent, 50, 50, Blend, "print of a blended parent");
    SetLayeredWindowAttributes(Parent, 0, 255, LWA_ALPHA);

    SetWindowLongW(Child, GWL_EXSTYLE, GetWindowLongW(Child, GWL_EXSTYLE) & ~WS_EX_LAYERED);
    RedrawWindow(Child, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
    Settle(Parent);
    Check(Parent, 50, 50, RED, "no longer layered");
    Check(Parent, 180, 50, GREEN, "beside the window that is no longer layered");
    DestroyWindow(Child);
    Settle(Parent);
    Check(Parent, 50, 50, GREEN, "destroyed");
    DestroyWindow(Parent);
    DwmFlush();
}

static void
GivePicture(HWND Window, COLORREF Color, BYTE Alpha)
{
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, Alpha, 0 };
    HDC Screen = GetDC(NULL);
    HDC Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 60, 60);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    HBRUSH Brush = CreateSolidBrush(Color);
    RECT Rect = { 0, 0, 60, 60 };
    SIZE Size = { 60, 60 };
    POINT Source = { 0, 0 };

    FillRect(Memory, &Rect, Brush);
    ok(UpdateLayeredWindow(Window, NULL, NULL, &Size, Memory, &Source, 0, &Blend, ULW_ALPHA), "No picture: %lu\n",
       GetLastError());
    DeleteObject(Brush);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void
TestPicture(void)
{
    HWND Parent, Child, Other;

    Parent = Create(NULL, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, WS_POPUP, GREEN, 200, 160, 300, 200);
    Other = Create(NULL, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, WS_POPUP, BLUE, 520, 160, 200, 200);
    ShowWindow(Parent, SW_SHOWNOACTIVATE);
    ShowWindow(Other, SW_SHOWNOACTIVATE);
    Child = Create(Parent, WS_EX_LAYERED, WS_CHILD | WS_VISIBLE, WHITE, 20, 20, 60, 60);
    GivePicture(Child, RED, 128);
    Settle(Parent);
    Check(Parent, 50, 50, Mix(RED, GREEN, 128), "picture");
    SetWindowPos(Child, NULL, 120, 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle(Parent);
    Check(Parent, 50, 50, GREEN, "picture moved away");
    Check(Parent, 150, 50, Mix(RED, GREEN, 128), "picture moved");
    RedrawWindow(Parent, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
    Settle(Parent);
    Check(Parent, 150, 50, Mix(RED, GREEN, 128), "picture after the parent painted");
    SetParent(Child, Other);
    Settle(Parent);
    Settle(Other);
    Check(Parent, 150, 50, GREEN, "picture gone to another parent");
    Check(Other, 150, 50, Mix(RED, BLUE, 128), "picture kept with another parent");
    GivePicture(Child, WHITE, 128);
    Settle(Other);
    Check(Other, 150, 50, Mix(WHITE, BLUE, 128), "another picture");
    DestroyWindow(Child);
    Settle(Other);
    Check(Other, 150, 50, BLUE, "picture destroyed");
    DestroyWindow(Other);
    DestroyWindow(Parent);
}

static HANDLE
OpenCompositor(void)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Session, Own = 0, Found = 0;
    BOOL More;

    ProcessIdToSessionId(GetCurrentProcessId(), &Own);
    for (More = Process32FirstW(Snapshot, &Entry); More && Found == 0; More = Process32NextW(Snapshot, &Entry))
    {
        if (_wcsicmp(Entry.szExeFile, L"dwm.exe") == 0 && ProcessIdToSessionId(Entry.th32ProcessID, &Session) && Session == Own)
            Found = Entry.th32ProcessID;
    }
    CloseHandle(Snapshot);
    return Found != 0 ? OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Found) : NULL;
}

static void
WaitForChanges(UINT Count)
{
    MSG Message;

    while (CompositionChanges < Count && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
}

static void
TestRestart(HWND Back)
{
    COLORREF Blend = Mix(RED, GREEN, 128);
    HWND Parent, Attributes, Moved, Given;
    HANDLE Compositor = OpenCompositor();

    if (Compositor == NULL)
    {
        skip("dwm.exe cannot be ended: %lu\n", GetLastError());
        return;
    }
    Parent = Create(Back, WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, WS_POPUP, GREEN, 200, 160, 300, 200);
    ShowWindow(Parent, SW_SHOWNOACTIVATE);
    Attributes = Create(Parent, WS_EX_LAYERED, WS_CHILD | WS_VISIBLE, RED, 20, 20, 60, 60);
    SetLayeredWindowAttributes(Attributes, 0, 128, LWA_ALPHA);
    Moved = Create(Parent, WS_EX_LAYERED, WS_CHILD | WS_VISIBLE, WHITE, 120, 20, 60, 60);
    GivePicture(Moved, RED, 128);
    Given = Create(Parent, WS_EX_LAYERED, WS_CHILD | WS_VISIBLE, WHITE, 20, 120, 60, 60);
    GivePicture(Given, RED, 128);
    Settle(Parent);
    Check(Parent, 50, 50, Blend, "attributes before the restart");
    Check(Parent, 150, 50, Blend, "picture before the restart");

    CompositionChanges = 0;
    ok(TerminateProcess(Compositor, 1), "TerminateProcess failed: %lu\n", GetLastError());
    WaitForSingleObject(Compositor, INFINITE);
    CloseHandle(Compositor);
    SetWindowPos(Moved, NULL, 220, 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    GivePicture(Given, BLUE, 128);
    /* One for the end of composition and one for its start, to each of the two top-level windows */
    WaitForChanges(4);
    Settle(Back);
    Settle(Parent);
    Check(Parent, 50, 50, Blend, "attributes after the restart");
    Check(Parent, 150, 50, GREEN, "picture moved away during the restart");
    Check(Parent, 250, 50, Blend, "picture moved during the restart");
    Check(Parent, 50, 150, Mix(BLUE, GREEN, 128), "picture given during the restart");
    DestroyWindow(Parent);
}

static HWND
Begin(void)
{
    WNDCLASSW Class = { 0 };
    BOOL Composed = FALSE;
    HWND Back;

    if (FAILED(DwmIsCompositionEnabled(&Composed)) || !Composed)
    {
        skip("There is no compositor\n");
        return NULL;
    }
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpfnWndProc = ColorProc;
    Class.lpszClassName = L"LiberNTLayeredChild";
    ok(RegisterClassW(&Class) != 0, "The class could not be registered: %lu\n", GetLastError());
    Back = Create(NULL, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, WS_POPUP, WHITE, 120, 100, 680, 320);
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    Settle(Back);
    return Back;
}

static void
End(HWND Back)
{
    DestroyWindow(Back);
    UnregisterClassW(L"LiberNTLayeredChild", GetModuleHandleW(NULL));
}

START_TEST(layered_child)
{
    HWND Back = Begin();

    if (Back == NULL)
        return;
    TestPlaces(0);
    TestPlaces(WS_CLIPCHILDREN);
    TestPicture();
    End(Back);
}

START_TEST(layered_child_restart)
{
    HWND Back = Begin();

    if (Back == NULL)
        return;
    TestRestart(Back);
    End(Back);
}
