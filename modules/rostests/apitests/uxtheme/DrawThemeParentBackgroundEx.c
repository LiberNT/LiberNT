/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests DrawThemeParentBackgroundEx
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

#define SURFACE_SIZE 300

typedef HRESULT (WINAPI *PDRAW_THEME_PARENT_BACKGROUND_EX)(HWND, HDC, DWORD, const RECT *);

typedef enum _PARENT_MODE
{
    ParentDefault,
    ParentErasePaints,
    ParentPrintPaints,
    ParentCtlColorBrush,
    ParentEraseReturnsTrue,
    ParentPrintReturnsZero,
} PARENT_MODE;

typedef struct _PARENT_LOG
{
    UINT Count;
    UINT Messages[8];
    LPARAM PrintFlags;
    POINT EraseOrigin;
    BOOL CtlColorDcMatches;
    BOOL CtlColorWindowMatches;
} PARENT_LOG;

static PDRAW_THEME_PARENT_BACKGROUND_EX pDrawThemeParentBackgroundEx;
static PARENT_MODE g_Mode;
static PARENT_LOG g_Log;
static BOOL g_InCall;
static HWND g_Parent;
static HWND g_Child;
static HDC g_Dc;

static void
LogMessage(UINT Msg)
{
    if (g_Log.Count < ARRAYSIZE(g_Log.Messages))
        g_Log.Messages[g_Log.Count] = Msg;
    g_Log.Count++;
}

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    RECT Rect;

    if (hWnd != g_Parent || !g_InCall)
        return DefWindowProcW(hWnd, Msg, wParam, lParam);

    switch (Msg)
    {
    case WM_ERASEBKGND:
        LogMessage(Msg);
        GetViewportOrgEx((HDC)wParam, &g_Log.EraseOrigin);
        if (g_Mode == ParentErasePaints)
        {
            GetClientRect(hWnd, &Rect);
            FillRect((HDC)wParam, &Rect, GetStockObject(BLACK_BRUSH));
            return TRUE;
        }
        if (g_Mode == ParentEraseReturnsTrue)
            return TRUE;
        break;

    case WM_PRINTCLIENT:
        LogMessage(Msg);
        g_Log.PrintFlags = lParam;
        if (g_Mode == ParentPrintPaints)
        {
            GetClientRect(hWnd, &Rect);
            FillRect((HDC)wParam, &Rect, GetStockObject(GRAY_BRUSH));
            return 0;
        }
        if (g_Mode == ParentPrintReturnsZero)
            return 0;
        break;

    case WM_CTLCOLORSTATIC:
        LogMessage(Msg);
        g_Log.CtlColorDcMatches = ((HDC)wParam == g_Dc);
        g_Log.CtlColorWindowMatches = ((HWND)lParam == g_Child);
        if (g_Mode == ParentCtlColorBrush)
            return (LRESULT)GetStockObject(DKGRAY_BRUSH);
        break;
    }

    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static HRESULT
CallEx(HWND hWnd, HDC hdc, DWORD Flags, const RECT *Rect)
{
    RECT All = { 0, 0, SURFACE_SIZE, SURFACE_SIZE };
    HRESULT hr;

    ZeroMemory(&g_Log, sizeof(g_Log));
    if (hdc)
        FillRect(hdc, &All, GetStockObject(WHITE_BRUSH));
    g_InCall = TRUE;
    hr = pDrawThemeParentBackgroundEx(hWnd, hdc, Flags, Rect);
    g_InCall = FALSE;
    return hr;
}

static void
TestParameters(HDC hdc)
{
    HRESULT hr;

    hr = CallEx(NULL, hdc, 0, NULL);
    ok(hr == E_HANDLE, "NULL window: hr = 0x%lx\n", hr);
    hr = CallEx((HWND)(ULONG_PTR)0xdeadbeef, hdc, 0, NULL);
    ok(hr == E_HANDLE, "Invalid window: hr = 0x%lx\n", hr);
    hr = CallEx(g_Child, NULL, 0, NULL);
    ok(hr == E_HANDLE, "NULL DC: hr = 0x%lx\n", hr);

    hr = CallEx(g_Parent, hdc, 0, NULL);
    ok(hr == S_OK, "Top-level window: hr = 0x%lx\n", hr);
    ok(g_Log.Count == 0, "Top-level window: %u messages sent\n", g_Log.Count);
    hr = CallEx(g_Parent, hdc, DTPB_USEERASEBKGND | DTPB_USECTLCOLORSTATIC, NULL);
    ok(hr == S_OK, "Top-level window with flags: hr = 0x%lx\n", hr);
    ok(g_Log.Count == 0, "Top-level window with flags: %u messages sent\n", g_Log.Count);
}

static void
TestResults(HDC hdc)
{
    static const struct
    {
        PARENT_MODE Mode;
        DWORD Flags;
        HRESULT Result;
        BOOL CtlColor;
        COLORREF Color;
    } Tests[] =
    {
        { ParentDefault, 0, S_FALSE, FALSE, RGB(255, 255, 255) },
        { ParentDefault, DTPB_WINDOWDC, S_FALSE, FALSE, RGB(255, 255, 255) },
        { ParentDefault, DTPB_USECTLCOLORSTATIC, S_OK, TRUE, CLR_INVALID },
        { ParentDefault, DTPB_USEERASEBKGND, S_FALSE, FALSE, RGB(255, 255, 255) },
        { ParentDefault, DTPB_USECTLCOLORSTATIC | DTPB_USEERASEBKGND, S_OK, TRUE, CLR_INVALID },
        { ParentDefault, 0x8, S_FALSE, FALSE, RGB(255, 255, 255) },
        { ParentDefault, 0x80000000, S_FALSE, FALSE, RGB(255, 255, 255) },
        { ParentErasePaints, 0, S_FALSE, FALSE, RGB(0, 0, 0) },
        { ParentErasePaints, DTPB_USECTLCOLORSTATIC, S_OK, TRUE, CLR_INVALID },
        { ParentErasePaints, DTPB_USEERASEBKGND, S_OK, FALSE, RGB(0, 0, 0) },
        { ParentErasePaints, DTPB_USECTLCOLORSTATIC | DTPB_USEERASEBKGND, S_OK, FALSE, RGB(0, 0, 0) },
        { ParentPrintPaints, 0, S_OK, FALSE, RGB(128, 128, 128) },
        { ParentPrintPaints, DTPB_USECTLCOLORSTATIC, S_OK, FALSE, RGB(128, 128, 128) },
        { ParentPrintPaints, DTPB_USEERASEBKGND, S_OK, FALSE, RGB(128, 128, 128) },
        { ParentCtlColorBrush, 0, S_FALSE, FALSE, RGB(255, 255, 255) },
        { ParentCtlColorBrush, DTPB_USECTLCOLORSTATIC, S_OK, TRUE, RGB(64, 64, 64) },
        { ParentCtlColorBrush, DTPB_USECTLCOLORSTATIC | DTPB_USEERASEBKGND, S_OK, TRUE, RGB(64, 64, 64) },
        { ParentEraseReturnsTrue, 0, S_FALSE, FALSE, RGB(255, 255, 255) },
        { ParentEraseReturnsTrue, DTPB_USEERASEBKGND, S_FALSE, FALSE, RGB(255, 255, 255) },
        { ParentEraseReturnsTrue, DTPB_USECTLCOLORSTATIC | DTPB_USEERASEBKGND, S_OK, TRUE, CLR_INVALID },
        { ParentPrintReturnsZero, 0, S_OK, FALSE, RGB(255, 255, 255) },
        { ParentPrintReturnsZero, DTPB_USECTLCOLORSTATIC, S_OK, FALSE, RGB(255, 255, 255) },
        { ParentPrintReturnsZero, DTPB_USEERASEBKGND, S_OK, FALSE, RGB(255, 255, 255) },
    };
    COLORREF Expected, Color;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        g_Mode = Tests[i].Mode;
        hr = CallEx(g_Child, hdc, Tests[i].Flags, NULL);
        ok(hr == Tests[i].Result, "%lu: hr = 0x%lx\n", i, hr);
        ok(g_Log.Count == (Tests[i].CtlColor ? 3u : 2u), "%lu: %u messages sent\n", i, g_Log.Count);
        ok(g_Log.Messages[0] == WM_ERASEBKGND, "%lu: first message 0x%x\n", i, g_Log.Messages[0]);
        ok(g_Log.Messages[1] == WM_PRINTCLIENT, "%lu: second message 0x%x\n", i, g_Log.Messages[1]);
        ok(g_Log.PrintFlags == PRF_CLIENT, "%lu: WM_PRINTCLIENT flags 0x%lx\n", i, (ULONG)g_Log.PrintFlags);
        if (Tests[i].CtlColor)
        {
            ok(g_Log.Messages[2] == WM_CTLCOLORSTATIC, "%lu: third message 0x%x\n", i, g_Log.Messages[2]);
            ok(g_Log.CtlColorDcMatches, "%lu: WM_CTLCOLORSTATIC has the wrong DC\n", i);
            ok(g_Log.CtlColorWindowMatches, "%lu: WM_CTLCOLORSTATIC has the wrong window\n", i);
        }

        Expected = (Tests[i].Color == CLR_INVALID) ? GetSysColor(COLOR_BTNFACE) : Tests[i].Color;
        Color = GetPixel(hdc, 50, 50);
        ok(Color == Expected, "%lu: pixel 0x%06lx, expected 0x%06lx\n", i, Color, Expected);
        if (Tests[i].CtlColor)
        {
            Color = GetPixel(hdc, 295, 5);
            ok(Color == Expected, "%lu: outer pixel 0x%06lx, expected 0x%06lx\n", i, Color, Expected);
        }
    }
}

static void
TestGeometry(HDC hdc)
{
    RECT Small = { 10, 10, 20, 20 };
    RECT WindowRect;
    POINT Client = { 0, 0 };
    HRESULT hr;

    GetWindowRect(g_Child, &WindowRect);
    MapWindowPoints(HWND_DESKTOP, g_Parent, (LPPOINT)&WindowRect, 2);
    MapWindowPoints(g_Child, g_Parent, &Client, 1);
    ok(Client.x != WindowRect.left, "The child has no border\n");

    g_Mode = ParentDefault;
    CallEx(g_Child, hdc, 0, NULL);
    ok(g_Log.EraseOrigin.x == -Client.x && g_Log.EraseOrigin.y == -Client.y,
       "Client DC origin %ld,%ld\n", g_Log.EraseOrigin.x, g_Log.EraseOrigin.y);

    CallEx(g_Child, hdc, DTPB_WINDOWDC, NULL);
    ok(g_Log.EraseOrigin.x == -WindowRect.left && g_Log.EraseOrigin.y == -WindowRect.top,
       "Window DC origin %ld,%ld\n", g_Log.EraseOrigin.x, g_Log.EraseOrigin.y);

    g_Mode = ParentCtlColorBrush;
    hr = CallEx(g_Child, hdc, DTPB_USECTLCOLORSTATIC, &Small);
    ok(hr == S_OK, "Rectangle: hr = 0x%lx\n", hr);
    ok(g_Log.EraseOrigin.x == -Client.x && g_Log.EraseOrigin.y == -Client.y,
       "Rectangle: DC origin %ld,%ld\n", g_Log.EraseOrigin.x, g_Log.EraseOrigin.y);
    ok(GetPixel(hdc, 15, 15) == RGB(64, 64, 64), "Rectangle: inner pixel 0x%06lx\n", GetPixel(hdc, 15, 15));
    ok(GetPixel(hdc, 50, 50) == RGB(255, 255, 255), "Rectangle: outer pixel 0x%06lx\n", GetPixel(hdc, 50, 50));
    ok(GetViewportOrgEx(hdc, &Client) && Client.x == 0 && Client.y == 0,
       "Rectangle: origin %ld,%ld after the call\n", Client.x, Client.y);

    g_Mode = ParentDefault;
    CallEx(g_Child, hdc, 0, NULL);
    ok(GetPixel(hdc, 50, 50) == RGB(255, 255, 255), "Clipping was not restored\n");
    hr = CallEx(g_Child, hdc, DTPB_USECTLCOLORSTATIC, NULL);
    ok(GetPixel(hdc, 50, 50) == GetSysColor(COLOR_BTNFACE), "Clipping was not restored\n");
}

START_TEST(DrawThemeParentBackgroundEx)
{
    WNDCLASSW Class = { 0 };
    HBITMAP Bitmap;
    HDC ScreenDc;

    pDrawThemeParentBackgroundEx = (PDRAW_THEME_PARENT_BACKGROUND_EX)
        GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), "DrawThemeParentBackgroundEx");
    ok(pDrawThemeParentBackgroundEx != NULL, "DrawThemeParentBackgroundEx is not exported\n");
    if (!pDrawThemeParentBackgroundEx)
        return;

    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DtpbExParent";
    RegisterClassW(&Class);
    g_Parent = CreateWindowW(L"DtpbExParent", L"Parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             100, 100, 300, 300, NULL, NULL, NULL, NULL);
    ok(g_Parent != NULL, "CreateWindowW failed\n");
    g_Child = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_BORDER,
                            20, 30, 100, 100, g_Parent, NULL, NULL, NULL);
    ok(g_Child != NULL, "CreateWindowW failed\n");

    ScreenDc = GetDC(NULL);
    g_Dc = CreateCompatibleDC(ScreenDc);
    Bitmap = CreateCompatibleBitmap(ScreenDc, SURFACE_SIZE, SURFACE_SIZE);
    SelectObject(g_Dc, Bitmap);
    ReleaseDC(NULL, ScreenDc);

    TestParameters(g_Dc);
    TestResults(g_Dc);
    TestGeometry(g_Dc);

    DeleteDC(g_Dc);
    DeleteObject(Bitmap);
    DestroyWindow(g_Parent);
    UnregisterClassW(L"DtpbExParent", GetModuleHandleW(NULL));
}
