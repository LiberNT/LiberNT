/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The page in the place of a folder that is not there yet
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include "folderwait.h"

#define IDC_CABINET_RETRY 112

/* covers the folder view; the button reaches the parent as IDC_CABINET_RETRY */
class CFolderPage
{
public:
    CFolderPage();
    ~CFolderPage();

    BOOL Create(HWND parent);
    void Show(FOLDER_WAIT_STATE state, PCWSTR name, DWORD error);
    void Hide();
    void Place(const RECT &rc);
    void SetFonts(HFONT title, HFONT text);
    void Focus();
    HWND Window() const { return m_hwnd; }

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    int Scale(int value) const;
    void Layout();
    void PaintSpinner(HDC dc);

    HWND m_hwnd;
    HWND m_Title;
    HWND m_Text;
    HWND m_Retry;
    HFONT m_TitleFont;
    HFONT m_TextFont;
    HBRUSH m_Brush;
    FOLDER_WAIT_STATE m_State;
    RECT m_Spinner;
    UINT m_Frame;
};
