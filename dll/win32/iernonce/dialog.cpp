/*
 * PROJECT:     ReactOS system libraries
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Classes for displaying progress dialog.
 * COPYRIGHT:   Copyright 2021 He Yang <1160386205@qq.com>
 */

#include "iernonce.h"
#include <process.h>

#define ITEM_VPADDING     3
#define ITEM_LEFTPADDING 22

HFONT CreateBoldFont(_In_ HFONT hOrigFont)
{
    LOGFONTW fontAttributes = { 0 };
    GetObjectW(hOrigFont, sizeof(fontAttributes), &fontAttributes);
    fontAttributes.lfWeight = FW_BOLD;

    return CreateFontIndirectW(&fontAttributes);
}

ProgressDlg::ProgressDlg(_In_ RunOnceExInstance &RunOnceExInst) :
    m_hListBox(NULL),
    m_hBoldFont(NULL),
    m_PointedItem(0),
    m_RunOnceExInst(RunOnceExInst)
{ ; }

BOOL ProgressDlg::RunDialogBox()
{
    // Show the dialog and run the items only when the list is not empty.
    if (m_RunOnceExInst.m_SectionList.GetSize() != 0)
    {
        return (DoModal() == 1);
    }
    return TRUE;
}

void ProgressDlg::CalcTextRect(
    _In_ LPCWSTR lpText,
    _Inout_ PRECT pRect)
{
    HDC hdc = ::GetDC(m_hListBox);
    ::GetClientRect(m_hListBox, pRect);

    pRect->bottom = pRect->top;
    if (!pRect)
        return;

    pRect->left += MulDiv(ITEM_LEFTPADDING, GetDpiForWindow(m_hWnd), 96);

    HFONT OldFont = SelectFont(hdc, GetFont());
    DrawTextW(hdc, lpText, -1, pRect, DT_CALCRECT | DT_WORDBREAK);
    SelectFont(hdc, OldFont);
    ::ReleaseDC(m_hListBox, hdc);

    pRect->bottom -= pRect->top;
    pRect->bottom += ITEM_VPADDING * 2;
    pRect->top = 0;
    pRect->right -= pRect->left;
    pRect->left = 0;
}

void ProgressDlg::ResizeListBoxAndDialog(_In_ int NewHeight)
{
    RECT ListBoxRect;
    RECT DlgRect;
    ::GetWindowRect(m_hListBox, &ListBoxRect);
    GetWindowRect(&DlgRect);

    int HeightDiff = NewHeight - (ListBoxRect.bottom - ListBoxRect.top);

    ::SetWindowPos(m_hListBox, NULL, 0, 0,
                   ListBoxRect.right - ListBoxRect.left, NewHeight,
                   SWP_NOMOVE | SWP_NOZORDER | SWP_SHOWWINDOW);

    SetWindowPos(HWND_TOP, 0, 0,
                 DlgRect.right - DlgRect.left,
                 DlgRect.bottom - DlgRect.top + HeightDiff,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_SHOWWINDOW);
}

unsigned int __stdcall
RunOnceExExecThread(_In_ void *Param)
{
    ProgressDlg *pProgressDlg = (ProgressDlg *)Param;

    pProgressDlg->m_RunOnceExInst.Exec(pProgressDlg->m_hWnd);
    return 0;
}

BOOL
ProgressDlg::ProcessWindowMessage(
    _In_ HWND hwnd,
    _In_ UINT message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam,
    _Out_ LRESULT& lResult,
    _In_ DWORD dwMsgMapID)
{
    lResult = 0;
    switch (message)
    {
        case WM_INITDIALOG:
        {
            if (!m_RunOnceExInst.m_Title.IsEmpty())
            {
                SetWindowTextW(m_RunOnceExInst.m_Title);
            }

            m_hListBox = GetDlgItem(IDC_LB_ITEMS);

            m_hBoldFont = CreateBoldFont(GetFont());

            // Add all sections with non-empty title into listbox
            int TotalHeight = 0;
            for (int i = 0; i < m_RunOnceExInst.m_SectionList.GetSize(); i++)
            {
                RunOnceExSection &Section = m_RunOnceExInst.m_SectionList[i];

                if (!Section.m_SectionTitle.IsEmpty())
                {
                    INT Index = ListBox_AddString(m_hListBox, Section.m_SectionTitle);
                    TotalHeight += ListBox_GetItemHeight(m_hListBox, Index);
                    ListBox_SetItemData(m_hListBox, Index, i);
                }
            }

            // Remove the sunken-edged border from the listbox.
            ::SetWindowLongPtr(m_hListBox, GWL_EXSTYLE, ::GetWindowLongPtr(m_hListBox, GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);

            ResizeListBoxAndDialog(TotalHeight);

            // Launch a thread to execute tasks.
            HANDLE hThread = (HANDLE)_beginthreadex(NULL, 0, RunOnceExExecThread, (void *)this, 0, NULL);
            if (hThread == INVALID_HANDLE_VALUE)
            {
                EndDialog(0);
                return TRUE;
            }
            CloseHandle(hThread);

            lResult = TRUE; // set keyboard focus to the dialog box control. 
            break;
        }

        case WM_MEASUREITEM:
        {
            PMEASUREITEMSTRUCT pMeasureItem = (PMEASUREITEMSTRUCT)lParam;
            RECT TextRect = { 0 };

            CStringW ItemText;
            ListBox_GetText(m_hListBox, pMeasureItem->itemID,
                            ItemText.GetBuffer(ListBox_GetTextLen(m_hListBox,
                            pMeasureItem->itemID) + 1));

            CalcTextRect(ItemText, &TextRect);

            ItemText.ReleaseBuffer();

            pMeasureItem->itemHeight = TextRect.bottom - TextRect.top;
            pMeasureItem->itemWidth  = TextRect.right - TextRect.left;

            break;
        }

        case WM_DRAWITEM:
        {
            LPDRAWITEMSTRUCT pDrawItem = (PDRAWITEMSTRUCT)lParam;
            CStringW ItemText;

            ListBox_GetText(m_hListBox, pDrawItem->itemID,
                            ItemText.GetBuffer(ListBox_GetTextLen(m_hListBox,
                            pDrawItem->itemID) + 1));

            SetBkMode(pDrawItem->hDC, TRANSPARENT);

            UINT Dpi = GetDpiForWindow(m_hWnd);
            INT LeftPadding = MulDiv(ITEM_LEFTPADDING, Dpi, 96);
            INT VPadding = MulDiv(ITEM_VPADDING, Dpi, 96);

            HFONT hOldFont = NULL;
            if (m_PointedItem == (INT)pDrawItem->itemData)
            {
                INT TriW = MulDiv(5, Dpi, 96);
                INT TriH = MulDiv(9, Dpi, 96) | 1;
                if (TriW < 4)
                    TriW = 4;
                if (TriH < 7)
                    TriH = 7;
                INT ArrowX = (LeftPadding - TriW) / 2;
                INT ArrowY = pDrawItem->rcItem.top + (pDrawItem->rcItem.bottom - pDrawItem->rcItem.top - TriH) / 2;
                POINT Pts[3] = {
                    { ArrowX, ArrowY },
                    { ArrowX + TriW, ArrowY + TriH / 2 },
                    { ArrowX, ArrowY + TriH - 1 }
                };
                HPEN hOldPen = (HPEN)SelectObject(pDrawItem->hDC, GetStockObject(NULL_PEN));
                HBRUSH hOldBrush = (HBRUSH)SelectObject(pDrawItem->hDC, GetSysColorBrush(COLOR_WINDOWTEXT));

                Polygon(pDrawItem->hDC, Pts, 3);

                SelectObject(pDrawItem->hDC, hOldBrush);
                SelectObject(pDrawItem->hDC, hOldPen);

                hOldFont = SelectFont(pDrawItem->hDC, m_hBoldFont);
            }

            pDrawItem->rcItem.left += LeftPadding;
            pDrawItem->rcItem.top += VPadding;
            DrawTextW(pDrawItem->hDC, ItemText, -1,
                      &(pDrawItem->rcItem), DT_WORDBREAK);

            if (hOldFont)
            {
                SelectFont(pDrawItem->hDC, hOldFont);
            }
            ItemText.ReleaseBuffer();

            break;
        }

        case WM_SETINDEX:
        {
            if ((int)wParam == m_RunOnceExInst.m_SectionList.GetSize())
            {
                // All sections are handled, lParam is bSuccess.
                EndDialog(lParam);
            }
            m_PointedItem = wParam;
            InvalidateRect(NULL);
            break;
        }

        case WM_CTLCOLORLISTBOX:
        {
            lResult = (LRESULT)GetStockBrush(NULL_BRUSH);
            break;
        }

        case WM_DESTROY:
        {
            DeleteFont(m_hBoldFont);
            break;
        }
    }
    return TRUE;
}
