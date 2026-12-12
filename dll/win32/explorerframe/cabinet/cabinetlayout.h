/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Explorer navigation and command band measurements
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#include <libernt/shellstyle.h>

typedef struct _CABINET_BANDS
{
    INT TabHeight, RibbonHeight;
    INT CommandTop, CommandHeight;
    INT AddressTop, AddressHeight, BoxHeight;
    INT ViewTop;
} CABINET_BANDS;

typedef struct _CABINET_FIELDS
{
    INT AddressWidth, SearchLeft, SearchWidth;
} CABINET_FIELDS;

static inline BOOL
CabinetAero(SHELL_DESKTOP_STYLE Style)
{
    return Style == DesktopVista || Style == DesktopSeven;
}

static inline CABINET_BANDS
CabinetMeasureBands(SHELL_DESKTOP_STYLE Style, INT Tabs, BOOL Expanded, UINT Dpi)
{
    CABINET_BANDS Bands;
    BOOL Metro = Style == DesktopMetro;
    BOOL Modern = Style == DesktopDefault;

    Bands.TabHeight = (Modern || Tabs > 1) ? MulDiv(40, Dpi, 96) : 0;
    Bands.RibbonHeight = Metro ? MulDiv(25, Dpi, 96) : 0;
    Bands.AddressHeight = MulDiv(Modern ? 48 : 36, Dpi, 96);
    Bands.BoxHeight = MulDiv(Modern ? 32 : 22, Dpi, 96);
    Bands.CommandHeight = MulDiv(Modern ? 55 : Metro ? (Expanded ? 92 : 0) : 32, Dpi, 96);
    Bands.CommandTop = Bands.TabHeight + (Metro ? Bands.RibbonHeight : Bands.AddressHeight);
    Bands.AddressTop = Bands.TabHeight + (Metro ? Bands.RibbonHeight + Bands.CommandHeight : 0);
    Bands.ViewTop = Bands.TabHeight + Bands.RibbonHeight + Bands.CommandHeight + Bands.AddressHeight;
    return Bands;
}

typedef struct _CABINET_RIBBON
{
    INT Tabs, Toggle, Legend;
} CABINET_RIBBON;

static inline CABINET_RIBBON
CabinetMeasureRibbon(const CABINET_BANDS *Bands, INT Width, INT Tabs, UINT Dpi)
{
    CABINET_RIBBON Layout;
    Layout.Toggle = Bands->RibbonHeight ? min(Width, MulDiv(26, Dpi, 96)) : 0;
    Layout.Tabs = min(Tabs, Width - Layout.Toggle);
    Layout.Legend = Bands->AddressTop - MulDiv(21, Dpi, 96);
    return Layout;
}

static inline CABINET_FIELDS
CabinetMeasureFields(SHELL_DESKTOP_STYLE Style, INT Width, INT Left, UINT Dpi)
{
    CABINET_FIELDS Fields;
    BOOL Modern = Style == DesktopDefault;
    INT Right = max(0, Width - MulDiv(Modern ? 13 : Style == DesktopVista ? 2 : Style == DesktopMetro ? 12 : 1, Dpi, 96));
    INT Gap = MulDiv(Modern ? 10 : Style == DesktopMetro ? 4 : 5, Dpi, 96);
    INT Room = max(0, Right - Left);
    INT Minimum = MulDiv(96, Dpi, 96);

    if (Modern)
        Fields.SearchWidth = min(MulDiv(300, Dpi, 96), max(MulDiv(140, Dpi, 96), (Width - MulDiv(214, Dpi, 96)) / 3));
    else
    {
        INT Search = Style == DesktopVista ? 238 : Style == DesktopSeven ? 241 : 208;
        Fields.SearchWidth = min(MulDiv(Search, Dpi, 96), max(Minimum, MulDiv(Room, 2, 5)));
    }
    Fields.SearchWidth = min(Fields.SearchWidth, max(0, Room - Minimum - Gap));
    if (Fields.SearchWidth < MulDiv(64, Dpi, 96))
        Fields.SearchWidth = 0;
    Fields.SearchLeft = Right - Fields.SearchWidth;
    Fields.AddressWidth = Fields.SearchWidth ? Room - Fields.SearchWidth - Gap : Room;
    return Fields;
}

static inline INT
CabinetFooter(SHELL_DESKTOP_STYLE Style, UINT Dpi)
{
    return CabinetAero(Style) ? MulDiv(Style == DesktopVista ? 70 : 53, Dpi, 96) : 0;
}

static inline RECT
CabinetFitWindow(SHELL_DESKTOP_STYLE Style, const RECT *Initial, const RECT *Work, UINT Dpi, BOOL Saved)
{
    RECT Result;
    LONG Width = Work->right - Work->left, Height = Work->bottom - Work->top;
    LONG PreferredWidth, PreferredHeight;

    if (Width <= 0 || Height <= 0)
        return *Initial;
    if (Saved && Initial->right > Initial->left && Initial->bottom > Initial->top)
    {
        Width = (LONG)min((LONGLONG)Initial->right - Initial->left, Width);
        Height = (LONG)min((LONGLONG)Initial->bottom - Initial->top, Height);
    }
    else
    {
        PreferredWidth = Style == DesktopVista ? 798 : Style == DesktopDefault ? 1000 : 888;
        PreferredHeight = Style == DesktopVista ? 598 : Style == DesktopDefault ? 680 : 620;
        Width = min(Width, MulDiv(PreferredWidth, Dpi, 96));
        Height = min(Height, MulDiv(PreferredHeight, Dpi, 96));
    }
    Result.left = min(max(Initial->left, Work->left), Work->right - Width);
    Result.top = min(max(Initial->top, Work->top), Work->bottom - Height);
    Result.right = Result.left + Width;
    Result.bottom = Result.top + Height;
    return Result;
}

static inline COLORREF
CabinetAddressColor(SHELL_DESKTOP_STYLE Style, BOOL Maximized, COLORREF Key, COLORREF Band)
{
    if (!CabinetAero(Style) || Key == CLR_INVALID)
        return Band;
    return Style == DesktopVista && Maximized ? RGB(13, 32, 51) : Key;
}

static inline COLORREF
CabinetTabBackground(SHELL_DESKTOP_STYLE Style, COLORREF Band)
{
    return Style == DesktopDefault ? CLR_INVALID : Band;
}

enum CABINET_PLACE
{
    CAB_FAVORITES,
    CAB_FIRST,
    CAB_SECOND,
    CAB_THIRD,
    CAB_MORE,
    CAB_FOLDERS,
    CAB_DOCUMENTS,
    CAB_MUSIC,
    CAB_PICTURES,
    CAB_VIDEOS,
    CAB_PLACE_COUNT
};

typedef struct _CABINET_PLACES
{
    INT Top[CAB_PLACE_COUNT], Height[CAB_PLACE_COUNT];
    INT TreeTop, TreeHeight;
    BOOL Compact;
} CABINET_PLACES;

static inline CABINET_PLACES
CabinetMeasurePlaces(SHELL_DESKTOP_STYLE Style, BOOL Enabled, BOOL Favorites, BOOL Folders, INT Height, UINT Dpi)
{
    CABINET_PLACES Layout = {{0}, {0}, 0, 0, FALSE};
    BOOL Vista = Style == DesktopVista;
    INT Top = 0, First, Second, Line, End;
    UINT i;

    Layout.TreeHeight = Height;
    if (!Enabled || Style == DesktopDefault || Height < MulDiv(76, Dpi, 96))
        return Layout;

    First = MulDiv(Vista ? 31 : 21, Dpi, 96);
    Second = MulDiv(Vista ? 24 : 21, Dpi, 96);
    Line = MulDiv(Vista ? 22 : 21, Dpi, 96);
    Layout.Compact = Height < MulDiv(Vista ? 190 : 281, Dpi, 96);
    if (!Vista && !Layout.Compact)
        Top = MulDiv(8, Dpi, 96);

    Layout.Top[CAB_FAVORITES] = Top;
    Layout.Height[CAB_FAVORITES] = First;
    Top += First;
    End = Vista ? CAB_MORE : CAB_THIRD;
    if (Favorites && !Layout.Compact)
    {
        for (i = CAB_FIRST; i <= (UINT)End; ++i)
        {
            Layout.Top[i] = Top;
            Layout.Height[i] = Line;
            Top += Line;
        }
    }
    if (!Layout.Compact)
        Top += MulDiv(Vista ? 2 : 21, Dpi, 96);
    if (Vista && !Folders)
        Top = Height - Second;
    Layout.Top[CAB_FOLDERS] = Top;
    Layout.Height[CAB_FOLDERS] = Second;
    Top += Second;
    if (!Vista && !Layout.Compact)
    {
        if (Folders)
        {
            for (i = CAB_DOCUMENTS; i <= CAB_VIDEOS; ++i)
            {
                Layout.Top[i] = Top;
                Layout.Height[i] = Line;
                Top += Line;
            }
        }
        Top += Line;
    }
    Layout.TreeTop = Top;
    Layout.TreeHeight = Height - Top;
    return Layout;
}
