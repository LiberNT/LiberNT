/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How the entries of a menu look and how much room they need
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include "menulook.h"

/* A row: the space before the picture, between it and the text, and behind the text in front of the arrow */
#define PICTURE_LEFT 2
#define PICTURE_GAP 7
#define TEXT_GAP 6
#define BIG_TEXT_GAP 10
#define SMALL_ROW_SPACE 4

/* A line between two rows */
#define LINE_HEIGHT 8
#define LINE_TOP 3
#define LINE_INDENT 2

/* A menu bar: the space around a text, and a line between two of them */
#define BAR_TEXT_SPACE 8
#define BAR_ROW_SPACE 6
#define BAR_LINE_WIDTH 12
#define BAR_LINE_LEFT 5
#define BAR_LINE_INDENT 2

static VOID Fill(HDC Target, LONG Left, LONG Top, LONG Right, LONG Bottom, INT Color)
{
    const RECT Place = { Left, Top, Right, Bottom };

    FillRect(Target, &Place, GetSysColorBrush(Color));
}

CMenuLook::CMenuLook() :
    m_Rows(TRUE), m_Flat(FALSE), m_Font(NULL), m_FontHeight(0), m_TextHeight(0), m_TextGap(0), m_Height(0), m_Space(0),
    m_Picture()
{
}

CMenuLook::~CMenuLook()
{
    if (m_Font)
        DeleteObject(m_Font);
}

VOID CMenuLook::Load(BOOL Rows, BOOL BigPictures)
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    const HFONT Last = m_Font;
    TEXTMETRICW Text = {};
    HGDIOBJ Old;
    HDC Screen;

    m_Rows = Rows;
    SystemParametersInfoW(SPI_GETFLATMENU, 0, &m_Flat, 0);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    m_FontHeight = abs(Metrics.lfMenuFont.lfHeight);
    m_Font = CreateFontIndirectW(&Metrics.lfMenuFont);
    if (Last)
        DeleteObject(Last);

    Screen = GetDC(NULL);
    Old = SelectObject(Screen, m_Font);
    GetTextMetricsW(Screen, &Text);
    SelectObject(Screen, Old);
    ReleaseDC(NULL, Screen);
    m_TextHeight = Text.tmHeight;

    m_Pictures.Release();
    m_Picture.cx = m_Picture.cy = 0;
    if (!Rows)
    {
        m_Space = BAR_ROW_SPACE;
        m_Height = m_TextHeight + m_Space;
        return;
    }
    if (SUCCEEDED(SHGetImageList(BigPictures ? SHIL_LARGE : SHIL_SMALL, IID_PPV_ARGS(&m_Pictures))))
        m_Pictures->GetIconSize(reinterpret_cast<int *>(&m_Picture.cx), reinterpret_cast<int *>(&m_Picture.cy));
    m_Space = BigPictures ? 0 : SMALL_ROW_SPACE;
    m_Height = (m_Picture.cy > m_TextHeight ? m_Picture.cy : m_TextHeight) + m_Space;
    m_TextGap = BigPictures ? BIG_TEXT_GAP : TEXT_GAP;
}

LONG CMenuLook::TextLeft() const
{
    return m_Rows ? PICTURE_LEFT + m_Picture.cx + PICTURE_GAP : BAR_TEXT_SPACE;
}

SIZE CMenuLook::Measure(const CMenuEntry *Entry) const
{
    SIZE Size = { 0, m_Height };
    RECT Text = {};
    HGDIOBJ Old;
    HDC Screen;

    if (Entry->IsLine())
    {
        Size.cx = m_Rows ? 0 : BAR_LINE_WIDTH;
        Size.cy = m_Rows ? LINE_HEIGHT : m_Height;
        return Size;
    }
    Screen = GetDC(NULL);
    Old = SelectObject(Screen, m_Font);
    DrawTextW(Screen, Entry->Text(), -1, &Text, DT_CALCRECT | DT_SINGLELINE | (Entry->HasSigns() ? 0 : DT_NOPREFIX));
    SelectObject(Screen, Old);
    ReleaseDC(NULL, Screen);

    Size.cx = TextLeft() + Text.right;
    Size.cx += m_Rows ? m_TextGap + GetSystemMetrics(SM_CXMENUCHECK) + m_FontHeight / 2 : BAR_TEXT_SPACE;
    return Size;
}

VOID CMenuLook::PaintBackground(HDC Target, const RECT &Place) const
{
    FillRect(Target, &Place, GetSysColorBrush(COLOR_MENU));
}

/* Two shades make a line that is cut into the menu. Flat menus have a thin one */
VOID CMenuLook::PaintLine(HDC Target, const RECT &Place) const
{
    const LONG Left = Place.left, Top = Place.top, Right = Place.right, Bottom = Place.bottom;

    if (!m_Rows)
    {
        Fill(Target, Left + BAR_LINE_LEFT, Top + BAR_LINE_INDENT, Left + BAR_LINE_LEFT + 1, Bottom - BAR_LINE_INDENT, COLOR_3DSHADOW);
        Fill(Target, Left + BAR_LINE_LEFT + 1, Top + BAR_LINE_INDENT, Left + BAR_LINE_LEFT + 2, Bottom - BAR_LINE_INDENT, COLOR_3DHILIGHT);
        return;
    }
    PaintBackground(Target, Place);
    Fill(Target, Left + LINE_INDENT, Top + LINE_TOP, Right - LINE_INDENT, Top + LINE_TOP + 1, COLOR_3DSHADOW);
    if (!m_Flat)
        Fill(Target, Left + LINE_INDENT, Top + LINE_TOP + 1, Right - LINE_INDENT, Top + LINE_TOP + 2, COLOR_3DHILIGHT);
}

/* An entry that cannot be chosen has its picture without colors */
VOID CMenuLook::PaintPicture(HDC Target, const RECT &Place, INT Picture, BOOL Grey) const
{
    IMAGELISTDRAWPARAMS Draw = { sizeof(Draw) };

    if (!m_Pictures.p || Picture < 0)
        return;
    Draw.himl = Pictures();
    Draw.i = Picture;
    Draw.hdcDst = Target;
    Draw.x = Place.left + PICTURE_LEFT;
    Draw.y = (Place.top + Place.bottom - m_Picture.cy) / 2;
    Draw.rgbBk = CLR_NONE;
    Draw.rgbFg = CLR_NONE;
    Draw.fStyle = ILD_TRANSPARENT;
    Draw.fState = Grey ? ILS_SATURATE : ILS_NORMAL;
    ImageList_DrawIndirect(&Draw);
}

/* Lies on the picture, in the middle of a square at the start of the row. Its columns go down to the turn and up again behind it */
VOID CMenuLook::PaintCheck(HDC Target, const RECT &Place, INT Color) const
{
    const LONG Size = (GetSystemMetrics(SM_CXMENUCHECK) / 2) | 1, Thick = Size / 2, Turn = Thick - 1;
    const LONG Space = (Place.bottom - Place.top - Size) / 2, Left = Place.left + Space, Top = Place.top + Space;

    for (LONG i = 0; i < Size; i++)
    {
        const LONG Start = Top + Size - Thick - (i < Turn ? Turn - i : i - Turn);

        Fill(Target, Left + i, Start, Left + i + 1, Start + Thick, Color);
    }
}

/* The arrow points to the menu. Each column is two pixels shorter than the one before it */
VOID CMenuLook::PaintArrow(HDC Target, const RECT &Place, INT Color) const
{
    const LONG Height = (GetSystemMetrics(SM_CXMENUCHECK) / 2) | 1, Width = (Height + 1) / 2;
    const LONG Left = Place.right - m_FontHeight / 2 - Width, Top = (Place.top + Place.bottom - Height) / 2;

    for (LONG i = 0; i < Width; i++)
        Fill(Target, Left + i, Top + i, Left + i + 1, Top + Height - i, Color);
}

VOID CMenuLook::PaintText(HDC Target, const RECT &Place, const CMenuEntry *Entry, INT Color, BOOL HideSigns) const
{
    RECT Room = { Place.left + TextLeft(), Place.top, Place.right, Place.bottom };

    SetTextColor(Target, GetSysColor(Color));
    DrawTextW(Target, Entry->Text(), -1, &Room,
              DT_SINGLELINE | DT_VCENTER | DT_NOCLIP | (!Entry->HasSigns() ? DT_NOPREFIX : HideSigns ? DT_HIDEPREFIX : 0));
}

/* What is behind the text. An entry that is new has a color of its own. Only a menu bar that is not flat shows with an edge where the user is, and whether the menu there is open */
VOID CMenuLook::PaintGround(HDC Target, const RECT &Place, const CMenuEntry *Entry, DWORD State) const
{
    RECT Edge = Place;

    if (!(State & ENTRY_LIT))
    {
        if (m_Rows)
            FillRect(Target, &Place, GetSysColorBrush(Entry->IsNew() ? COLOR_INFOBK : COLOR_MENU));
        return;
    }
    if (!m_Rows && !m_Flat)
    {
        DrawEdge(Target, &Edge, State & ENTRY_OPEN ? BDR_SUNKENOUTER : BDR_RAISEDINNER, BF_RECT);
        return;
    }
    FillRect(Target, &Place, GetSysColorBrush(m_Rows && m_Flat ? COLOR_MENUHILIGHT : COLOR_HIGHLIGHT));
    if (m_Flat)
        FrameRect(Target, &Place, GetSysColorBrush(COLOR_HIGHLIGHT));
}

VOID CMenuLook::PaintEntry(HDC Target, const RECT &Place, const CMenuEntry *Entry, DWORD State) const
{
    const BOOL HideSigns = State & ENTRY_HIDES_SIGNS, Grey = !Entry->CanChoose();
    INT TextColor = COLOR_MENUTEXT, SignColor = COLOR_MENUTEXT;
    RECT Room = Place, Shadow;
    HGDIOBJ Old;

    if (Grey)
        State &= ~ENTRY_LIT;
    PaintGround(Target, Place, Entry, State);
    if ((State & ENTRY_LIT) && (m_Rows || m_Flat))
    {
        TextColor = COLOR_HIGHLIGHTTEXT;
        SignColor = m_Flat ? COLOR_MENUTEXT : COLOR_HIGHLIGHTTEXT;
    }
    else if ((State & ENTRY_LIT) && (State & ENTRY_OPEN))
    {
        OffsetRect(&Room, 1, 1);
    }

    Old = SelectObject(Target, m_Font);
    SetBkMode(Target, TRANSPARENT);
    if (Grey)
    {
        /* The light comes from the left, above */
        Shadow = Room;
        OffsetRect(&Shadow, 1, 1);
        PaintText(Target, Shadow, Entry, COLOR_3DHILIGHT, HideSigns);
        TextColor = COLOR_3DSHADOW;
    }
    PaintText(Target, Room, Entry, TextColor, HideSigns);
    SelectObject(Target, Old);

    if (!m_Rows)
        return;
    PaintPicture(Target, Place, Entry->Image(), Grey);
    if (Entry->IsChecked())
        PaintCheck(Target, Place, SignColor);
    if (Entry->HasMenu())
        PaintArrow(Target, Place, SignColor);
}
