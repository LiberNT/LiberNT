/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Labels and combining of the taskbar buttons for each TaskbarGlomLevel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define TASK_LABEL_PAD 8
#define TASK_LABEL_GAP 8
#define TASK_LABEL_TEXT_MAX 84

template<class T>
class CTaskLabels
{
    DWORD m_GlomLevel;

    T *Wnd()
    {
        return static_cast<T *>(this);
    }

public:
    CTaskLabels() :
        m_GlomLevel(TASKBAR_GLOM_ALWAYS)
    {
    }

    BOOL TakeGlomLevel(IN const TaskbarSettings *Settings)
    {
        const DWORD Level = Wnd()->IsMainTaskbar() ? Settings->dwGlomLevel : Settings->dwMMGlomLevel;

        if (Level == m_GlomLevel)
            return FALSE;
        m_GlomLevel = Level;
        return TRUE;
    }

    BOOL ShowTaskLabels()
    {
        if (m_GlomLevel == TASKBAR_GLOM_ALWAYS)
            return FALSE;
        return !Wnd()->IsModernTaskbar() || (Wnd()->m_Tray->IsHorizontal() && !Wnd()->DockCell());
    }

    BOOL LabelledTaskButtons()
    {
        return Wnd()->IsModernTaskbar() && ShowTaskLabels();
    }

    VOID GetTaskGroupName(IN PTASK_GROUP TaskGroup, OUT LPWSTR pszOut, IN size_t cch)
    {
        pszOut[0] = 0;
        if (TaskGroup->szPinAppId[0])
            Wnd()->GetPinnedLinkName(TaskGroup, pszOut, cch);
        if (!pszOut[0])
            Wnd()->GetAppDisplayName(TaskGroup->szExePath, pszOut, cch);
    }

    VOID GetTaskItemLabel(IN PTASK_ITEM TaskItem, OUT LPWSTR pszOut, IN DWORD cch)
    {
        ASSERT(cch > 0);
        pszOut[0] = 0;
        if (!ShowTaskLabels())
            return;
        if (Wnd()->m_IsGroupingEnabled && TaskItem->Group)
            GetTaskGroupName(TaskItem->Group, pszOut, cch);
        if (!pszOut[0])
            Wnd()->GetWndTextFromTaskItem(TaskItem, pszOut, cch);
    }

    VOID GetTaskGroupLabel(IN PTASK_GROUP TaskGroup, OUT LPWSTR pszOut, IN DWORD cch, IN BOOL bGrouped)
    {
        PTASK_ITEM First;

        ASSERT(cch > 0);
        pszOut[0] = 0;
        if (!ShowTaskLabels() || !TaskGroup->dwTaskCount)
            return;
        First = Wnd()->FirstTaskOfGroup(TaskGroup);
        if (TaskGroup->dwTaskCount > 1 || bGrouped)
            GetTaskGroupName(TaskGroup, pszOut, cch);
        if (!pszOut[0] && First)
            Wnd()->GetWndTextFromTaskItem(First, pszOut, cch);
    }

    VOID GetTaskGroupLabel(IN PTASK_GROUP TaskGroup, OUT LPWSTR pszOut, IN DWORD cch)
    {
        GetTaskGroupLabel(TaskGroup, pszOut, cch, Wnd()->m_IsGroupingEnabled);
    }

    HDC BeginLabelMeasure(OUT HGDIOBJ *phOldFont)
    {
        HDC hdc = Wnd()->m_TaskBar.GetDC();
        HFONT hFont = (HFONT)Wnd()->m_TaskBar.SendMessageW(WM_GETFONT, 0, 0);

        *phOldFont = NULL;
        if (hdc && hFont)
            *phOldFont = SelectObject(hdc, hFont);
        return hdc;
    }

    VOID EndLabelMeasure(IN HDC hdc, IN HGDIOBJ hOldFont)
    {
        if (hOldFont)
            SelectObject(hdc, hOldFont);
        Wnd()->m_TaskBar.ReleaseDC(hdc);
    }

    INT LabelledButtonWidth(IN HDC hdc, IN LPCWSTR pszLabel)
    {
        INT Width = 2 * ShellScaleForDpi(TASK_LABEL_PAD) + Wnd()->TaskIconSize();
        SIZE Size = { 0, 0 };

        if (!pszLabel[0])
            return max(Width, ShellScaleForDpi(62));
        if (!GetTextExtentPoint32W(hdc, pszLabel, lstrlenW(pszLabel), &Size))
            Size.cx = 0;
        return Width + ShellScaleForDpi(TASK_LABEL_GAP) + min((INT)Size.cx, ShellScaleForDpi(TASK_LABEL_TEXT_MAX));
    }

    VOID GetButtonLabel(IN INT Index, OUT LPWSTR pszOut, IN INT cch)
    {
        TBBUTTONINFOW tbbi = { sizeof(tbbi) };

        ASSERT(cch > 0);
        pszOut[0] = 0;
        tbbi.dwMask = TBIF_BYINDEX | TBIF_TEXT;
        tbbi.pszText = pszOut;
        tbbi.cchText = cch;
        if (Wnd()->m_TaskBar.GetButtonInfo(Index, &tbbi) < 0)
            pszOut[0] = 0;
    }

    BOOL UngroupedLabelsFit()
    {
        TBMETRICS tbm = { sizeof(tbm), TBMF_BUTTONSPACING };
        WCHAR szLabel[255];
        RECT rcClient;
        HGDIOBJ hOldFont;
        HDC hdc;
        INT Total = 0, Count = 0;

        if (!Wnd()->m_TaskBar.m_hWnd || !Wnd()->GetClientRect(&rcClient))
            return TRUE;
        Wnd()->m_TaskBar.GetMetrics(&tbm);
        if (!Wnd()->IsModernTaskbar())
            return ClassicButtonsFit(UngroupedButtonCount(), &rcClient, &tbm);
        hdc = BeginLabelMeasure(&hOldFont);
        if (!hdc)
            return TRUE;
        for (PTASK_GROUP Group = Wnd()->m_TaskGroups; Group; Group = Group->Next)
        {
            if (!Group->IsPinned)
                continue;
            GetTaskGroupLabel(Group, szLabel, _countof(szLabel), FALSE);
            Total += LabelledButtonWidth(hdc, szLabel);
            Count++;
        }
        for (INT i = 0; i < Wnd()->m_TaskItemCount; ++i)
        {
            PTASK_ITEM Item = &Wnd()->m_TaskItems[i];

            if (Item->Group && Item->Group->IsPinned)
                continue;
            szLabel[0] = 0;
            Wnd()->GetWndTextFromTaskItem(Item, szLabel, _countof(szLabel));
            Total += LabelledButtonWidth(hdc, szLabel);
            Count++;
        }
        EndLabelMeasure(hdc, hOldFont);
        if (Count > 1)
            Total += (Count - 1) * tbm.cxButtonSpacing;
        return Total <= rcClient.right;
    }

    UINT UngroupedButtonCount()
    {
        UINT Count = 0;

        for (PTASK_GROUP Group = Wnd()->m_TaskGroups; Group; Group = Group->Next)
        {
            if (Group->IsPinned)
                Count++;
        }
        for (INT i = 0; i < Wnd()->m_TaskItemCount; ++i)
        {
            if (!Wnd()->m_TaskItems[i].Group || !Wnd()->m_TaskItems[i].Group->IsPinned)
                Count++;
        }
        return Count;
    }

    BOOL ClassicButtonsFit(IN UINT Count, IN const RECT *prcClient, IN const TBMETRICS *ptbm)
    {
        LONG cyRow = Wnd()->m_ButtonSize.cy + ptbm->cyButtonSpacing;
        LONG Rows, PerRow;

        if (!Count || cyRow <= 0)
            return TRUE;
        Rows = max(1L, (prcClient->bottom + ptbm->cyButtonSpacing) / cyRow);
        if (!Wnd()->m_Tray->IsHorizontal())
            return (LONG)Count <= Rows;
        PerRow = (prcClient->right + ptbm->cxButtonSpacing) /
                 (GetSystemMetrics(SM_CXMINIMIZED) + ptbm->cxButtonSpacing);
        return (LONG)Count <= PerRow * Rows;
    }

    BOOL WantGrouping()
    {
        if (!ShowTaskLabels())
            return TRUE;
        return m_GlomLevel == TASKBAR_GLOM_WHEN_FULL && !UngroupedLabelsFit();
    }

    BOOL ApplyGrouping()
    {
        BOOL bWant;

        if (Wnd()->m_IsDestroying || m_GlomLevel != TASKBAR_GLOM_WHEN_FULL)
            return FALSE;
        bWant = WantGrouping();
        if (bWant == Wnd()->m_IsGroupingEnabled)
            return FALSE;
        Wnd()->m_IsGroupingEnabled = bWant;
        Wnd()->UpdateTaskGroupLayout();
        Wnd()->RefreshTaskButtonLabels();
        Wnd()->UpdateButtonsSize(FALSE);
        return TRUE;
    }

    VOID RefreshGroupLabels()
    {
        WCHAR szLabel[255];
        TBBUTTONINFOW tbbi = { sizeof(tbbi) };

        tbbi.dwMask = TBIF_BYINDEX | TBIF_TEXT;
        tbbi.pszText = szLabel;
        for (PTASK_GROUP Group = Wnd()->m_TaskGroups; Group; Group = Group->Next)
        {
            if (!Group->IsCollapsed || Group->Index < 0)
                continue;
            GetTaskGroupLabel(Group, szLabel, _countof(szLabel));
            Wnd()->m_TaskBar.SetButtonInfo(Group->Index, &tbbi);
        }
    }

    LRESULT LabelledButtonsWidth(IN INT Spacing)
    {
        LRESULT Width = (LRESULT)(Wnd()->m_ButtonCount - 1) * Spacing;
        RECT rc;

        for (INT i = 0; i < (INT)Wnd()->m_ButtonCount; ++i)
        {
            if (Wnd()->m_TaskBar.GetItemRect(i, &rc))
                Width += rc.right - rc.left;
        }
        return Width;
    }

    BOOL FitLabelledButtons(OUT CAtlArray<INT> &Widths, IN LONG Client, IN INT Spacing, IN INT Minimum, IN INT Fallback)
    {
        const UINT Count = Wnd()->m_ButtonCount;
        const LONG Room = Client - (LONG)(Count - 1) * Spacing;
        WCHAR szLabel[255];
        HGDIOBJ hOldFont;
        LONG Total = 0;
        HDC hdc;

        ASSERT(Count > 0);
        if (!LabelledTaskButtons() || !Widths.SetCount(Count))
            return FALSE;
        hdc = BeginLabelMeasure(&hOldFont);
        for (UINT i = 0; i < Count; ++i)
        {
            GetButtonLabel((INT)i, szLabel, _countof(szLabel));
            Widths[i] = hdc ? LabelledButtonWidth(hdc, szLabel) : Fallback;
            Total += Widths[i];
        }
        if (hdc)
            EndLabelMeasure(hdc, hOldFont);
        /* TODO: move the buttons that do not fit into an overflow flyout, as Windows 11 does */
        if (Total > Room && Total > 0)
        {
            for (UINT i = 0; i < Count; ++i)
                Widths[i] = max(Minimum, MulDiv(Widths[i], max(Room, 0L), Total));
        }
        return TRUE;
    }

    INT LabelPadding()
    {
        return ShellScaleForDpi(TASK_LABEL_PAD);
    }

    VOID GetDrawnLabel(IN INT Index, OUT LPWSTR pszOut, IN INT cch)
    {
        pszOut[0] = 0;
        if (LabelledTaskButtons())
            GetButtonLabel(Index, pszOut, cch);
    }

    VOID DrawTaskLabel(IN HDC hdc, IN const RECT *prcFace, IN LPCWSTR pszLabel)
    {
        RECT rcText = *prcFace;
        COLORREF crOld;
        INT OldMode;

        rcText.left += LabelPadding() + Wnd()->TaskIconSize() + ShellScaleForDpi(TASK_LABEL_GAP);
        rcText.right -= LabelPadding();
        if (!pszLabel[0] || rcText.right <= rcText.left)
            return;
        crOld = SetTextColor(hdc, ShellColorIsLight(Wnd()->m_crMaterial) ? RGB(0, 0, 0) : RGB(255, 255, 255));
        OldMode = SetBkMode(hdc, TRANSPARENT);
        DrawTextW(hdc, pszLabel, -1, &rcText, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_LEFT);
        SetBkMode(hdc, OldMode);
        SetTextColor(hdc, crOld);
    }
};
