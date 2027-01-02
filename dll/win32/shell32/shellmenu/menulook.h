/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How the entries of a menu look and how much room they need
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <commoncontrols.h>
#include "menuentry.h"

/* How an entry stands out from the others, and whether the letters for the keys are without their lines */
#define ENTRY_LIT 1
#define ENTRY_OPEN 2
#define ENTRY_HIDES_SIGNS 4

/* In a menu the entries are rows with a picture, a text and an arrow. In a menu bar they are only texts side by side */
class CMenuLook
{
public:
    CMenuLook();
    ~CMenuLook();

    /* Takes over what the user has set for menus. The last font goes, so the windows need the new one at once */
    VOID Load(BOOL Rows, BOOL BigPictures);

    BOOL IsFlat() const { return m_Flat; }
    HFONT Font() const { return m_Font; }
    HIMAGELIST Pictures() const { return reinterpret_cast<HIMAGELIST>(m_Pictures.p); }

    /* The height of everything but a line, how much of it is more than the text or the picture needs, and the size of one entry */
    LONG Height() const { return m_Height; }
    LONG Space() const { return m_Space; }
    SIZE Measure(const CMenuEntry *Entry) const;

    VOID PaintBackground(HDC Target, const RECT &Place) const;
    VOID PaintEntry(HDC Target, const RECT &Place, const CMenuEntry *Entry, DWORD State) const;
    VOID PaintLine(HDC Target, const RECT &Place) const;

private:
    LONG TextLeft() const;
    VOID PaintCheck(HDC Target, const RECT &Place, INT Color) const;
    VOID PaintGround(HDC Target, const RECT &Place, const CMenuEntry *Entry, DWORD State) const;
    VOID PaintPicture(HDC Target, const RECT &Place, INT Picture, BOOL Grey) const;
    VOID PaintArrow(HDC Target, const RECT &Place, INT Color) const;
    VOID PaintText(HDC Target, const RECT &Place, const CMenuEntry *Entry, INT Color, BOOL HideSigns) const;

    BOOL m_Rows;
    BOOL m_Flat;
    HFONT m_Font;
    LONG m_FontHeight;
    LONG m_TextHeight;
    LONG m_TextGap;
    LONG m_Height;
    LONG m_Space;
    SIZE m_Picture;
    CComPtr<IImageList> m_Pictures;
};
