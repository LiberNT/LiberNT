/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start screen tile layout, scrolling and keyboard navigation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

typedef struct _START_GRID
{
    INT Left, Top, Edge, Gap, GroupGap, Rows;
} START_GRID;

static inline START_GRID
StartGridLayout(INT Width, INT Height, INT Dpi)
{
    START_GRID Grid;
    INT Space;

    Dpi = max(96, min(Dpi, 480));
    Grid.Left = min(MulDiv(120, Dpi, 96), Width / 10);
    Grid.Top = min(MulDiv(150, Dpi, 96), Height / 4);
    Space = Height - Grid.Top - min(Height / 10, MulDiv(70, Dpi, 96));
    Grid.Gap = max(1, min(MulDiv(10, Dpi, 96), min(Height, Width) / 48));
    Grid.GroupGap = Grid.Gap * 5;
    Grid.Edge = max(1, min(MulDiv(120, Dpi, 96), min((Space - Grid.Gap) / 2,
                        (Width - 2 * Grid.Left - 3 * Grid.Gap) / 4)));
    Grid.Rows = max(1, min(6, (Space + Grid.Gap) / (Grid.Edge + Grid.Gap)));
    return Grid;
}

static inline RECT
StartGridTile(const START_GRID *Grid, INT Cell, BOOL Wide)
{
    INT Group = Cell / (Grid->Rows * 4);
    INT Pitch = Grid->Edge + Grid->Gap;
    RECT Tile;

    Tile.left = Grid->Left + Group * (Pitch * 4 + Grid->GroupGap) + (Cell % 4) * Pitch;
    Tile.top = Grid->Top + (Cell / 4 % Grid->Rows) * Pitch;
    Tile.right = Tile.left + Grid->Edge + (Wide ? Pitch : 0);
    Tile.bottom = Tile.top + Grid->Edge;
    return Tile;
}

static inline INT
StartGridScroll(INT Offset, INT Limit, const RECT *Tile, INT Width, INT Margin)
{
    if (Tile->left < Margin)
        Offset += Tile->left - Margin;
    else if (Tile->right > Width - Margin)
        Offset += Tile->right - Width + Margin;
    return max(0, min(Limit, Offset));
}

static inline INT
StartGridDistance(const RECT *From, const RECT *To, UINT Key)
{
    INT X = (To->left + To->right - From->left - From->right) / 2;
    INT Y = To->top - From->top;
    BOOL Across = (Key == VK_LEFT || Key == VK_RIGHT);
    INT Forward = Across ? X : Y;
    INT Side = Across ? Y : X;

    if (Key == VK_UP || Key == VK_LEFT)
        Forward = -Forward;
    if (Forward <= 0)
        return INT_MAX;
    return Forward + 3 * abs(Side);
}

static inline RECT
StartGridThumb(const RECT *Track, INT Offset, INT Limit, INT MinWidth)
{
    RECT Thumb = *Track;
    INT Width = Track->right - Track->left;
    if (Limit > 0 && Width > 1)
    {
        INT Size = min(Width - 1, max(MinWidth, MulDiv(Width, Width, Width + Limit)));
        Thumb.left += MulDiv(Width - Size, max(0, min(Limit, Offset)), Limit);
        Thumb.right = Thumb.left + Size;
    }
    return Thumb;
}

static inline INT
StartGridPage(INT Width, const START_GRID *Grid)
{
    INT Pitch = Grid->Edge + Grid->Gap;
    return Pitch * max(1, (Width - Grid->Gap) / Pitch);
}

static inline BOOL
StartGridKey(UINT Key, BOOL Text)
{
    switch (Key)
    {
        case VK_LEFT:
        case VK_RIGHT:
        case VK_HOME:
        case VK_END:
            return !Text;
        case VK_UP:
        case VK_DOWN:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_TAB:
            return TRUE;
        default:
            return FALSE;
    }
}
