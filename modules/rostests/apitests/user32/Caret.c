/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests when and where the caret is drawn
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PARENT_SIZE 120

static INT CountDarkPixels(HWND Parent)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), PARENT_SIZE, -PARENT_SIZE, 1, 32, BI_RGB } };
    DWORD *Bits = NULL;
    HDC Screen = GetDC(Parent), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (VOID **)&Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    INT Index, Count = 0;

    ok(BitBlt(Memory, 0, 0, PARENT_SIZE, PARENT_SIZE, Screen, 0, 0, SRCCOPY), "BitBlt failed\n");
    GdiFlush();
    for (Index = 0; Index < PARENT_SIZE * PARENT_SIZE; Index++)
    {
        if ((Bits[Index] & 0xFFFFFF) != 0xFFFFFF)
            Count++;
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(Parent, Screen);
    return Count;
}

static VOID TestCaret(HWND Parent, HWND Child, HRGN Region, BOOL Shown, INT Expected, INT Line)
{
    INT Count;

    ok_(__FILE__, Line)(SetWindowRgn(Child, NULL, TRUE), "SetWindowRgn failed\n");
    RedrawWindow(Parent, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    ok_(__FILE__, Line)(CreateCaret(Child, NULL, 4, 20), "CreateCaret failed\n");
    ok_(__FILE__, Line)(SetCaretPos(10, 10), "SetCaretPos failed\n");
    if (Shown)
        ok_(__FILE__, Line)(ShowCaret(Child), "ShowCaret failed\n");
    ok_(__FILE__, Line)(SetWindowRgn(Child, Region, TRUE), "SetWindowRgn failed\n");
    if (Shown)
        ok_(__FILE__, Line)(HideCaret(Child), "HideCaret failed\n");
    RedrawWindow(Parent, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Count = CountDarkPixels(Parent);
    ok_(__FILE__, Line)(Count == 0, "%d dark pixels before the caret is shown\n", Count);
    ok_(__FILE__, Line)(ShowCaret(Child), "ShowCaret failed\n");
    Count = CountDarkPixels(Parent);
    ok_(__FILE__, Line)(Count == Expected, "%d dark pixels, expected %d\n", Count, Expected);
    ok_(__FILE__, Line)(DestroyCaret(), "DestroyCaret failed\n");
    Count = CountDarkPixels(Parent);
    ok_(__FILE__, Line)(Count == 0, "%d dark pixels after the caret is gone\n", Count);
}

static VOID TestCaretState(HWND Child, BOOL Shown, INT Line)
{
    GUITHREADINFO Info = { sizeof(Info) };

    ok_(__FILE__, Line)(GetGUIThreadInfo(GetCurrentThreadId(), &Info), "GetGUIThreadInfo failed\n");
    ok_(__FILE__, Line)(Info.hwndCaret == Child, "the caret belongs to %p\n", Info.hwndCaret);
    ok_(__FILE__, Line)(!(Info.flags & GUI_CARETBLINKING) == !Shown, "flags are 0x%lx\n", Info.flags);
}

static VOID TestHideLevel(HWND Parent, HWND Child)
{
    PAINTSTRUCT Paint;

    ok(!ShowCaret(NULL), "ShowCaret worked without a caret\n");
    ok(!HideCaret(NULL), "HideCaret worked without a caret\n");
    ok(!ShowCaret(Child), "ShowCaret worked without a caret\n");
    ok(!HideCaret(Child), "HideCaret worked without a caret\n");

    ok(CreateCaret(Child, NULL, 4, 20), "CreateCaret failed\n");
    TestCaretState(Child, FALSE, __LINE__);
    ok(BeginPaint(Child, &Paint) != NULL, "BeginPaint failed\n");
    EndPaint(Child, &Paint);
    TestCaretState(Child, FALSE, __LINE__);
    ok(!ShowCaret(Parent), "ShowCaret worked with another window\n");
    TestCaretState(Child, FALSE, __LINE__);
    ok(ShowCaret(Child), "ShowCaret failed\n");
    TestCaretState(Child, TRUE, __LINE__);
    ok(ShowCaret(Child), "ShowCaret failed for a visible caret\n");
    TestCaretState(Child, TRUE, __LINE__);
    ok(BeginPaint(Child, &Paint) != NULL, "BeginPaint failed\n");
    TestCaretState(Child, FALSE, __LINE__);
    EndPaint(Child, &Paint);
    TestCaretState(Child, TRUE, __LINE__);

    ok(HideCaret(Child), "HideCaret failed\n");
    TestCaretState(Child, FALSE, __LINE__);
    ok(HideCaret(NULL), "HideCaret failed for a hidden caret\n");
    ok(HideCaret(Child), "HideCaret failed for a hidden caret\n");
    ok(ShowCaret(Child), "ShowCaret failed for a caret that stays hidden\n");
    TestCaretState(Child, FALSE, __LINE__);
    ok(ShowCaret(NULL), "ShowCaret failed for a caret that stays hidden\n");
    TestCaretState(Child, FALSE, __LINE__);
    ok(ShowCaret(Child), "ShowCaret failed\n");
    TestCaretState(Child, TRUE, __LINE__);

    ok(CreateCaret(Child, NULL, 4, 20), "CreateCaret failed\n");
    TestCaretState(Child, FALSE, __LINE__);
    ok(ShowCaret(Child), "ShowCaret failed\n");
    TestCaretState(Child, TRUE, __LINE__);
    ok(DestroyCaret(), "DestroyCaret failed\n");
    TestCaretState(NULL, FALSE, __LINE__);
}

START_TEST(Caret)
{
    WNDCLASSW Class = { 0 };
    HWND Parent, Child;
    UINT Style;
    INT Full;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"CaretTest";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    Class.style = CS_PARENTDC;
    Class.lpszClassName = L"CaretTestParentDc";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    for (Style = 0; Style < 4; Style++)
    {
        trace("style %u\n", Style);
        Parent = CreateWindowExW(WS_EX_TOPMOST, L"CaretTest", NULL,
                                 WS_POPUP | WS_VISIBLE | ((Style & 1) ? WS_CLIPCHILDREN : 0), 0, 0, PARENT_SIZE,
                                 PARENT_SIZE, NULL, NULL, Class.hInstance, NULL);
        Child = CreateWindowExW(0, (Style & 2) ? L"CaretTestParentDc" : L"CaretTest", NULL,
                                WS_CHILD | WS_VISIBLE, 20, 20, 80, 40, Parent, NULL, Class.hInstance, NULL);
        ok(Parent && Child, "CreateWindowExW failed with %lu\n", GetLastError());
        TestCaret(Parent, Child, NULL, FALSE, 4 * 20, __LINE__);
        /* The region does not clip a window that draws with the clipping of its parent */
        Full = (Style & 2) ? 4 * 20 : 0;
        TestCaret(Parent, Child, CreateRectRgn(0, 0, 80, 20), FALSE, Full ? Full : 4 * 10, __LINE__);
        TestCaret(Parent, Child, CreateRectRgn(0, 0, 80, 20), TRUE, Full ? Full : 4 * 10, __LINE__);
        TestCaret(Parent, Child, CreateRectRgn(40, 0, 80, 40), FALSE, Full, __LINE__);
        TestCaret(Parent, Child, CreateRectRgn(0, 0, 0, 0), FALSE, Full, __LINE__);
        TestCaret(Parent, Child, CreateRectRgn(0, 0, 0, 0), TRUE, Full, __LINE__);
        TestCaret(Parent, Child, NULL, TRUE, 4 * 20, __LINE__);
        TestHideLevel(Parent, Child);
        DestroyWindow(Parent);
    }
    UnregisterClassW(L"CaretTest", Class.hInstance);
    UnregisterClassW(L"CaretTestParentDc", Class.hInstance);
}
