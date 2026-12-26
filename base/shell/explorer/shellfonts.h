/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start menu and themed tray clock font metrics
 */

#pragma once

static inline LONG ShellFontHeight(LONG Height, INT Dpi)
{
    LONG Limit = -MulDiv(16, Dpi, 96);
    return Height < 0 ? max(Height, Limit) : -MulDiv(12, Dpi, 96);
}

static inline HFONT ShellMenuFont(const NONCLIENTMETRICSW *Metrics, INT Dpi, LOGFONTW *Font)
{
    *Font = Metrics->lfMenuFont;
    lstrcpyW(Font->lfFaceName, L"Segoe UI");
    Font->lfHeight = ShellFontHeight(Font->lfHeight, Dpi);
    Font->lfWeight = FW_NORMAL;
    Font->lfItalic = FALSE;
    Font->lfQuality = ANTIALIASED_QUALITY;
    return CreateFontIndirectW(Font);
}

static inline HFONT ShellClockFont(const NONCLIENTMETRICSW *Metrics, INT Dpi)
{
    LONG Height = ShellFontHeight(Metrics->lfCaptionFont.lfHeight, Dpi);
    return CreateFontW(Height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                       DEFAULT_PITCH, L"Segoe UI");
}

static inline void ShellTileLayout(INT Dpi, LONG LineHeight, const RECT *Cell, RECT *Icon, RECT *Text)
{
    LONG Lift = min(MulDiv(8, Dpi, 96), max(0L, 2 * LineHeight - MulDiv(32, Dpi, 96)));
    LONG Shrink = LineHeight > MulDiv(16, Dpi, 96) ? MulDiv(4, Dpi, 96) : 0;
    LONG Size = MulDiv(32, Dpi, 96) - Shrink;
    LONG Left = (Cell->left + Cell->right - Size) / 2;
    LONG Top = Cell->top + MulDiv(10, Dpi, 96) - Lift;
    LONG Margin = MulDiv(4, Dpi, 96);
    SetRect(Icon, Left, Top, Left + Size, Top + Size);
    SetRect(Text, Cell->left + Margin, Cell->top + MulDiv(46, Dpi, 96) - Lift - Shrink,
            Cell->right - Margin, Cell->bottom - MulDiv(2, Dpi, 96));
}
