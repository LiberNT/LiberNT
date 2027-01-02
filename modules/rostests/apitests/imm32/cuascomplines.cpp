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
static UINT s_cUpdates, s_cEnds, s_cTimers;
static BOOL s_bHoldTimers;
static MSG s_Timer;
static const WCHAR s_szText[] = L"aaaaaaaaaaaaaaaaaaaa";

static BOOL
IsCompositionWindow(HWND hwnd)
{
    static const WCHAR szPrefix[] = L"MSCTFIME Composition";
    WCHAR szClass[64];

    return GetClassNameW(hwnd, szClass, _countof(szClass)) && !wcsncmp(szClass, szPrefix, _countof(szPrefix) - 1);
}

static VOID
PumpMessages(VOID)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        if (s_bHoldTimers && msg.message == WM_TIMER && IsCompositionWindow(msg.hwnd))
        {
            s_Timer = msg;
            ++s_cTimers;
            return;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static BOOL
WaitForChange(const UINT *pcEvents, UINT cBefore)
{
    DWORD dwStart = GetTickCount();

    for (;;)
    {
        PumpMessages();
        if (*pcEvents != cBefore)
            return TRUE;
        if (GetTickCount() - dwStart > WAIT_TIME)
            return FALSE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    }
}

static BOOL CALLBACK
CollectWindow(HWND hwnd, LPARAM lParam)
{
    WINDOW_LIST *pList = (WINDOW_LIST *)lParam;

    if (!IsWindowVisible(hwnd) || !IsCompositionWindow(hwnd) || pList->Count == MAX_WINDOWS)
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

static VOID
CheckWindows(WINDOW_LIST *pList, const RECT *prcExpected, UINT cExpected)
{
    UINT i;

    ZeroMemory(pList, sizeof(*pList));
    EnumThreadWindows(GetCurrentThreadId(), CollectWindow, (LPARAM)pList);
    ok(HasRects(pList, prcExpected, cExpected), "Wrong composition windows\n");
    if (HasRects(pList, prcExpected, cExpected))
        return;
    for (i = 0; i < cExpected; ++i)
        trace("expected %s\n", wine_dbgstr_rect(&prcExpected[i]));
    for (i = 0; i < pList->Count; ++i)
        trace("found %s\n", wine_dbgstr_rect(&pList->arc[i]));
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
    else if (uMsg == WM_IME_ENDCOMPOSITION)
        ++s_cEnds;
    return lResult;
}

static VOID
Compose(LPCWSTR pszText, UINT cchText, UINT ichCaret)
{
    UINT cUpdates = s_cUpdates;
    WCHAR szText[_countof(s_szText)];

    lstrcpynW(szText, pszText, cchText + 1);
    g_pTip->fSetCaret = TRUE;
    g_pTip->cchCaret = ichCaret;
    ok_hr(g_pfnCompose(szText, TESTTIP_START), S_OK);
    ok(WaitForChange(&s_cUpdates, cUpdates), "No composition message\n");
}

static VOID
EndComposition(VOID)
{
    UINT cEnds = s_cEnds;
    WINDOW_LIST List;

    ok_hr(g_pfnCompose(NULL, TESTTIP_END), S_OK);
    ok(WaitForChange(&s_cEnds, cEnds), "No message for the end\n");
    CheckWindows(&List, NULL, 0);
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
        if (iStart >= 2 && iStart < pCase->cLines - 1 && xStart == pLines[iStart].x)
        {
            --iStart;
            xStart = pLines[iStart].x + pCase->acch[iStart] * s_cxChar;
        }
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

static VOID
TestLines(const LINES_CASE *pCase, UINT ichCaret)
{
    POINT aptLines[MAX_LINES], pt, ptArea;
    RECT arcExpected[3];
    UINT i, cWindows = 0, ichLine = 0;
    WINDOW_LIST List;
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

    Compose(s_szText, pCase->cchText, ichCaret);
    CheckWindows(&List, arcExpected, cWindows);

    for (i = 0; i <= pCase->cchText; ++i)
    {
        CheckExtent(i, i, aptLines, pCase);
        if (i < pCase->cchText)
            CheckExtent(i, i + 1, aptLines, pCase);
    }
    if (pCase->cchText > 4)
        CheckExtent(1, 4, aptLines, pCase);
    CheckExtent(0, pCase->cchText, aptLines, pCase);

    EndComposition();
}

static VOID
TestOutsideArea(VOID)
{
    static const LINES_CASE Case = { CFS_RECT, 0, 5, 1, 3, 0 };
    WINDOW_LIST List;
    POINT apt[4];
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
        Compose(s_szText, 3, 3);
        CheckWindows(&List, NULL, 0);
        EndComposition();
        winetest_pop_context();
    }
}

static BOOL
IsCaretShown(HWND hwnd, INT xCaret, INT cxCaret)
{
    COLORREF crCaret = ~GetSysColor(COLOR_WINDOW) & 0xFFFFFF;
    BOOL bShown = TRUE;
    HDC hdc = GetDC(hwnd);
    RECT rc;
    INT x, y;

    GetClientRect(hwnd, &rc);
    for (y = 0; y < rc.bottom && bShown; ++y)
    {
        for (x = xCaret; x < xCaret + cxCaret && bShown; ++x)
            bShown = (GetPixel(hdc, x, y) == crCaret);
    }
    ReleaseDC(hwnd, hdc);
    return bShown;
}

static HWND
ComposeSpaces(UINT ichCaret, INT *pxCaret, INT *pcxCaret)
{
    static const LINES_CASE Case = { CFS_RECT, 0, 10, 1, 3, 1, { 3 } };
    static const WCHAR szSpaces[] = L"   ";
    WINDOW_LIST List;
    HGDIOBJ hOldFont;
    SIZE Size;
    RECT rc;
    HDC hdc;

    SetForm(&Case);
    hdc = GetDC(s_hwnd);
    hOldFont = SelectObject(hdc, s_hFont);
    GetTextExtentPoint32W(hdc, szSpaces, 1, &Size);
    SelectObject(hdc, hOldFont);
    ReleaseDC(s_hwnd, hdc);
    *pxCaret = (ichCaret == 3) ? 3 * Size.cx : max((INT)ichCaret * Size.cx - 1, 0);
    *pcxCaret = ichCaret ? 2 : 1;
    SetRect(&rc, s_Form.ptCurrentPos.x, s_Form.ptCurrentPos.y,
            s_Form.ptCurrentPos.x + 3 * Size.cx + (ichCaret == 3 ? 2 : 0), s_Form.ptCurrentPos.y + s_cyChar + 2);

    Compose(szSpaces, 3, ichCaret);
    CheckWindows(&List, &rc, 1);
    return List.ahwnd[0];
}

static VOID
TestCaret(VOID)
{
    UINT uBlinkTime = GetCaretBlinkTime(), i, iStep;
    INT xCaret, cxCaret;
    HWND hwnd;

    ok(SetCaretBlinkTime(200), "Cannot set the blink time\n");
    for (i = 0; i <= 3; ++i)
    {
        UINT cTimers = s_cTimers;

        winetest_push_context("caret %u", i);
        s_bHoldTimers = TRUE;
        hwnd = ComposeSpaces(i, &xCaret, &cxCaret);
        ok(!IsCaretShown(hwnd, xCaret, cxCaret), "The caret is there from the start\n");
        ok(WaitForChange(&s_cTimers, cTimers), "No timer\n");
        for (iStep = 1; iStep <= 4 && s_cTimers != cTimers; ++iStep)
        {
            DispatchMessageW(&s_Timer);
            UpdateWindow(hwnd);
            ok(IsCaretShown(hwnd, xCaret, cxCaret) == (BOOL)(iStep % 2), "Wrong caret at %d after %u timers\n",
               xCaret, iStep);
        }
        s_bHoldTimers = FALSE;
        EndComposition();
        winetest_pop_context();
    }

    ok(SetCaretBlinkTime(INFINITE), "Cannot turn off blinking\n");
    for (i = 0; i <= 3; ++i)
    {
        winetest_push_context("no blinking, caret %u", i);
        hwnd = ComposeSpaces(i, &xCaret, &cxCaret);
        UpdateWindow(hwnd);
        ok(!IsCaretShown(hwnd, xCaret, cxCaret), "There is a caret at %d\n", xCaret);
        EndComposition();
        winetest_pop_context();
    }
    ok(SetCaretBlinkTime(uBlinkTime), "Cannot restore the blink time\n");
}

static BOOL
WaitForCaret(HWND hwnd, INT xCaret, INT cxCaret, BOOL bShown)
{
    DWORD dwStart = GetTickCount();

    while (IsCaretShown(hwnd, xCaret, cxCaret) != bShown)
    {
        if (GetTickCount() - dwStart > WAIT_TIME)
            return FALSE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
        PumpMessages();
    }
    return TRUE;
}

static VOID
RunBlinkTest(VOID)
{
    INT xCaret, cxCaret;
    HWND hwnd;

    if (GetCaretBlinkTime() == INFINITE)
    {
        skip("The caret does not blink\n");
        return;
    }
    hwnd = ComposeSpaces(3, &xCaret, &cxCaret);
    ok(WaitForCaret(hwnd, xCaret, cxCaret, TRUE), "No caret\n");
    ok(WaitForCaret(hwnd, xCaret, cxCaret, FALSE), "The caret stays\n");
    ok(WaitForCaret(hwnd, xCaret, cxCaret, TRUE), "No caret again\n");
    EndComposition();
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
        { CFS_RECT, 2, 5, 1, 19, 5, { 3, 5, 5, 5, 1 } },
        { CFS_RECT, 4, 5, 0, 3, 2, { 0, 3 } },
        { CFS_RECT, 4, 5, 0, 11, 4, { 0, 4, 4, 3 } },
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

static VOID
RunWithTextService(VOID (*pfnRun)(VOID))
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
        pfnRun();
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

START_TEST(cuascomplines)
{
    RunWithTextService(RunTests);
}

START_TEST(cuascaretblink)
{
    RunWithTextService(RunBlinkTest);
}
