/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the TSF LiberPy candidate UI layout, clamping, focus, and lifecycle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include "base/ctf/liberpy/ui.c"

static UINT Checks, Failures;
#define CHECK(e) do { \
    ++Checks; \
    if (!(e)) { \
        ++Failures; \
        fprintf(stderr, "%d: check failed: %s\n", __LINE__, #e); \
    } \
} while (0)

static LIBERPY_CAND_UI Ui;
static UINT Attempts, FailAt, Registered, CreatedWindows, DestroyedWindows, FontsCreated, FontsDeleted;
static BOOL Visible;
static INT PosX, PosY, Width, Height;
static UINT ClickedCount, LastClickedIndex;
static LONG_PTR WindowSlot;

HCURSOR WINAPI LoadCursorW(HINSTANCE Instance, PCWSTR Name) { (void)Instance; (void)Name; return NULL; }

ATOM WINAPI RegisterClassExW(const WNDCLASSEXW *Class)
{
    if (++Attempts == FailAt)
        return 0;
    CHECK(!wcscmp(Class->lpszClassName, LIBERPY_CAND_CLASS));
    ++Registered;
    return (ATOM)Registered;
}

BOOL WINAPI UnregisterClassW(PCWSTR Name, HINSTANCE Instance)
{
    (void)Instance;
    CHECK(Registered == 1 && !wcscmp(Name, LIBERPY_CAND_CLASS));
    if (Registered)
        --Registered;
    return TRUE;
}

HFONT WINAPI CreateFontIndirectW(const LOGFONTW *lf)
{
    (void)lf;
    ++FontsCreated;
    return (HFONT)(ULONG_PTR)(0x100 + FontsCreated);
}

BOOL WINAPI DeleteObject(HGDIOBJ obj)
{
    CHECK(obj != NULL);
    ++FontsDeleted;
    return TRUE;
}

HDC WINAPI GetDC(HWND Window) { (void)Window; return (HDC)&Ui; }
INT WINAPI ReleaseDC(HWND Window, HDC Dc) { (void)Window; (void)Dc; return 1; }
HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object) { (void)Dc; return Object; }
HGDIOBJ WINAPI GetStockObject(INT Id) { (void)Id; return NULL; }

BOOL WINAPI GetTextExtentPoint32W(HDC Dc, PCWSTR Text, INT Length, SIZE *Size)
{
    (void)Dc;
    Size->cx = 0;
    Size->cy = 20;
    for (INT i = 0; i < Length; ++i)
        Size->cx += Text[i] < 0x80 ? 8 : 16;
    return TRUE;
}

BOOL WINAPI IsWindow(HWND Window)
{
    return Window != NULL && Window == Ui.hwndCand;
}

HWND WINAPI CreateWindowExW(DWORD ExStyle, LPCWSTR ClassName, LPCWSTR WindowName, DWORD Style,
                            INT X, INT Y, INT W, INT H, HWND Parent, HMENU Menu, HINSTANCE Inst, LPVOID Param)
{
    (void)WindowName; (void)Style; (void)X; (void)Y; (void)W; (void)H;
    (void)Parent; (void)Menu; (void)Inst; (void)Param;
    CHECK((ExStyle & WS_EX_NOACTIVATE) != 0);
    CHECK((ExStyle & WS_EX_TOPMOST) != 0);
    CHECK((ExStyle & WS_EX_TOOLWINDOW) != 0);
    CHECK(!wcscmp(ClassName, LIBERPY_CAND_CLASS));
    ++CreatedWindows;
    return (HWND)&CreatedWindows;
}

BOOL WINAPI DestroyWindow(HWND Window)
{
    CHECK(Window == Ui.hwndCand);
    ++DestroyedWindows;
    Visible = FALSE;
    return TRUE;
}

LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, INT Index, LONG_PTR Value)
{
    LONG_PTR Old = WindowSlot;
    (void)Window;
    CHECK(Index == 0);
    WindowSlot = Value;
    return Old;
}

LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index)
{
    (void)Window;
    CHECK(Index == 0);
    return WindowSlot;
}

BOOL WINAPI GetClientRect(HWND Window, LPRECT Rect)
{
    (void)Window;
    Rect->left = 0;
    Rect->top = 0;
    Rect->right = Width;
    Rect->bottom = Height;
    return TRUE;
}

BOOL WINAPI PtInRect(const RECT *Rect, POINT pt)
{
    return pt.x >= Rect->left && pt.x < Rect->right && pt.y >= Rect->top && pt.y < Rect->bottom;
}

HMONITOR WINAPI MonitorFromPoint(POINT Point, DWORD Flags)
{
    (void)Point; (void)Flags;
    return (HMONITOR)&Ui;
}

BOOL WINAPI GetMonitorInfoW(HMONITOR Monitor, MONITORINFO *Info)
{
    (void)Monitor;
    Info->rcWork = (RECT){ 0, 0, 1024, 768 };
    return TRUE;
}

BOOL WINAPI SetWindowPos(HWND Window, HWND After, INT X, INT Y, INT Cx, INT Cy, UINT Flags)
{
    (void)After;
    CHECK(Window == Ui.hwndCand && (Flags & SWP_NOACTIVATE));
    PosX = X;
    PosY = Y;
    Width = Cx;
    Height = Cy;
    Visible = (Flags & SWP_SHOWWINDOW) != 0;
    return TRUE;
}

BOOL WINAPI ShowWindow(HWND Window, INT How)
{
    CHECK(Window == Ui.hwndCand);
    Visible = (How != SW_HIDE);
    return TRUE;
}

BOOL WINAPI InvalidateRect(HWND Window, const RECT *Rect, BOOL Erase)
{
    (void)Window; (void)Rect; (void)Erase;
    return TRUE;
}

BOOL WINAPI UpdateWindow(HWND Window)
{
    (void)Window;
    return TRUE;
}

LRESULT WINAPI DefWindowProcW(HWND Window, UINT Msg, WPARAM WParam, LPARAM LParam)
{
    (void)Window; (void)Msg; (void)WParam; (void)LParam;
    return 0;
}

static VOID OnSelect(PVOID UserData, UINT CandIndex)
{
    CHECK(UserData == &Ui);
    ++ClickedCount;
    LastClickedIndex = CandIndex;
}

static VOID TestAnchorValidation(VOID)
{
    RECT rcEmpty = { 0, 0, 0, 0 };
    RECT rcInvX = { 100, 100, 90, 120 };
    RECT rcZeroH = { 100, 100, 140, 100 };
    RECT rcCaret = { 100, 200, 100, 220 };
    RECT rcSpan = { 100, 200, 160, 220 };

    CHECK(!LiberPyUiIsValidAnchorRect(NULL));
    CHECK(!LiberPyUiIsValidAnchorRect(&rcEmpty));
    CHECK(!LiberPyUiIsValidAnchorRect(&rcInvX));
    CHECK(!LiberPyUiIsValidAnchorRect(&rcZeroH));
    CHECK(LiberPyUiIsValidAnchorRect(&rcCaret));
    CHECK(LiberPyUiIsValidAnchorRect(&rcSpan));
}

static VOID TestCandidateWindow(VOID)
{
    LIBERPY_CAND_SNAPSHOT Snap;
    LIBERPY_PAGE Page;
    RECT rcAnchor;
    INT SingleHeight;
    UINT i;

    ZeroMemory(&Snap, sizeof(Snap));
    Snap.bVisible = TRUE;
    wcscpy(Snap.szDisplay, L"ni'hao");
    Snap.uCandCount = LIBERPY_PAGE_SIZE;
    Snap.uPageStart = 0;
    Snap.uSelected = 0;
    Snap.uPageCount = LIBERPY_PAGE_SIZE;
    for (i = 0; i < LIBERPY_PAGE_SIZE; ++i)
        wcscpy(Snap.szCands[i], L"你");

    LiberPyUiInit(&Ui, NULL, OnSelect, &Ui);

    /* Empty or unready anchor keeps window hidden */
    rcAnchor = (RECT){ 0, 0, 0, 0 };
    CHECK(!LiberPyUiUpdate(&Ui, &Snap, &rcAnchor, TRUE, NULL));
    CHECK(!Visible && !Ui.bVisible && CreatedWindows == 0);

    CHECK(!LiberPyUiUpdate(&Ui, &Snap, &rcAnchor, FALSE, NULL));
    CHECK(!Visible && CreatedWindows == 0);

    /* Valid TSF anchor shows window directly below the text rect without activating */
    rcAnchor = (RECT){ 120, 200, 180, 220 };
    CHECK(LiberPyUiUpdate(&Ui, &Snap, &rcAnchor, TRUE, NULL));
    CHECK(Visible && Ui.bVisible && CreatedWindows == 1);
    CHECK(PosX == 120 && PosY == 224 && Width > 0 && Height > 0);
    SingleHeight = Height;

    /* Long candidates wrap into multiple rows within UI_CAND_MAX_WIDTH */
    for (i = 0; i < LIBERPY_PAGE_SIZE; ++i)
        wcscpy(Snap.szCands[i], L"操作系统");
    CHECK(LiberPyUiUpdate(&Ui, &Snap, &rcAnchor, TRUE, NULL));
    CHECK(Width <= UI_CAND_MAX_WIDTH && Height > SingleHeight);

    LayoutCandidatePage((HDC)&Ui, &Ui, &Snap, Width, &Page);
    CHECK(Page.Width == Width && Page.Height == Height && Page.Count == LIBERPY_PAGE_SIZE);
    for (i = 0; i < Page.Count; ++i)
    {
        const RECT *Rect = &Page.Items[i].Bounds;
        CHECK(Page.Items[i].Number[0] == (WCHAR)(L'1' + i));
        CHECK(Rect->left >= UI_CAND_PAD_X && Rect->right <= Width - UI_CAND_PAD_X);
        CHECK(Rect->bottom <= Height - UI_CAND_PAD_Y && Rect->right - Rect->left >= 80);
        CHECK(!i || Rect->left >= Page.Items[i - 1].Bounds.right || Rect->top >= Page.Items[i - 1].Bounds.bottom);
    }

    /* Clicking candidate item 2 triggers callback with absolute index and never activates */
    CHECK(CandWndProc(Ui.hwndCand, WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE);
    Snap.uPageStart = 9;
    Snap.uCandCount = 11;
    Snap.uPageCount = 2;
    CHECK(LiberPyUiUpdate(&Ui, &Snap, &rcAnchor, TRUE, NULL));
    LayoutCandidatePage((HDC)&Ui, &Ui, &Snap, Width, &Page);
    CHECK(Page.Count == 2 && Page.Items[0].Number[0] == L'1' && Page.Items[1].Number[0] == L'2');
    CandWndProc(Ui.hwndCand, WM_LBUTTONUP, 0,
                MAKELPARAM((Page.Items[1].Bounds.left + Page.Items[1].Bounds.right) / 2,
                           (Page.Items[1].Bounds.top + Page.Items[1].Bounds.bottom) / 2));
    CHECK(ClickedCount == 1 && LastClickedIndex == 10);

    /* Bottom-right corner flips above anchor line and clamps horizontally inside work area */
    rcAnchor = (RECT){ 980, 740, 1000, 760 };
    CHECK(LiberPyUiUpdate(&Ui, &Snap, &rcAnchor, TRUE, NULL));
    CHECK(PosX + Width <= 1024 - 8);
    CHECK(PosY + Height <= 768 - 8 && PosY < rcAnchor.top);

    /* Hide on focus loss, restore on refocus, clean destroy on deactivate */
    LiberPyUiHide(&Ui);
    CHECK(!Visible && !Ui.bVisible);
    CHECK(LiberPyUiUpdate(&Ui, &Snap, &rcAnchor, TRUE, NULL));
    CHECK(Visible && Ui.bVisible);

    LiberPyUiDestroy(&Ui);
    CHECK(!Visible && !Ui.bVisible && Ui.hwndCand == NULL);
    CHECK(DestroyedWindows == 1);
    CHECK(FontsCreated == FontsDeleted && FontsCreated == 3);
}

int main(void)
{
    FailAt = 1;
    Attempts = Registered = 0;
    CHECK(!LiberPyUiRegisterClass(NULL));
    CHECK(!Registered);

    FailAt = 0;
    Attempts = Registered = 0;
    CHECK(LiberPyUiRegisterClass(NULL));
    CHECK(Registered == 1);
    LiberPyUiUnregisterClass(NULL);
    CHECK(!Registered);

    TestAnchorValidation();
    TestCandidateWindow();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
