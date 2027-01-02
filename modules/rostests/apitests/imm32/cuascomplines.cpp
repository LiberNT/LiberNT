/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lines, text extents and caret of the composition windows that msctfime shows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <ole2.h>
#include <msctf.h>
#include <imm.h>
#include <apitest.h>
#include "../msctf/testtip.h"

#define AREA_LEFT 30
#define AREA_TOP 40
#define AREA_HEIGHT 110
#define MAX_LINES 6
#define MAX_WINDOWS 8
#define WAIT_TIME 5000

typedef struct _LINES_CASE
{
    DWORD dwStyle;
    INT xChar;
    INT cAreaChars;
    INT cxSlack;
    UINT cchText;
    UINT cLines;
    UINT acch[MAX_LINES];
} LINES_CASE;

typedef struct _WINDOW_LIST
{
    UINT Count;
    HWND ahwnd[MAX_WINDOWS];
    RECT arc[MAX_WINDOWS];
} WINDOW_LIST;

static HWND s_hwnd;
static HFONT s_hFont;
static COMPOSITIONFORM s_Form;
static INT s_cxChar, s_cyChar;
static UINT s_cUpdates;
static const WCHAR s_szText[] = L"aaaaaaaaaaaaaaaaaaaa";

static VOID
PumpMessages(VOID)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static BOOL CALLBACK
CollectWindow(HWND hwnd, LPARAM lParam)
{
    static const WCHAR szPrefix[] = L"MSCTFIME Composition";
    WINDOW_LIST *pList = (WINDOW_LIST *)lParam;
    WCHAR szClass[64];

    GetClassNameW(hwnd, szClass, _countof(szClass));
    if (!IsWindowVisible(hwnd) || wcsncmp(szClass, szPrefix, _countof(szPrefix) - 1) || pList->Count == MAX_WINDOWS)
        return TRUE;
    pList->ahwnd[pList->Count] = hwnd;
    GetWindowRect(hwnd, &pList->arc[pList->Count]);
    MapWindowPoints(NULL, s_hwnd, (POINT *)&pList->arc[pList->Count], 2);
    pList->Count++;
    return TRUE;
}

static BOOL
HasRects(const WINDOW_LIST *pList, const RECT *prcExpected, UINT cExpected)
{
    UINT i, j;

    if (pList->Count != cExpected)
        return FALSE;
    for (i = 0; i < cExpected; ++i)
    {
        for (j = 0; j < pList->Count && !EqualRect(&pList->arc[j], &prcExpected[i]); ++j)
            ;
        if (j == pList->Count)
            return FALSE;
    }
    return TRUE;
}

static BOOL
WaitForWindows(WINDOW_LIST *pList, const RECT *prcExpected, UINT cExpected)
{
    DWORD dwStart = GetTickCount();

    for (;;)
    {
        PumpMessages();
        ZeroMemory(pList, sizeof(*pList));
        EnumThreadWindows(GetCurrentThreadId(), CollectWindow, (LPARAM)pList);
        if (HasRects(pList, prcExpected, cExpected))
            return TRUE;
        if (GetTickCount() - dwStart > WAIT_TIME)
            return FALSE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    }
}

static LRESULT CALLBACK
WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    LRESULT lResult;

    if (uMsg == WM_IME_STARTCOMPOSITION)
    {
        HIMC hIMC = ImmGetContext(hwnd);
        LOGFONTW lf;

        GetObjectW(s_hFont, sizeof(lf), &lf);
        ImmSetCompositionFontW(hIMC, &lf);
        ImmSetCompositionWindow(hIMC, &s_Form);
        ImmReleaseContext(hwnd, hIMC);
    }
    lResult = DefWindowProcW(hwnd, uMsg, wParam, lParam);
    if (uMsg == WM_IME_COMPOSITION)
        ++s_cUpdates;
    return lResult;
}

static HRESULT
Compose(UINT cchText, UINT ichCaret)
{
    WCHAR szText[_countof(s_szText)];

    lstrcpynW(szText, s_szText, cchText + 1);
    g_pTip->fSetCaret = TRUE;
    g_pTip->cchCaret = ichCaret;
    return g_pfnCompose(szText, TESTTIP_START);
}

static POINT
SetForm(const LINES_CASE *pCase)
{
    INT cxArea = pCase->cAreaChars * s_cxChar + pCase->cxSlack;
    INT xLeft = (pCase->dwStyle == CFS_RECT) ? AREA_LEFT : 0;
    POINT ptArea = { xLeft, AREA_TOP };

    s_Form.dwStyle = pCase->dwStyle;
    s_Form.ptCurrentPos.x = xLeft + pCase->xChar * s_cxChar;
    s_Form.ptCurrentPos.y = AREA_TOP + 10;
    SetRect(&s_Form.rcArea, xLeft, AREA_TOP, xLeft + cxArea, AREA_TOP + AREA_HEIGHT);
    SetWindowPos(s_hwnd, NULL, 0, 0, (pCase->dwStyle == CFS_RECT) ? 500 : cxArea, 300, SWP_NOMOVE | SWP_NOZORDER);
    return ptArea;
}

static VOID
CheckExtent(UINT ichStart, UINT ichEnd, const POINT *pLines, const LINES_CASE *pCase)
{
    UINT i, ichLine = 0, iStart = 0, iEnd = 0;
    INT xStart = 0, xEnd = 0;
    RECT rc, rcExpected;
    HRESULT hr;

    for (i = 0; i < pCase->cLines; ++i)
    {
        UINT ichNext = ichLine + pCase->acch[i];

        if (ichStart >= ichLine && (ichStart < ichNext || i == pCase->cLines - 1))
        {
            iStart = i;
            xStart = pLines[i].x + (ichStart - ichLine) * s_cxChar;
        }
        if (ichEnd > ichLine && ichEnd <= ichNext)
        {
            iEnd = i;
            xEnd = pLines[i].x + (ichEnd - ichLine) * s_cxChar;
        }
        ichLine = ichNext;
    }
    if (ichStart == ichEnd)
    {
        iEnd = iStart;
        xEnd = xStart;
    }
    SetRect(&rcExpected, min(xStart, xEnd), pLines[iStart].y, max(xStart, xEnd), pLines[iEnd].y + s_cyChar + 2);

    g_pTip->ichExtent = ichStart;
    g_pTip->cchExtent = ichEnd - ichStart;
    g_pTip->hrExtent = E_UNEXPECTED;
    hr = g_pfnCompose(NULL, TESTTIP_EXTENT);
    ok_hr(hr, S_OK);
    ok_hr(g_pTip->hrExtent, S_OK);
    rc = g_pTip->rcExtent;
    MapWindowPoints(NULL, s_hwnd, (POINT *)&rc, 2);
    ok(EqualRect(&rc, &rcExpected), "Characters %u to %u are at %s, expected %s\n", ichStart, ichEnd,
       wine_dbgstr_rect(&rc), wine_dbgstr_rect(&rcExpected));
}

static BOOL
IsBreakInsideWindow(UINT ich, const LINES_CASE *pCase)
{
    UINT i, ichLine = pCase->acch[0];

    for (i = 1; i + 2 < pCase->cLines; ++i)
    {
        ichLine += pCase->acch[i];
        if (ich == ichLine)
            return TRUE;
    }
    return FALSE;
}

static VOID
TestLines(const LINES_CASE *pCase, UINT ichCaret)
{
    POINT aptLines[MAX_LINES], pt, ptArea;
    RECT arcExpected[3];
    UINT i, cWindows = 0, ichLine = 0;
    WINDOW_LIST List;
    HRESULT hr;
    INT y;

    ptArea = SetForm(pCase);
    pt = s_Form.ptCurrentPos;
    y = pt.y;
    for (i = 0; i < pCase->cLines; ++i)
    {
        UINT ichNext = ichLine + pCase->acch[i];
        INT cx = pCase->acch[i] * s_cxChar;
        RECT rc;

        if ((ichCaret > ichLine || (ichCaret == 0 && pCase->acch[i] == 0)) && ichCaret == ichNext)
            cx += 2;
        aptLines[i].x = i ? ptArea.x : pt.x;
        aptLines[i].y = y;
        y += s_cyChar + (pCase->acch[i] ? 2 : 0);
        ichLine = ichNext;
        if (!pCase->acch[i])
            continue;
        SetRect(&rc, aptLines[i].x, aptLines[i].y, aptLines[i].x + cx, aptLines[i].y + s_cyChar + 2);
        if (i >= 2 && i < pCase->cLines - 1)
            UnionRect(&arcExpected[cWindows - 1], &arcExpected[cWindows - 1], &rc);
        else
            arcExpected[cWindows++] = rc;
    }

    hr = Compose(pCase->cchText, ichCaret);
    ok_hr(hr, S_OK);
    ok(WaitForWindows(&List, arcExpected, cWindows), "Wrong composition windows\n");
    if (!HasRects(&List, arcExpected, cWindows))
    {
        for (i = 0; i < cWindows; ++i)
            trace("expected %s\n", wine_dbgstr_rect(&arcExpected[i]));
        for (i = 0; i < List.Count; ++i)
            trace("found %s\n", wine_dbgstr_rect(&List.arc[i]));
    }

    for (i = 0; i <= pCase->cchText; ++i)
    {
        if (!IsBreakInsideWindow(i, pCase))
            CheckExtent(i, i, aptLines, pCase);
        if (i < pCase->cchText)
            CheckExtent(i, i + 1, aptLines, pCase);
    }
    if (pCase->cchText > 4)
        CheckExtent(1, 4, aptLines, pCase);
    CheckExtent(0, pCase->cchText, aptLines, pCase);

    hr = g_pfnCompose(NULL, TESTTIP_END);
    ok_hr(hr, S_OK);
    ok(WaitForWindows(&List, NULL, 0), "%u composition windows stay after the end\n", List.Count);
}

static VOID
TestOutsideArea(VOID)
{
    static const LINES_CASE Case = { CFS_RECT, 0, 5, 1, 3, 0 };
    WINDOW_LIST List;
    POINT apt[4];
    DWORD dwStart;
    UINT i;

    SetForm(&Case);
    apt[0].x = s_Form.rcArea.left - 1;
    apt[0].y = s_Form.rcArea.top;
    apt[1].x = s_Form.rcArea.left;
    apt[1].y = s_Form.rcArea.top - 1;
    apt[2].x = s_Form.rcArea.right;
    apt[2].y = s_Form.rcArea.top;
    apt[3].x = s_Form.rcArea.left;
    apt[3].y = s_Form.rcArea.bottom;
    for (i = 0; i < _countof(apt); ++i)
    {
        winetest_push_context("point %u", i);
        s_Form.ptCurrentPos = apt[i];
        s_cUpdates = 0;
        ok_hr(Compose(3, 3), S_OK);
        dwStart = GetTickCount();
        while (!s_cUpdates && GetTickCount() - dwStart <= WAIT_TIME)
        {
            MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
            PumpMessages();
        }
        ok(s_cUpdates != 0, "No composition message\n");
        ZeroMemory(&List, sizeof(List));
        EnumThreadWindows(GetCurrentThreadId(), CollectWindow, (LPARAM)&List);
        ok(List.Count == 0, "%u composition windows are visible\n", List.Count);
        ok_hr(g_pfnCompose(NULL, TESTTIP_END), S_OK);
        PumpMessages();
        winetest_pop_context();
    }
}

static BOOL
IsCaretShown(HDC hdcMemory, const DWORD *pBits, const RECT *prc, INT xCaret, INT cxCaret)
{
    INT cx = prc->right - prc->left, cy = prc->bottom - prc->top, x, y;
    HDC hdcScreen = GetDC(NULL);
    POINT pt = { prc->left, prc->top };
    BOOL bShown = TRUE;

    ClientToScreen(s_hwnd, &pt);
    BitBlt(hdcMemory, 0, 0, cx, cy, hdcScreen, pt.x, pt.y, SRCCOPY);
    GdiFlush();
    ReleaseDC(NULL, hdcScreen);
    for (y = 0; y < cy; ++y)
    {
        for (x = 0; x < cx; ++x)
        {
            BOOL bCaret = (x >= xCaret && x < xCaret + cxCaret);

            if (bCaret && (pBits[y * cx + x] & 0xFFFFFF) != (~GetSysColor(COLOR_WINDOW) & 0xFFFFFF))
                bShown = FALSE;
        }
    }
    return bShown;
}

static BOOL
WaitForCaret(HDC hdcMemory, const DWORD *pBits, const RECT *prc, INT xCaret, INT cxCaret, BOOL bShown)
{
    DWORD dwStart = GetTickCount();

    while (IsCaretShown(hdcMemory, pBits, prc, xCaret, cxCaret) != bShown)
    {
        if (GetTickCount() - dwStart > WAIT_TIME)
            return FALSE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
        PumpMessages();
    }
    return TRUE;
}

static VOID
TestCaret(VOID)
{
    static const LINES_CASE Case = { CFS_RECT, 0, 10, 1, 3, 1, { 3 } };
    static const WCHAR szSpaces[] = L"   ";
    INT cxSpace, i;
    SIZE Size;
    HDC hdc;

    if (GetCaretBlinkTime() == INFINITE)
    {
        skip("The caret does not blink\n");
        return;
    }
    SetForm(&Case);
    hdc = GetDC(s_hwnd);
    SelectObject(hdc, s_hFont);
    GetTextExtentPoint32W(hdc, szSpaces, 1, &Size);
    ReleaseDC(s_hwnd, hdc);
    cxSpace = Size.cx;

    for (i = 0; i <= 3; ++i)
    {
        BITMAPINFO bmi = { { sizeof(BITMAPINFOHEADER) } };
        INT xCaret = (i == 3) ? 3 * cxSpace : max(i * cxSpace - 1, 0), cxCaret = i ? 2 : 1;
        WINDOW_LIST List;
        HGDIOBJ hOldBitmap;
        HBITMAP hBitmap;
        DWORD *pBits;
        HDC hdcMemory;
        RECT rc;

        winetest_push_context("caret %d", i);
        SetRect(&rc, s_Form.ptCurrentPos.x, s_Form.ptCurrentPos.y,
                s_Form.ptCurrentPos.x + 3 * cxSpace + (i == 3 ? 2 : 0), s_Form.ptCurrentPos.y + s_cyChar + 2);
        bmi.bmiHeader.biWidth = rc.right - rc.left;
        bmi.bmiHeader.biHeight = rc.top - rc.bottom;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        hdcMemory = CreateCompatibleDC(NULL);
        hBitmap = CreateDIBSection(hdcMemory, &bmi, DIB_RGB_COLORS, (void **)&pBits, NULL, 0);
        hOldBitmap = SelectObject(hdcMemory, hBitmap);

        g_pTip->fSetCaret = TRUE;
        g_pTip->cchCaret = i;
        ok_hr(g_pfnCompose(szSpaces, TESTTIP_START), S_OK);
        ok(WaitForWindows(&List, &rc, 1), "Wrong composition windows\n");
        ok(WaitForCaret(hdcMemory, pBits, &rc, xCaret, cxCaret, TRUE), "No caret at %d\n", xCaret);
        ok(WaitForCaret(hdcMemory, pBits, &rc, xCaret, cxCaret, FALSE), "The caret at %d stays\n", xCaret);
        ok(WaitForCaret(hdcMemory, pBits, &rc, xCaret, cxCaret, TRUE), "No caret at %d again\n", xCaret);
        ok_hr(g_pfnCompose(NULL, TESTTIP_END), S_OK);
        ok(WaitForWindows(&List, NULL, 0), "%u composition windows stay after the end\n", List.Count);

        SelectObject(hdcMemory, hOldBitmap);
        DeleteObject(hBitmap);
        DeleteDC(hdcMemory);
        winetest_pop_context();
    }
}

static VOID
RunTests(VOID)
{
    static const LINES_CASE Cases[] =
    {
        { CFS_RECT, 0, 10, 1, 3, 1, { 3 } },
        { CFS_RECT, 2, 5, 1, 3, 1, { 3 } },
        { CFS_RECT, 2, 5, 0, 3, 2, { 2, 1 } },
        { CFS_RECT, 2, 5, 1, 8, 2, { 3, 5 } },
        { CFS_RECT, 2, 5, 1, 14, 4, { 3, 5, 5, 1 } },
        { CFS_RECT, 4, 5, 0, 3, 2, { 0, 3 } },
        { CFS_POINT, 2, 12, 1, 3, 1, { 3 } },
        { CFS_POINT, 9, 12, 1, 15, 2, { 3, 12 } },
        { CFS_POINT, 9, 12, 0, 15, 3, { 2, 11, 2 } },
        { CFS_FORCE_POSITION, 9, 12, 1, 15, 2, { 3, 12 } },
    };
    UINT i;

    for (i = 0; i < _countof(Cases); ++i)
    {
        UINT aichCaret[] = { 0, 1, Cases[i].acch[0], Cases[i].cchText }, j;

        for (j = 0; j < _countof(aichCaret); ++j)
        {
            winetest_push_context("case %u, caret %u", i, aichCaret[j]);
            TestLines(&Cases[i], aichCaret[j]);
            winetest_pop_context();
        }
    }
    TestOutsideArea();
    TestCaret();
}

START_TEST(cuascomplines)
{
    WNDCLASSW wc = { 0 };
    ITfThreadMgr *pThreadMgr = NULL;
    TfClientId tid;
    HGDIOBJ hOldFont;
    SIZE Size;
    HRESULT hr;
    HDC hdc;

    CoInitialize(NULL);
    if (!TestTip_Register())
    {
        skip("Cannot register the test text service; run as administrator\n");
        TestTip_Unregister();
        CoUninitialize();
        return;
    }

    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hbrBackground = (HBRUSH)GetStockObject(GRAY_BRUSH);
    wc.lpszClassName = L"cuascomplines";
    RegisterClassW(&wc);
    s_hFont = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, L"Arial");
    s_hwnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 60, 40, 500, 300, NULL, NULL,
                             wc.hInstance, NULL);
    hdc = GetDC(s_hwnd);
    hOldFont = SelectObject(hdc, s_hFont);
    GetTextExtentPoint32W(hdc, L"a", 1, &Size);
    SelectObject(hdc, hOldFont);
    ReleaseDC(s_hwnd, hdc);
    s_cxChar = Size.cx;
    s_cyChar = Size.cy;
    SetForegroundWindow(s_hwnd);
    SetFocus(s_hwnd);
    PumpMessages();

    hr = CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&pThreadMgr);
    ok_hr(hr, S_OK);
    if (pThreadMgr)
        pThreadMgr->Activate(&tid);
    TestTip_Activate();
    PumpMessages();

    if (g_pTip->tid && g_pfnCompose)
        RunTests();
    else
        skip("The test text service did not activate\n");

    DestroyWindow(s_hwnd);
    DeleteObject(s_hFont);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    TestTip_Deactivate();
    if (pThreadMgr)
    {
        pThreadMgr->Deactivate();
        pThreadMgr->Release();
    }
    TestTip_Unregister();
    CoUninitialize();
}
