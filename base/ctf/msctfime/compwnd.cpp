/*
 * PROJECT:     LiberNT msctfime.ime
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Composition window of the IME UI
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "msctfime.h"

#define COMPWND_CLASS L"MSCTFIME CompositionString"

static ATOM s_CompWndAtom = 0;

#define CARET_TIMER_ID 1

CCompositionWindow::CCompositionWindow(HWND hwndUI)
    : m_hwndUI(hwndUI)
    , m_hwndTarget(NULL)
    , m_hwndCaret(NULL)
    , m_hFont(NULL)
    , m_pLines(NULL)
    , m_pcxText(NULL)
    , m_cLines(0)
    , m_cyText(0)
    , m_bFirstLineEmpty(FALSE)
    , m_bCaretOn(FALSE)
    , m_pszText(NULL)
    , m_pDispAttr(NULL)
    , m_pClauseStart(NULL)
    , m_cchText(0)
    , m_dwCursor(0)
    , m_bAllowed(TRUE)
{
    ZeroMemory(m_ahWnd, sizeof(m_ahWnd));
}

CCompositionWindow::~CCompositionWindow()
{
    for (UINT i = 0; i < WINDOW_COUNT; ++i)
    {
        if (m_ahWnd[i])
            ::DestroyWindow(m_ahWnd[i]);
    }
    if (m_hFont)
        ::DeleteObject(m_hFont);
    cicMemFree(m_pLines);
    cicMemFree(m_pcxText);
    cicMemFree(m_pszText);
    cicMemFree(m_pDispAttr);
    cicMemFree(m_pClauseStart);
}

HWND CCompositionWindow::EnsureWindow(_In_ UINT iWindow)
{
    if (m_ahWnd[iWindow])
        return m_ahWnd[iWindow];

    if (!s_CompWndAtom)
    {
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.style = CS_IME | CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = CCompositionWindow::WndProc;
        wc.cbWndExtra = sizeof(LONG_PTR);
        wc.hInstance = g_hInst;
        wc.hCursor = ::LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        wc.lpszClassName = COMPWND_CLASS;
        s_CompWndAtom = ::RegisterClassExW(&wc);
        if (!s_CompWndAtom && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return NULL;
    }

    m_ahWnd[iWindow] = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, COMPWND_CLASS, NULL,
                                         WS_POPUP | WS_DISABLED, 0, 0, 0, 0, m_hwndUI, NULL, g_hInst, this);
    return m_ahWnd[iWindow];
}

void CCompositionWindow::Hide()
{
    SetCaretWindow(NULL);
    m_cLines = 0;
    for (UINT i = 0; i < WINDOW_COUNT; ++i)
    {
        if (m_ahWnd[i] && ::IsWindowVisible(m_ahWnd[i]))
            ::ShowWindow(m_ahWnd[i], SW_HIDE);
    }
}

INT CCompositionWindow::GetTextWidth(_In_ DWORD ichStart, _In_ DWORD ichEnd) const
{
    return (ichEnd ? m_pcxText[ichEnd - 1] : 0) - (ichStart ? m_pcxText[ichStart - 1] : 0);
}

BOOL CCompositionWindow::GetTextExtent(_In_ LONG ichStart, _In_ LONG ichEnd, _Out_ RECT *prc)
{
    const CCompositionWindow *pThis = NULL;
    HWND hWnd = NULL;
    while (!pThis && (hWnd = ::FindWindowExW(NULL, hWnd, COMPWND_CLASS, NULL)) != NULL)
    {
        if (::GetWindowThreadProcessId(hWnd, NULL) == ::GetCurrentThreadId() && ::IsWindowVisible(hWnd))
            pThis = (const CCompositionWindow *)::GetWindowLongPtrW(hWnd, 0);
    }
    if (!pThis || !pThis->m_cLines)
        return FALSE;

    const LINE *pLast = &pThis->m_pLines[pThis->m_cLines - 1];
    DWORD start = (DWORD)max(ichStart, 0), end = (DWORD)max(ichEnd, 0);
    if (start > pLast->ichEnd)
        return FALSE;
    end = min(max(end, start), pLast->ichEnd);

    const LINE *pStart = pThis->m_pLines;
    while (pStart < pLast && start >= pStart->ichEnd)
        ++pStart;
    const LINE *pEnd = pStart;
    while (pEnd < pLast && end > pEnd->ichEnd)
        ++pEnd;

    UINT iFirst, cLines = pThis->GetWindowLines(MIDDLE_LINES, &iFirst), iStart = (UINT)(pStart - pThis->m_pLines);
    if (start == end && start == pStart->ichStart && iStart > iFirst && iStart < iFirst + cLines)
        --pStart;

    INT xStart = pStart->pt.x + pThis->GetTextWidth(pStart->ichStart, start);
    INT xEnd = pEnd->pt.x + pThis->GetTextWidth(pEnd->ichStart, end);
    ::SetRect(prc, min(xStart, xEnd), pStart->pt.y, max(xStart, xEnd), pEnd->pt.y + pThis->m_cyText + 2);
    ::MapWindowPoints(pThis->m_hwndTarget, NULL, (POINT *)prc, 2);
    return TRUE;
}

void CCompositionWindow::UnregisterWndClass()
{
    if (s_CompWndAtom)
    {
        ::UnregisterClassW(COMPWND_CLASS, g_hInst);
        s_CompWndAtom = 0;
    }
}

void CCompositionWindow::SetAllowed(BOOL bAllowed)
{
    m_bAllowed = bAllowed;
    if (!bAllowed)
        Hide();
}

void CCompositionWindow::Update(HIMC hIMC)
{
    if (!m_bAllowed || !hIMC)
    {
        Hide();
        return;
    }

    CicIMCLock imcLock(hIMC);
    if (FAILED(imcLock.m_hr))
    {
        Hide();
        return;
    }

    HWND hwndTarget = imcLock.get().hWnd;
    DWORD cchText = 0, dwCursor = 0;
    {
        CicIMCCLock<COMPOSITIONSTRING> compStr(imcLock.get().hCompStr);
        if (FAILED(compStr.m_hr))
        {
            Hide();
            return;
        }
        const COMPOSITIONSTRING *pCS = &compStr.get();
        cchText = pCS->dwCompStrLen;
        dwCursor = pCS->dwCursorPos;

        cicMemFree(m_pszText);
        cicMemFree(m_pDispAttr);
        cicMemFree(m_pClauseStart);
        m_pszText = NULL;
        m_pDispAttr = NULL;
        m_pClauseStart = NULL;
        m_cchText = 0;
        m_cLines = 0;
        if (cchText)
        {
            m_pszText = (LPWSTR)cicMemAlloc(cchText * sizeof(WCHAR));
            m_pDispAttr = (TF_DISPLAYATTRIBUTE *)cicMemAllocClear(cchText * sizeof(TF_DISPLAYATTRIBUTE));
            m_pClauseStart = (LPBYTE)cicMemAllocClear(cchText + 1);
            if (!m_pszText || !m_pDispAttr || !m_pClauseStart)
            {
                Hide();
                return;
            }
            CopyMemory(m_pszText, (const BYTE *)pCS + pCS->dwCompStrOffset, cchText * sizeof(WCHAR));
            const DWORD *pClause = (const DWORD *)((const BYTE *)pCS + pCS->dwCompClauseOffset);
            for (DWORD i = 0; i < pCS->dwCompClauseLen / sizeof(DWORD); ++i)
            {
                if (pClause[i] < cchText)
                    m_pClauseStart[pClause[i]] = TRUE;
            }
            m_cchText = cchText;
        }
    }
    m_dwCursor = min(dwCursor, cchText);

    if (m_cchText)
    {
        CicIMCCLock<CTFIMECONTEXT> imeContext(imcLock.get().hCtfImeContext);
        CicInputContext *pCicIC = SUCCEEDED(imeContext.m_hr) ? imeContext.get().m_pCicIC : NULL;
        DWORD cchDispAttr = 0;
        const TF_DISPLAYATTRIBUTE *pDispAttr = pCicIC ? pCicIC->GetCompositionDisplayAttributes(&cchDispAttr) : NULL;
        if (pDispAttr && cchDispAttr == m_cchText)
            CopyMemory(m_pDispAttr, pDispAttr, m_cchText * sizeof(TF_DISPLAYATTRIBUTE));
    }

    if (!m_cchText || !hwndTarget)
    {
        Hide();
        return;
    }

    if (m_hFont)
    {
        ::DeleteObject(m_hFont);
        m_hFont = NULL;
    }
    if (imcLock.get().lfFont.W.lfFaceName[0] || imcLock.get().lfFont.W.lfHeight)
    {
        LOGFONTW lf = imcLock.get().lfFont.W;
        lf.lfEscapement = lf.lfOrientation = 0;
        if (lf.lfFaceName[0] == L'@')
            MoveMemory(lf.lfFaceName, &lf.lfFaceName[1], sizeof(lf.lfFaceName) - sizeof(WCHAR));
        m_hFont = ::CreateFontIndirectW(&lf);
    }

    POINT pt = { 0, 0 };
    DWORD dwStyle = imcLock.get().cfCompForm.dwStyle;
    RECT rcArea = imcLock.get().cfCompForm.rcArea;
    if (dwStyle & (CFS_POINT | CFS_FORCE_POSITION | CFS_RECT))
        pt = imcLock.get().cfCompForm.ptCurrentPos;
    else if (!::GetCaretPos(&pt))
        pt.x = pt.y = 0;
    imcLock.unlock();

    if (!BreakLines(hwndTarget, pt, dwStyle, &rcArea))
    {
        Hide();
        return;
    }
    ShowLines(hwndTarget);
}

BOOL CCompositionWindow::BreakLines(_In_ HWND hwndTarget, _In_ POINT pt, _In_ DWORD dwStyle, _In_ const RECT *prcArea)
{
    m_cLines = 0;
    m_bFirstLineEmpty = FALSE;

    cicMemFree(m_pLines);
    cicMemFree(m_pcxText);
    m_pLines = (LINE *)cicMemAlloc(m_cchText * sizeof(LINE));
    m_pcxText = (INT *)cicMemAllocClear(m_cchText * sizeof(INT));
    if (!m_pLines || !m_pcxText)
        return FALSE;

    HDC hDC = ::GetDC(hwndTarget);
    HGDIOBJ hOldFont = ::SelectObject(hDC, m_hFont ? (HGDIOBJ)m_hFont : ::GetStockObject(DEFAULT_GUI_FONT));
    SIZE size = { 0, 0 };
    BOOL bMeasured = ::GetTextExtentExPointW(hDC, m_pszText, m_cchText, 0, NULL, m_pcxText, &size);
    ::SelectObject(hDC, hOldFont);
    ::ReleaseDC(hwndTarget, hDC);
    if (!bMeasured)
        return FALSE;
    m_cyText = size.cy;

    RECT rcArea;
    BOOL bWrap;
    if (dwStyle & CFS_RECT)
    {
        rcArea = *prcArea;
        if (!::PtInRect(&rcArea, pt))
            return FALSE;
        bWrap = TRUE;
    }
    else
    {
        ::GetClientRect(hwndTarget, &rcArea);
        bWrap = ::PtInRect(&rcArea, pt);
    }

    DWORD start = 0;
    POINT ptLine = pt;
    while (start < m_cchText)
    {
        DWORD end = m_cchText;
        if (bWrap)
        {
            end = start;
            while (end < m_cchText && ptLine.x + GetTextWidth(start, end + 1) < rcArea.right)
                ++end;
            if (end > start && end < m_cchText && IS_SURROGATE_PAIR(m_pszText[end - 1], m_pszText[end]))
                --end;
        }
        if (end == start)
        {
            if (start || ptLine.x == rcArea.left)
                break;
            m_bFirstLineEmpty = TRUE;
            ptLine.y += m_cyText;
        }
        else
        {
            LINE *pLine = &m_pLines[m_cLines++];
            pLine->ichStart = start;
            pLine->ichEnd = end;
            pLine->pt = ptLine;
            pLine->cx = GetTextWidth(start, end);
            ptLine.y += m_cyText + 2;
            start = end;
        }
        ptLine.x = rcArea.left;
    }
    return m_cLines != 0;
}

UINT CCompositionWindow::GetWindowLines(_In_ UINT iWindow, _Out_ UINT *piFirst) const
{
    UINT cFirst = (m_cLines && !m_bFirstLineEmpty) ? 1 : 0;
    UINT cLast = (m_cLines > cFirst) ? 1 : 0;

    switch (iWindow)
    {
        case FIRST_LINE:
            *piFirst = 0;
            return cFirst;
        case MIDDLE_LINES:
            *piFirst = cFirst;
            return m_cLines - cFirst - cLast;
        default:
            *piFirst = m_cLines - cLast;
            return cLast;
    }
}

const CCompositionWindow::LINE *CCompositionWindow::FindCaretLine() const
{
    for (UINT i = 0; i < m_cLines; ++i)
    {
        if (m_dwCursor <= m_pLines[i].ichEnd)
            return &m_pLines[i];
    }
    return NULL;
}

BOOL CCompositionWindow::IsCaretAtLineEnd(_In_ const LINE *pLine) const
{
    return pLine == FindCaretLine() && m_dwCursor == pLine->ichEnd;
}

void CCompositionWindow::SetCaretWindow(_In_opt_ HWND hWnd)
{
    if (hWnd == m_hwndCaret)
        return;
    if (m_hwndCaret)
        ::KillTimer(m_hwndCaret, CARET_TIMER_ID);
    if (!hWnd || !m_hwndCaret)
        m_bCaretOn = FALSE;
    m_hwndCaret = hWnd;
    if (!hWnd)
        return;

    UINT uBlinkTime = ::GetCaretBlinkTime();
    if (uBlinkTime != INFINITE)
        ::SetTimer(hWnd, CARET_TIMER_ID, uBlinkTime, NULL);
}

void CCompositionWindow::ShowLines(_In_ HWND hwndTarget)
{
    const LINE *pCaretLine = FindCaretLine();
    HWND hwndCaret = NULL;

    m_hwndTarget = hwndTarget;
    for (UINT i = 0; i < WINDOW_COUNT; ++i)
    {
        UINT iFirst, cLines = GetWindowLines(i, &iFirst);
        if (!cLines)
        {
            if (m_ahWnd[i])
                ::ShowWindow(m_ahWnd[i], SW_HIDE);
            continue;
        }

        HWND hWnd = EnsureWindow(i);
        if (!hWnd)
            continue;

        INT cx = 0;
        for (const LINE *pLine = &m_pLines[iFirst]; pLine < &m_pLines[iFirst + cLines]; ++pLine)
        {
            cx = max(cx, pLine->cx + (IsCaretAtLineEnd(pLine) ? 2 : 0));
            if (pLine == pCaretLine)
                hwndCaret = hWnd;
        }

        POINT pt = m_pLines[iFirst].pt;
        ::ClientToScreen(hwndTarget, &pt);
        ::SetWindowPos(hWnd, HWND_TOPMOST, pt.x, pt.y, cx, cLines * (m_cyText + 2), SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ::InvalidateRect(hWnd, NULL, TRUE);
    }
    SetCaretWindow(hwndCaret);
}

static COLORREF
DisplayAttributeColor(_In_ const TF_DA_COLOR *pColor, _In_ COLORREF crDefault)
{
    switch (pColor->type)
    {
        case TF_CT_SYSCOLOR:
            return ::GetSysColor(pColor->nIndex);
        case TF_CT_COLORREF:
            return pColor->cr;
        default:
            return crDefault;
    }
}

static void
FillPixels(_In_ HDC hDC, _In_ INT x0, _In_ INT x1, _In_ INT y, _In_ HBRUSH hbr)
{
    if (x0 > x1)
        return;
    RECT rc = { x0, y, x1 + 1, y + 1 };
    ::FillRect(hDC, &rc, hbr);
}

static void
DrawDisplayAttributeLine(_In_ HDC hDC, _In_ const TF_DISPLAYATTRIBUTE *pda, _In_ INT x, _In_ INT cx, _In_ INT yLine,
                         _In_ COLORREF crLine)
{
    if (pda->lsStyle == TF_LS_NONE || cx <= 0)
        return;

    HBRUSH hbr = ::CreateSolidBrush(crLine);
    INT xEnd = x + cx - 1;
    if (pda->lsStyle == TF_LS_SQUIGGLE)
    {
        static const INT Wave[4] = { 0, 1, 2, 1 };
        static const INT Trim[4] = { 2, 0, 0, 1 };
        INT pLast = xEnd - (x + 2);
        if (pLast >= 0)
            xEnd -= Trim[pLast % 4];
        for (INT px = x + 2; px <= xEnd; ++px)
        {
            INT p = px - (x + 2);
            INT y = yLine - 2 + Wave[p % 4];
            INT yTop = (pda->fBoldLine && p) ? y - 1 : y;
            INT yBottom = pda->fBoldLine ? min(y + 1, yLine) : y;
            RECT rc = { px, yTop, px + 1, yBottom + 1 };
            ::FillRect(hDC, &rc, hbr);
        }
    }
    else
    {
        INT cOn = cx, cOff = 0;
        if (pda->lsStyle == TF_LS_DOT)
            cOn = 2, cOff = 1;
        else if (pda->lsStyle == TF_LS_DASH)
            cOn = 4, cOff = 1;
        for (INT x0 = x; x0 <= xEnd; x0 += cOn + cOff)
        {
            INT x1 = min(x0 + cOn - 1, xEnd);
            FillPixels(hDC, x0, x1, yLine, hbr);
            if (pda->fBoldLine)
                FillPixels(hDC, x0 + 1, x1, yLine - 1, hbr);
        }
    }
    ::DeleteObject(hbr);
}

void CCompositionWindow::PaintLine(HDC hDC, _In_ const LINE *pLine, INT x, INT y)
{
    INT xLine = x;
    DWORD start = pLine->ichStart;
    while (start < pLine->ichEnd)
    {
        DWORD end = start + 1;
        while (end < pLine->ichEnd && !m_pClauseStart[end] &&
               !memcmp(&m_pDispAttr[end], &m_pDispAttr[start], sizeof(TF_DISPLAYATTRIBUTE)))
            ++end;

        const TF_DISPLAYATTRIBUTE *pda = &m_pDispAttr[start];
        INT cx = GetTextWidth(start, end);
        if (pda->crBk.type != TF_CT_NONE)
        {
            HBRUSH hbrBk = ::CreateSolidBrush(DisplayAttributeColor(&pda->crBk, ::GetSysColor(COLOR_WINDOW)));
            RECT rcBk = { x, y, x + cx, y + m_cyText + 2 };
            ::FillRect(hDC, &rcBk, hbrBk);
            ::DeleteObject(hbrBk);
        }
        COLORREF crText = DisplayAttributeColor(&pda->crText, ::GetSysColor(COLOR_WINDOWTEXT));
        ::SetTextColor(hDC, crText);
        ::ExtTextOutW(hDC, x, y, 0, NULL, m_pszText + start, end - start, NULL);
        INT cxLine = (end < pLine->ichEnd) ? cx - (m_cyText - 4) / 4 : cx;
        DrawDisplayAttributeLine(hDC, pda, x, cxLine, y + m_cyText, DisplayAttributeColor(&pda->crLine, crText));

        x += cx;
        start = end;
    }

    if (m_bCaretOn && pLine == FindCaretLine())
    {
        INT xCaret = xLine + GetTextWidth(pLine->ichStart, m_dwCursor);
        if (!IsCaretAtLineEnd(pLine))
            --xCaret;
        RECT rcCaret = { xCaret, y, xCaret + 2, y + m_cyText + 2 };
        ::InvertRect(hDC, &rcCaret);
    }
}

void CCompositionWindow::Paint(HWND hWnd, HDC hDC)
{
    RECT rcClient;
    ::GetClientRect(hWnd, &rcClient);
    ::FillRect(hDC, &rcClient, ::GetSysColorBrush(COLOR_WINDOW));

    HGDIOBJ hOldFont = ::SelectObject(hDC, m_hFont ? (HGDIOBJ)m_hFont : ::GetStockObject(DEFAULT_GUI_FONT));
    ::SetBkMode(hDC, TRANSPARENT);
    for (UINT i = 0; i < WINDOW_COUNT; ++i)
    {
        UINT iFirst, cLines = GetWindowLines(i, &iFirst);
        if (hWnd != m_ahWnd[i])
            continue;
        for (UINT iLine = 0; iLine < cLines; ++iLine)
            PaintLine(hDC, &m_pLines[iFirst + iLine], 0, iLine * (m_cyText + 2));
    }
    ::SelectObject(hDC, hOldFont);
}

LRESULT CALLBACK CCompositionWindow::WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_NCCREATE)
    {
        CREATESTRUCTW *pcs = (CREATESTRUCTW *)lParam;
        ::SetWindowLongPtrW(hWnd, 0, (LONG_PTR)pcs->lpCreateParams);
        return ::DefWindowProcW(hWnd, uMsg, wParam, lParam);
    }

    CCompositionWindow *pThis = (CCompositionWindow *)::GetWindowLongPtrW(hWnd, 0);
    switch (uMsg)
    {
        case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC hDC = ::BeginPaint(hWnd, &ps);
            if (pThis)
                pThis->Paint(hWnd, hDC);
            ::EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_TIMER:
            if (pThis && wParam == CARET_TIMER_ID)
            {
                pThis->m_bCaretOn = !pThis->m_bCaretOn;
                ::InvalidateRect(hWnd, NULL, FALSE);
            }
            return 0;
        case WM_ERASEBKGND:
            return TRUE;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCDESTROY:
            for (UINT i = 0; pThis && i < WINDOW_COUNT; ++i)
            {
                if (pThis->m_ahWnd[i] == hWnd)
                    pThis->m_ahWnd[i] = NULL;
            }
            if (pThis && pThis->m_hwndCaret == hWnd)
                pThis->m_hwndCaret = NULL;
            break;
        default:
            break;
    }
    return ::DefWindowProcW(hWnd, uMsg, wParam, lParam);
}
