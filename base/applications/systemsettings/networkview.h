/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network content rendering
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "settings.h"

struct NetworkView
{
    ShellFrame::Canvas &Canvas;
    const ShellFrame::Theme &Theme;
    HFONT Label;
    HFONT Heading;

    NetworkView(ShellFrame::Canvas &canvas, const ShellFrame::Theme &theme, HFONT label, HFONT heading) :
        Canvas(canvas), Theme(theme), Label(label), Heading(heading)
    {
    }

    void Switch(const RECT &track, const SettingRow &row) const;
    void Row(const SettingGroup &group, size_t index, const RECT &rc, bool hot, bool pressed) const;

private:
    int Scale(int value) const { return Theme.Scale(value); }
    bool Dark() const { return Theme.IsDark() && !Theme.IsHighContrast(); }
    COLORREF Accent() const { return Dark() ? RGB(187, 175, 255) : Theme.Colors().Link; }
    void AdapterRow(const SettingRow &row, const RECT &rc) const;
    COLORREF Color(NetworkStatus status) const;
    void Text(const std::wstring &text, int left, int right, int center, HFONT font, COLORREF color, UINT align = DT_LEFT) const;
    void Glyph(LPCWSTR icon, int x, int center, int size, COLORREF color) const;
    int State(const SettingRow &row, int left, int right, int center) const;
};
