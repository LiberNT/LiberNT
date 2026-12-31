/*
 * PROJECT:     LiberNT Simplified Chinese Pinyin TIP
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Floating TSF candidate window UI driven by snapshots and TSF screen rectangles
 * COPYRIGHT:   Copyright 2026 Chenghao Liu <linkmecry@gmail.com>
 *              Copyright 2026 LiberNT
 */

#include "liberpy.h"

#define UI_CAND_PAD_X        12
#define UI_CAND_PAD_Y        8
#define UI_CAND_ITEM_GAP     6
#define UI_CAND_MIN_WIDTH    210
#define UI_CAND_MAX_WIDTH    680

typedef struct _LIBERPY_ITEM
{
    RECT  Bounds;
    WCHAR Number[3];
    INT   NumberWidth;
} LIBERPY_ITEM;

typedef struct _LIBERPY_PAGE
{
    LIBERPY_ITEM Items[LIBERPY_PAGE_SIZE];
    UINT         Count;
    INT          Width;
    INT          Height;
} LIBERPY_PAGE;

static
HFONT
CreateUiFont(_In_ INT nHeight, _In_ INT nWeight)
{
    LOGFONTW lf;

    ZeroMemory(&lf, sizeof(lf));
    lf.lfHeight = nHeight;
    lf.lfWeight = nWeight;
    lf.lfCharSet = GB2312_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    StringCchCopyW(lf.lfFaceName, _countof(lf.lfFaceName), L"Noto Sans SC");
    return CreateFontIndirectW(&lf);
}

static
VOID
EnsureUiFonts(_Inout_ PLIBERPY_CAND_UI pUi)
{
    if (!pUi->hFontMain)
        pUi->hFontMain = CreateUiFont(-16, FW_NORMAL);
    if (!pUi->hFontBold)
        pUi->hFontBold = CreateUiFont(-16, FW_SEMIBOLD);
    if (!pUi->hFontSmall)
        pUi->hFontSmall = CreateUiFont(-13, FW_NORMAL);
}

BOOL
LiberPyUiIsValidAnchorRect(_In_opt_ const RECT *prcAnchor)
{
    if (!prcAnchor)
        return FALSE;
    if (prcAnchor->right < prcAnchor->left || prcAnchor->bottom <= prcAnchor->top)
        return FALSE;
    return TRUE;
}

static
VOID
ClampToWorkArea(
    _Inout_ POINT *ppt,
    _In_ INT cx,
    _In_ INT cy,
    _In_ INT nLineHeight)
{
    HMONITOR hMon;
    MONITORINFO mi;
    RECT rcWork;

    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    hMon = MonitorFromPoint(*ppt, MONITOR_DEFAULTTONEAREST);
    if (hMon && GetMonitorInfoW(hMon, &mi))
    {
        rcWork = mi.rcWork;
    }
    else
    {
        rcWork.left = 0;
        rcWork.top = 0;
        rcWork.right = GetSystemMetrics(SM_CXSCREEN);
        rcWork.bottom = GetSystemMetrics(SM_CYSCREEN) - 44;
    }

    if (ppt->x + cx > rcWork.right - 8)
        ppt->x = rcWork.right - cx - 8;
    if (ppt->x < rcWork.left + 8)
        ppt->x = rcWork.left + 8;

    if (ppt->y + cy > rcWork.bottom - 8)
        ppt->y = ppt->y - cy - nLineHeight - 8;
    if (ppt->y + cy > rcWork.bottom - 8)
        ppt->y = rcWork.bottom - cy - 8;
    if (ppt->y < rcWork.top + 8)
        ppt->y = rcWork.top + 8;
}

static
VOID
LayoutCandidatePage(
    _In_ HDC hdc,
    _In_ const LIBERPY_CAND_UI *pUi,
    _In_ const LIBERPY_CAND_SNAPSHOT *pSnap,
    _In_ INT MaxWidth,
    _Out_ LIBERPY_PAGE *Page)
{
    HFONT Bold = pUi->hFontBold ? pUi->hFontBold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT Main = pUi->hFontMain ? pUi->hFontMain : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT Small = pUi->hFontSmall ? pUi->hFontSmall : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT Old = (HFONT)SelectObject(hdc, Bold);
    SIZE Size = { 0, 20 };
    INT Widths[LIBERPY_PAGE_SIZE] = { 0 };
    INT RowHeight = 30;
    INT X = UI_CAND_PAD_X;
    INT Y = UI_CAND_PAD_Y + 32;
    UINT uCount = pSnap->uPageCount;
    UINT i;

    ZeroMemory(Page, sizeof(*Page));
    if (uCount > LIBERPY_PAGE_SIZE)
        uCount = LIBERPY_PAGE_SIZE;

    if (pSnap->szDisplay[0])
        GetTextExtentPoint32W(hdc, pSnap->szDisplay, (INT)wcslen(pSnap->szDisplay), &Size);

    Page->Width = min(MaxWidth, max(UI_CAND_MIN_WIDTH, UI_CAND_PAD_X * 2 + Size.cx + 96));

    for (i = 0; i < uCount; ++i)
    {
        LIBERPY_ITEM *Item = &Page->Items[i];
        PCWSTR Text = pSnap->szCands[i];
        UINT uAbsIndex = pSnap->uPageStart + i;

        Item->Number[0] = (WCHAR)(L'1' + i);
        Item->Number[1] = L'.';
        Item->Number[2] = UNICODE_NULL;

        SelectObject(hdc, Small);
        Size.cx = 0;
        Size.cy = 16;
        GetTextExtentPoint32W(hdc, Item->Number, 2, &Size);
        Item->NumberWidth = Size.cx;

        SelectObject(hdc, (uAbsIndex == pSnap->uSelected) ? Bold : Main);
        Size.cx = 0;
        Size.cy = 20;
        GetTextExtentPoint32W(hdc, Text, (INT)wcslen(Text), &Size);
        Widths[i] = Item->NumberWidth + Size.cx + 12;
        RowHeight = max(RowHeight, Size.cy + 8);
    }
    SelectObject(hdc, Old);

    Page->Count = uCount;
    for (i = 0; i < uCount; ++i)
    {
        RECT *Rect = &Page->Items[i].Bounds;
        INT Width = Widths[i];
        if (X > UI_CAND_PAD_X && X + Width > MaxWidth - UI_CAND_PAD_X)
        {
            X = UI_CAND_PAD_X;
            Y += RowHeight;
        }
        Rect->left = X;
        Rect->top = Y;
        Rect->right = X + Width;
        Rect->bottom = Y + RowHeight;
        Page->Width = min(MaxWidth, max(Page->Width, Rect->right + UI_CAND_PAD_X));
        X = Rect->right + UI_CAND_ITEM_GAP;
    }

    if (uCount > 0)
        Page->Height = Y + RowHeight + UI_CAND_PAD_Y;
    else
        Page->Height = UI_CAND_PAD_Y + 28 + UI_CAND_PAD_Y;
}

static
VOID
PaintCandidateWindow(_In_ HWND hwndCand, _In_ PLIBERPY_CAND_UI pUi)
{
    PAINTSTRUCT ps;
    HDC hdcPaint, hdcMem;
    HBITMAP hBmp, hOldBmp;
    RECT rc;
    HBRUSH hBrushBg, hBrushSel, hBrushBadge;
    HPEN hPenBorder, hPenDiv, hOldPen;
    HFONT hOldFont;
    LIBERPY_PAGE Page;
    INT yTop, yDiv;
    UINT i, uPage, uTotalPages;
    WCHAR szPage[32];

    hdcPaint = BeginPaint(hwndCand, &ps);
    GetClientRect(hwndCand, &rc);

    if (!pUi || rc.right <= 0 || rc.bottom <= 0)
    {
        EndPaint(hwndCand, &ps);
        return;
    }

    hdcMem = CreateCompatibleDC(hdcPaint);
    hBmp = CreateCompatibleBitmap(hdcPaint, rc.right, rc.bottom);
    if (!hdcMem || !hBmp)
    {
        if (hBmp)
            DeleteObject(hBmp);
        if (hdcMem)
            DeleteDC(hdcMem);
        EndPaint(hwndCand, &ps);
        return;
    }

    hOldBmp = (HBITMAP)SelectObject(hdcMem, hBmp);
    SetBkMode(hdcMem, TRANSPARENT);

    hBrushBg = CreateSolidBrush(RGB(252, 252, 253));
    FillRect(hdcMem, &rc, hBrushBg);
    DeleteObject(hBrushBg);

    hPenBorder = CreatePen(PS_SOLID, 1, RGB(184, 196, 212));
    hOldPen = (HPEN)SelectObject(hdcMem, hPenBorder);
    SelectObject(hdcMem, GetStockObject(NULL_BRUSH));
    Rectangle(hdcMem, 0, 0, rc.right, rc.bottom);

    yTop = UI_CAND_PAD_Y;

    hBrushBadge = CreateSolidBrush(RGB(0, 103, 192));
    {
        RECT rcBadge = { UI_CAND_PAD_X, yTop + 1, UI_CAND_PAD_X + 20, yTop + 21 };
        HFONT hFontBadge = pUi->hFontSmall ? pUi->hFontSmall : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        FillRect(hdcMem, &rcBadge, hBrushBadge);
        hOldFont = (HFONT)SelectObject(hdcMem, hFontBadge);
        SetTextColor(hdcMem, RGB(255, 255, 255));
        DrawTextW(hdcMem, L"拼", -1, &rcBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    DeleteObject(hBrushBadge);

    SelectObject(hdcMem, pUi->hFontBold ? pUi->hFontBold : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(hdcMem, RGB(0, 90, 158));
    {
        RECT rcPy = { UI_CAND_PAD_X + 28, yTop, rc.right - 64, yTop + 22 };
        DrawTextW(hdcMem, pUi->Snapshot.szDisplay, -1, &rcPy, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    uPage = (pUi->Snapshot.uPageStart / LIBERPY_PAGE_SIZE) + 1;
    uTotalPages = (pUi->Snapshot.uCandCount + LIBERPY_PAGE_SIZE - 1) / LIBERPY_PAGE_SIZE;
    if (uTotalPages == 0)
        uTotalPages = 1;
    StringCchPrintfW(szPage, _countof(szPage), L"%u/%u", uPage, uTotalPages);
    SelectObject(hdcMem, pUi->hFontSmall ? pUi->hFontSmall : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(hdcMem, RGB(110, 118, 129));
    {
        RECT rcPg = { rc.right - 60, yTop, rc.right - UI_CAND_PAD_X, yTop + 22 };
        DrawTextW(hdcMem, szPage, -1, &rcPg, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    if (pUi->Snapshot.uPageCount > 0)
    {
        yDiv = yTop + 26;
        hPenDiv = CreatePen(PS_SOLID, 1, RGB(228, 232, 238));
        SelectObject(hdcMem, hPenDiv);
        MoveToEx(hdcMem, UI_CAND_PAD_X, yDiv, NULL);
        LineTo(hdcMem, rc.right - UI_CAND_PAD_X, yDiv);
        SelectObject(hdcMem, hOldPen);
        DeleteObject(hPenDiv);
        DeleteObject(hPenBorder);

        LayoutCandidatePage(hdcMem, pUi, &pUi->Snapshot, rc.right, &Page);
        hBrushSel = CreateSolidBrush(RGB(229, 241, 251));

        for (i = 0; i < Page.Count; ++i)
        {
            const LIBERPY_ITEM *Item = &Page.Items[i];
            RECT rcItem = Item->Bounds;
            UINT Index = pUi->Snapshot.uPageStart + i;
            BOOL bSel = (Index == pUi->Snapshot.uSelected);

            if (bSel)
                FillRect(hdcMem, &rcItem, hBrushSel);

            SelectObject(hdcMem, pUi->hFontSmall ? pUi->hFontSmall : GetStockObject(DEFAULT_GUI_FONT));
            SetTextColor(hdcMem, bSel ? RGB(0, 90, 158) : RGB(120, 128, 138));
            {
                RECT rcN = { rcItem.left + 5, rcItem.top, rcItem.left + 5 + Item->NumberWidth + 2, rcItem.bottom };
                DrawTextW(hdcMem, Item->Number, 2, &rcN, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            }

            SelectObject(hdcMem, (bSel && pUi->hFontBold) ? pUi->hFontBold :
                                 (pUi->hFontMain ? pUi->hFontMain : GetStockObject(DEFAULT_GUI_FONT)));
            SetTextColor(hdcMem, bSel ? RGB(0, 72, 132) : RGB(32, 36, 42));
            {
                RECT rcW = { rcItem.left + 5 + Item->NumberWidth + 2, rcItem.top, rcItem.right - 4, rcItem.bottom };
                DrawTextW(hdcMem, pUi->Snapshot.szCands[i], -1, &rcW,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }

        DeleteObject(hBrushSel);
    }
    else
    {
        SelectObject(hdcMem, hOldPen);
        DeleteObject(hPenBorder);
    }

    SelectObject(hdcMem, hOldFont);
    BitBlt(hdcPaint, 0, 0, rc.right, rc.bottom, hdcMem, 0, 0, SRCCOPY);
    SelectObject(hdcMem, hOldBmp);
    DeleteObject(hBmp);
    DeleteDC(hdcMem);
    EndPaint(hwndCand, &ps);
}

static
VOID
HandleCandidateClick(_In_ HWND hwndCand, _In_ PLIBERPY_CAND_UI pUi, _In_ LPARAM lParam)
{
    RECT rc;
    POINT pt;
    HDC hdc;
    LIBERPY_PAGE Page;
    UINT i;

    if (!pUi || !pUi->pfnSelect || !pUi->bVisible || pUi->Snapshot.uPageCount == 0)
        return;

    pt.x = (SHORT)LOWORD(lParam);
    pt.y = (SHORT)HIWORD(lParam);
    GetClientRect(hwndCand, &rc);
    if (rc.right <= 0)
        return;

    hdc = GetDC(hwndCand);
    if (!hdc)
        return;
    LayoutCandidatePage(hdc, pUi, &pUi->Snapshot, rc.right, &Page);
    ReleaseDC(hwndCand, hdc);

    for (i = 0; i < Page.Count; ++i)
    {
        if (PtInRect(&Page.Items[i].Bounds, pt))
        {
            pUi->pfnSelect(pUi->pSelectUserData, pUi->Snapshot.uPageStart + i);
            break;
        }
    }
}

static
LRESULT
CALLBACK
CandWndProc(
    _In_ HWND hWnd,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PLIBERPY_CAND_UI pUi = (PLIBERPY_CAND_UI)GetWindowLongPtrW(hWnd, 0);

    switch (uMsg)
    {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_ERASEBKGND:
            return TRUE;

        case WM_PAINT:
            PaintCandidateWindow(hWnd, pUi);
            return 0;

        case WM_LBUTTONUP:
            HandleCandidateClick(hWnd, pUi, lParam);
            return 0;

        case WM_NCDESTROY:
            if (pUi && pUi->hwndCand == hWnd)
            {
                pUi->hwndCand = NULL;
                pUi->bVisible = FALSE;
            }
            SetWindowLongPtrW(hWnd, 0, 0);
            return DefWindowProcW(hWnd, uMsg, wParam, lParam);

        default:
            return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    }
}

BOOL
LiberPyUiRegisterClass(_In_ HINSTANCE hInst)
{
    WNDCLASSEXW wc;

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_IME | CS_VREDRAW | CS_HREDRAW;
    wc.lpfnWndProc = CandWndProc;
    wc.cbWndExtra = sizeof(LONG_PTR);
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = LIBERPY_CAND_CLASS;
    return RegisterClassExW(&wc) != 0;
}

VOID
LiberPyUiUnregisterClass(_In_ HINSTANCE hInst)
{
    UnregisterClassW(LIBERPY_CAND_CLASS, hInst);
}

VOID
LiberPyUiInit(
    _Out_ PLIBERPY_CAND_UI pUi,
    _In_opt_ HINSTANCE hInst,
    _In_opt_ PFN_LIBERPY_CAND_SELECT pfnSelect,
    _In_opt_ PVOID pSelectUserData)
{
    if (!pUi)
        return;

    ZeroMemory(pUi, sizeof(*pUi));
    pUi->hInst = hInst;
    pUi->pfnSelect = pfnSelect;
    pUi->pSelectUserData = pSelectUserData;
}

VOID
LiberPyUiHide(_Inout_ PLIBERPY_CAND_UI pUi)
{
    if (!pUi)
        return;

    pUi->bVisible = FALSE;
    if (IsWindow(pUi->hwndCand))
        ShowWindow(pUi->hwndCand, SW_HIDE);
}

VOID
LiberPyUiDestroy(_Inout_ PLIBERPY_CAND_UI pUi)
{
    if (!pUi)
        return;

    pUi->bVisible = FALSE;
    if (IsWindow(pUi->hwndCand))
    {
        SetWindowLongPtrW(pUi->hwndCand, 0, 0);
        DestroyWindow(pUi->hwndCand);
    }
    pUi->hwndCand = NULL;

    if (pUi->hFontMain)
    {
        DeleteObject(pUi->hFontMain);
        pUi->hFontMain = NULL;
    }
    if (pUi->hFontBold)
    {
        DeleteObject(pUi->hFontBold);
        pUi->hFontBold = NULL;
    }
    if (pUi->hFontSmall)
    {
        DeleteObject(pUi->hFontSmall);
        pUi->hFontSmall = NULL;
    }
    ZeroMemory(&pUi->Snapshot, sizeof(pUi->Snapshot));
}

BOOL
LiberPyUiUpdate(
    _Inout_ PLIBERPY_CAND_UI pUi,
    _In_ const LIBERPY_CAND_SNAPSHOT *pSnap,
    _In_opt_ const RECT *prcAnchor,
    _In_ BOOL bAnchorValid,
    _In_opt_ HWND hwndOwner)
{
    LIBERPY_PAGE Page;
    POINT pt;
    INT nLineHeight;
    HDC hdc;

    if (!pUi)
        return FALSE;

    if (!pSnap || !pSnap->bVisible || pSnap->szDisplay[0] == UNICODE_NULL ||
        !bAnchorValid || !LiberPyUiIsValidAnchorRect(prcAnchor))
    {
        LiberPyUiHide(pUi);
        return FALSE;
    }

    pUi->Snapshot = *pSnap;
    EnsureUiFonts(pUi);

    hdc = GetDC(NULL);
    if (!hdc)
    {
        LiberPyUiHide(pUi);
        return FALSE;
    }
    LayoutCandidatePage(hdc, pUi, &pUi->Snapshot, UI_CAND_MAX_WIDTH, &Page);
    ReleaseDC(NULL, hdc);

    pt.x = prcAnchor->left;
    pt.y = prcAnchor->bottom + 4;
    nLineHeight = prcAnchor->bottom - prcAnchor->top;
    if (nLineHeight < 16)
        nLineHeight = 16;
    ClampToWorkArea(&pt, Page.Width, Page.Height, nLineHeight);

    if (!IsWindow(pUi->hwndCand))
    {
        HWND hwndParent = (hwndOwner && IsWindow(hwndOwner)) ? hwndOwner : NULL;
        pUi->hwndCand = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            LIBERPY_CAND_CLASS,
            L"",
            WS_POPUP,
            pt.x, pt.y, Page.Width, Page.Height,
            hwndParent, NULL, pUi->hInst, NULL);
        if (!pUi->hwndCand)
        {
            pUi->bVisible = FALSE;
            return FALSE;
        }
        SetWindowLongPtrW(pUi->hwndCand, 0, (LONG_PTR)pUi);
    }

    SetWindowPos(pUi->hwndCand, HWND_TOPMOST, pt.x, pt.y, Page.Width, Page.Height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(pUi->hwndCand, NULL, FALSE);
    UpdateWindow(pUi->hwndCand);
    pUi->bVisible = TRUE;
    return TRUE;
}
