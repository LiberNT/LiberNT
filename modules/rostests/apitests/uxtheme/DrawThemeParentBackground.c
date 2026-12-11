/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for DrawThemeParentBackground
 * PROGRAMMERS:     Giannis Adamopoulos
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <uxtheme.h>
#include <undocuser.h>
#include <msgtrace.h>
#include <user32testhelpers.h>

HWND hWnd1, hWnd2;

static int get_iwnd(HWND hWnd)
{
    if(hWnd == hWnd1) return 1;
    else if(hWnd == hWnd2) return 2;
    else return 0;
}

static LRESULT CALLBACK TestProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    int iwnd = get_iwnd(hwnd);

    if(message > WM_USER || !iwnd || message == WM_GETICON)
        return DefWindowProc(hwnd, message, wParam, lParam);

    RECORD_MESSAGE(iwnd, message, SENT, 0,0);
    return DefWindowProc(hwnd, message, wParam, lParam);
}

static void FlushMessages()
{
    MSG msg;

    while (PeekMessage( &msg, 0, 0, 0, PM_REMOVE ))
    {
        int iwnd = get_iwnd(msg.hwnd);
        if(iwnd && msg.message <= WM_USER)
            RECORD_MESSAGE(iwnd, msg.message, POST,0,0);
        DispatchMessageW( &msg );
    }
}

MSG_ENTRY draw_parent_chain[]={{1, WM_ERASEBKGND},
                               {1, WM_PRINTCLIENT},
                               {0,0}};

void Test_Messages()
{
    HDC hdc;
    RECT rc;

    RegisterSimpleClass(TestProc, L"testClass");

    hWnd1 = CreateWindowW(L"testClass", L"Test parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 200, 200, 0, NULL, NULL, NULL);
    ok (hWnd1 != NULL, "Expected CreateWindowW to succeed\n");

    hWnd2 = CreateWindowW(L"testClass", L"test window", WS_CHILD | WS_VISIBLE, 0, 0, 100, 100, hWnd1, NULL, NULL, NULL);
    ok (hWnd2 != NULL, "Expected CreateWindowW to succeed\n");

    FlushMessages();
    EMPTY_CACHE();

    hdc = GetDC(hWnd1);

    DrawThemeParentBackground(hWnd2, hdc, NULL);
    FlushMessages();
    COMPARE_CACHE(draw_parent_chain);

    DrawThemeParentBackground(hWnd1, hdc, NULL);
    FlushMessages();
    COMPARE_CACHE(empty_chain);

    ShowWindow(hWnd1, SW_SHOW);
    UpdateWindow(hWnd1);
    ShowWindow(hWnd2, SW_SHOW);
    UpdateWindow(hWnd2);

    FlushMessages();
    EMPTY_CACHE();

    DrawThemeParentBackground(hWnd2, NULL, NULL);
    FlushMessages();
    COMPARE_CACHE(empty_chain);

    DrawThemeParentBackground(hWnd1, NULL, NULL);
    FlushMessages();
    COMPARE_CACHE(empty_chain);

    DrawThemeParentBackground(hWnd2, hdc, NULL);
    FlushMessages();
    COMPARE_CACHE(draw_parent_chain);

    DrawThemeParentBackground(hWnd1, hdc, NULL);
    FlushMessages();
    COMPARE_CACHE(empty_chain);

    memset(&rc, 0, sizeof(rc));

    DrawThemeParentBackground(hWnd2, hdc, &rc);
    FlushMessages();
    COMPARE_CACHE(draw_parent_chain);

    DrawThemeParentBackground(hWnd1, hdc, &rc);
    FlushMessages();
    COMPARE_CACHE(empty_chain);
}

BOOL bGotException;

static LONG WINAPI VEHandler_1(PEXCEPTION_POINTERS ExceptionInfo)
{
    ok(FALSE, "VEHandler_1 called!\n");
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG WINAPI VEHandler_2(PEXCEPTION_POINTERS ExceptionInfo)
{
    bGotException = TRUE;
    return EXCEPTION_CONTINUE_SEARCH;
}

void Test_Params()
{
    HRESULT hr;
    HDC hdc;
    PVOID pVEH;

    bGotException = FALSE;

    pVEH = AddVectoredExceptionHandler(1, VEHandler_1);

    hr = DrawThemeParentBackground(NULL, NULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hr = DrawThemeParentBackground((HWND)(ULONG_PTR)0xdeaddeaddeaddeadULL, NULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hr = DrawThemeParentBackground(NULL, (HDC)(ULONG_PTR)0xdeaddeaddeaddeadULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hr = DrawThemeParentBackground((HWND)(ULONG_PTR)0xdeaddeaddeaddeadULL, (HDC)(ULONG_PTR)0xdeaddeaddeaddeadULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    RemoveVectoredExceptionHandler(pVEH);

    RegisterSimpleClass(DefWindowProcW, L"testClass2");

    hWnd1 = CreateWindowW(L"testClass2", L"Test parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 200, 200, 0, NULL, NULL, NULL);
    ok (hWnd1 != NULL, "Expected CreateWindowW to succeed\n");
    hWnd2 = CreateWindowW(L"testClass2", L"test window", WS_CHILD | WS_VISIBLE, 0, 0, 100, 100, hWnd1, NULL, NULL, NULL);
    ok (hWnd2 != NULL, "Expected CreateWindowW to succeed\n");

    ShowWindow(hWnd1, SW_SHOW);
    UpdateWindow(hWnd1);
    ShowWindow(hWnd2, SW_SHOW);
    UpdateWindow(hWnd2);

    hr = DrawThemeParentBackground(hWnd1, NULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hdc = GetDC(hWnd1);
    ok (hdc != NULL, "Expected GetDC to succeed\n");

    hr = DrawThemeParentBackground(NULL, hdc, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hr = DrawThemeParentBackground(hWnd1, hdc, NULL);
    ok (hr == S_OK, "Expected success got 0x%lx error\n", hr);

    hr = DrawThemeParentBackground(hWnd1, (HDC)(ULONG_PTR)0xdeaddeaddeaddeadULL, NULL);
    ok (hr == S_OK, "Expected success got 0x%lx error\n", hr);

    pVEH = AddVectoredExceptionHandler(1, VEHandler_2);
    hr = DrawThemeParentBackground(hWnd1, hdc, (RECT*)(ULONG_PTR)0xdeaddeaddeaddeadULL);
    ok (hr == E_POINTER, "Expected success got 0x%lx error\n", hr);
    RemoveVectoredExceptionHandler(pVEH);
    ok (bGotException == TRUE, "Excepted a handled exception\n");

    hr = DrawThemeParentBackground(hWnd2, NULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hr = DrawThemeParentBackground(hWnd2, hdc, NULL);
    if (IsThemeActive())
        ok (hr == S_FALSE, "Expected S_FALSE got 0x%lx error\n", hr);
    else
        skip("Theme not active\n");

    ReleaseDC(hWnd1, hdc);
    hdc = GetDC(hWnd2);
    ok (hdc != NULL, "Expected GetDC to succeed\n");

    hr = DrawThemeParentBackground(hWnd1, hdc, NULL);
    ok (hr == S_OK, "Expected success got 0x%lx error\n", hr);

    hr = DrawThemeParentBackground(hWnd2, hdc, NULL);
    if (IsThemeActive())
        ok (hr == S_FALSE, "Expected S_FALSE got 0x%lx error\n", hr);
    else
        skip("Theme not active\n");
    ReleaseDC(hWnd2, hdc);


}

static LRESULT CALLBACK SplitParentProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_ERASEBKGND || message == WM_PRINTCLIENT)
    {
        RECT Left = { 0, 0, 50, 200 }, Right = { 50, 0, 200, 200 };
        HBRUSH Red = CreateSolidBrush(RGB(255, 0, 0)), Blue = CreateSolidBrush(RGB(0, 0, 255));

        FillRect((HDC)wParam, &Left, Red);
        FillRect((HDC)wParam, &Right, Blue);
        DeleteObject(Red);
        DeleteObject(Blue);
        return 1;
    }
    return DefWindowProc(hwnd, message, wParam, lParam);
}

/* prc is the area to draw in the child's coordinates: the parent stays aligned with the child, whatever prc's origin */
static void Test_Offset()
{
    WNDCLASSW Class = { 0 };
    HWND Parent, Child;
    HDC Screen, Memory;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    RECT Area = { 5, 0, 15, 40 };

    Class.lpfnWndProc = SplitParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SplitParent";
    RegisterClassW(&Class);
    Parent = CreateWindowW(L"SplitParent", L"", WS_POPUP, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    Child = Parent ? CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE, 40, 20, 40, 40, Parent, NULL, NULL, NULL)
                   : NULL;
    ok(Child != NULL, "Expected the windows to be created\n");
    if (Child)
    {
        Screen = GetDC(NULL);
        Memory = CreateCompatibleDC(Screen);
        Bitmap = CreateCompatibleBitmap(Screen, 40, 40);
        Old = SelectObject(Memory, Bitmap);
        PatBlt(Memory, 0, 0, 40, 40, WHITENESS);
        ok(DrawThemeParentBackground(Child, Memory, &Area) == S_OK, "Expected success\n");
        ok(GetPixel(Memory, 7, 10) == RGB(255, 0, 0),
           "At child x 7 the parent background is 0x%06lx instead of the parent's red at its x 47\n",
           GetPixel(Memory, 7, 10));
        ok(GetPixel(Memory, 12, 10) == RGB(0, 0, 255),
           "At child x 12 the parent background is 0x%06lx instead of the parent's blue at its x 52\n",
           GetPixel(Memory, 12, 10));
        ok(GetPixel(Memory, 2, 10) == RGB(255, 255, 255), "Outside prc the parent drew 0x%06lx\n",
           GetPixel(Memory, 2, 10));
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
        DeleteDC(Memory);
        ReleaseDC(NULL, Screen);
    }
    if (Parent)
        DestroyWindow(Parent);
    UnregisterClassW(L"SplitParent", GetModuleHandleW(NULL));
}

START_TEST(DrawThemeParentBackground)
{
    Test_Messages();
    Test_Params();
    Test_Offset();
}
