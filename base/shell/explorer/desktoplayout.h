/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desktop style measurements and corner activation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#include <libernt/shellstyle.h>

static inline HFONT
ShellCreateClockFont(INT Height, BOOL Light)
{
    return CreateFontW(-Height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, Light ? DEFAULT_QUALITY : ANTIALIASED_QUALITY,
                       DEFAULT_PITCH, L"Segoe UI");
}

static inline HFONT
ShellCreateCharmFont(HDC Dc, LPCWSTR Text, const RECT *Bounds, INT Pixels, INT Weight)
{
    INT Width = Bounds->right - Bounds->left, Height = Bounds->bottom - Bounds->top;

    if (Width <= 0 || Height <= 0 || Pixels <= 0)
        return NULL;

    /* Leave space between the clock and the localized day and date. */
    Width -= min(Width / 8, Pixels / 3);
    for (;;)
    {
        RECT Size = {0, 0, 0, 0};
        HFONT Font, Old;
        INT Fit;

        Font = CreateFontW(-Pixels, 0, 0, 0, Weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                           DEFAULT_PITCH, L"Segoe UI");
        if (!Font)
            return NULL;
        Old = (HFONT)SelectObject(Dc, Font);
        if (!Old)
        {
            DeleteObject(Font);
            return NULL;
        }
        DrawTextW(Dc, Text, -1, &Size, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(Dc, Old);
        if (Pixels == 1 || (Size.right <= Width && Size.bottom <= Height))
            return Font;

        /* Recheck the fitted size because GDI rounds individual glyph advances. */
        Fit = Pixels - 1;
        if (Size.right > Width)
            Fit = min(Fit, MulDiv(Pixels, Width, Size.right));
        if (Size.bottom > Height)
            Fit = min(Fit, MulDiv(Pixels, Height, Size.bottom));
        DeleteObject(Font);
        Pixels = max(1, Fit);
    }
}

static inline INT
ShellDesktopButtonWidth(SHELL_DESKTOP_STYLE Style)
{
    switch (Style)
    {
        case DesktopVista:
            return 0;
        case DesktopSeven:
            return 15;
        case DesktopMetro:
            return 7;
        default:
            return 12;
    }
}

static inline INT
ShellTaskButtonLimit(SHELL_DESKTOP_STYLE Style, BOOL Grouped, INT Dpi, INT DefaultWidth)
{
    if (Style == DesktopVista)
        return MulDiv(160, Dpi, 96);
    return Grouped ? MulDiv(62, Dpi, 96) : DefaultWidth;
}

static inline RECT
ShellCharmButton(INT Width, INT Height, INT Index)
{
    INT Edge = min(Width, Height / 5);
    RECT Item = {0, (Height - Edge * 5) / 2 + Index * Edge, Width, 0};

    Item.bottom = Item.top + Edge;
    return Item;
}

static inline BOOL
ShellInCharmCorner(const RECT *Monitor, POINT Cursor, INT Edge)
{
    return PtInRect(Monitor, Cursor) && Cursor.x >= Monitor->right - Edge &&
           (Cursor.y < Monitor->top + Edge || Cursor.y >= Monitor->bottom - Edge);
}

static inline BOOL
ShellArmCharms(const RECT *Monitor, POINT Cursor, INT Edge, BOOL *Armed)
{
    BOOL Active = *Armed;
    *Armed = ShellInCharmCorner(Monitor, Cursor, Edge);
    if (!Active || *Armed || !PtInRect(Monitor, Cursor) || Cursor.x < Monitor->right - 8 * Edge)
        return FALSE;
    if (Cursor.y < Monitor->top + 3 * Edge || Cursor.y >= Monitor->bottom - 3 * Edge)
    {
        *Armed = TRUE;
        return FALSE;
    }
    return TRUE;
}

static inline INT
ShellClockWidth(SHELL_DESKTOP_STYLE Style, INT Text, INT Pad, INT Bell)
{
    return Text + 2 * Pad + (Style == DesktopDefault ? Pad + Bell : 0);
}

static inline RECT
ShellStartEditRect(RECT Search, INT Edge, INT Height, BOOL Visible)
{
    INT Left = Search.left + Edge / 4;
    INT Top = (Search.top + Search.bottom - Height) / 2;
    INT Width = max(1, Search.right - Search.left - MulDiv(42, Edge, 24));
    RECT Field = { Left, Top, Left + Width, Top + Height };

    if (!Visible)
        OffsetRect(&Field, -Field.right - 1, 0);
    return Field;
}
