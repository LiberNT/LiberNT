/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for SetWindowTheme
 * PROGRAMMERS:     Giannis Adamopoulos
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <uxtheme.h>
#include <ntstatus.h>

void TestParams(HWND hwnd)
{
    HRESULT hr;

    hr = SetWindowTheme(0, NULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hr = SetWindowTheme((HWND)(ULONG_PTR)0xdeaddeaddeaddeadULL, NULL, NULL);
    ok (hr == E_HANDLE, "Expected E_HANDLE got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, NULL, NULL);
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, L"none", L"none");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, NULL, L"none");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, L"none", NULL);
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    hr = SetWindowTheme(hwnd, L"", L"");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);
}

void TestTheme(HWND hwnd)
{
    HRESULT hr;
    HTHEME htheme1, htheme2;

    hr = SetWindowTheme(hwnd, NULL, NULL);
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    htheme1 = OpenThemeData(hwnd, L"Toolbar");
    if (IsThemeActive())
        ok (htheme1 != NULL, "OpenThemeData failed\n");
    else
        skip("Theme not active\n");

    hr = SetWindowTheme(hwnd, L"", L"");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    htheme2 = OpenThemeData(hwnd, L"Toolbar");
    ok (htheme2 == NULL, "Expected OpenThemeData to fail\n");

    hr = SetWindowTheme(hwnd, L"TrayNotify", L"");
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    htheme2 = OpenThemeData(hwnd, L"Toolbar");
    ok (htheme2 == NULL, "Expected OpenThemeData to fail\n");

    hr = SetWindowTheme(hwnd, L"TrayNotify", NULL);
    ok (hr == S_OK, "Expected S_OK got 0x%lx error\n", hr);

    htheme2 = OpenThemeData(hwnd, L"Toolbar");
    if (IsThemeActive())
    {
        ok (htheme2 != NULL, "OpenThemeData failed\n");
        ok(htheme1 != htheme2, "Expected different theme data\n");
    }
    else
    {
        skip("Theme not active\n");
    }
}

static volatile LONG FaultCount;

static LONG CALLBACK CountFaults(PEXCEPTION_POINTERS Info)
{
    if (Info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION)
        InterlockedIncrement(&FaultCount);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void TestUnthemedFrame(void)
{
    static const struct
    {
        UINT Message;
        WPARAM wParam;
        PCSTR Name;
    } Messages[] =
    {
        { WM_NCPAINT, 1, "WM_NCPAINT" },
        { WM_NCACTIVATE, FALSE, "WM_NCACTIVATE(FALSE)" },
        { WM_NCACTIVATE, TRUE, "WM_NCACTIVATE(TRUE)" },
    };
    PVOID Handler;
    RECT Rect;
    HWND hwnd;
    LRESULT Result;
    HRESULT hr;
    UINT i;

    hwnd = CreateWindowW(L"static", L"Unthemed", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 200, 0, NULL, NULL, NULL);
    ok(hwnd != NULL, "CreateWindowW failed, error %lu\n", GetLastError());
    if (!hwnd)
        return;

    Handler = AddVectoredExceptionHandler(TRUE, CountFaults);
    ok(Handler != NULL, "AddVectoredExceptionHandler failed\n");

    hr = SetWindowTheme(hwnd, L"", L"");
    ok(hr == S_OK, "SetWindowTheme returned 0x%lx\n", hr);
    ok(FaultCount == 0, "Turning the theme off raised %ld access violations\n", FaultCount);

    for (i = 0; i < ARRAYSIZE(Messages); i++)
    {
        InterlockedExchange(&FaultCount, 0);
        Result = DefWindowProcW(hwnd, Messages[i].Message, Messages[i].wParam, 0);
        ok(FaultCount == 0, "%s raised %ld access violations\n", Messages[i].Name, FaultCount);
        if (Messages[i].Message == WM_NCACTIVATE)
            ok(Result == TRUE, "%s returned %ld\n", Messages[i].Name, (LONG)Result);
    }

    InterlockedExchange(&FaultCount, 0);
    GetWindowRect(hwnd, &Rect);
    Result = DefWindowProcW(hwnd, WM_NCHITTEST, 0, MAKELPARAM((Rect.left + Rect.right) / 2, Rect.top + GetSystemMetrics(SM_CYCAPTION) / 2 + GetSystemMetrics(SM_CYFRAME)));
    ok(Result == HTCAPTION, "The caption answers hit test %ld\n", (LONG)Result);
    ok(FaultCount == 0, "WM_NCHITTEST raised %ld access violations\n", FaultCount);

    if (Handler)
        RemoveVectoredExceptionHandler(Handler);
    DestroyWindow(hwnd);
}

START_TEST(SetWindowTheme)
{
    HWND hwnd;

    hwnd = CreateWindowW(L"button", L"Test window", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 200, 200, 0, NULL, NULL, NULL);
    ok (hwnd != NULL, "Expected CreateWindowW to succeed\n");

    TestParams(hwnd);
    TestTheme(hwnd);

    DestroyWindow(hwnd);
    TestUnthemedFrame();
}
