/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Two-column glass Start menu for global themes that name the aerostart launcher
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <commctrl.h>
#include <windowsx.h>
#include <math.h>
#include <dwmapi.h>
#include <shellframe.h>
#include <libernt/aerolight.h>
#include <libernt/dwmframe.h>

#define AS_WIDTH 411
#define AS_BODY_HEIGHT 476
#define AS_OVERHANG 26
#define AS_HEIGHT (AS_OVERHANG + AS_BODY_HEIGHT)
#define AS_EDIT 100
#define AS_ROW 38
#define AS_TREE_ROW 19
#define AS_DEFAULTS -1
#define AS_HELP -2

enum ASVIEW
{
    ASV_MAIN,
    ASV_TREE,
    ASV_SEARCH
};

enum ASKIND
{
    ASK_APP,
    ASK_FOLDER,
    ASK_SWITCH,
    ASK_PLACE,
    ASK_SHUTDOWN,
    ASK_ARROW
};

struct ASROW
{
    ASKIND Kind;
    RECT rc;
    SM2ITEM *Item;
    INT Data;
    INT Depth;
};

struct ASICON
{
    SM2ITEM *Item;
    INT Size;
    HICON Icon;
};

struct ASSTOP
{
    INT Y;
    BYTE Level;
    BYTE Light;
    BYTE Tint[3];
};

/* From the top of the menu to its bottom: the share of the desktop the glass lets through, the share of the reflections in
   percent and the colour the glass adds. */
static const ASSTOP g_AsGlass[] =
{
    { 0, 147, 69, { 14, 17, 24 } }, { 12, 141, 68, { 14, 18, 25 } }, { 24, 132, 67, { 14, 18, 26 } },
    { 48, 115, 53, { 15, 20, 28 } }, { 72, 89, 46, { 15, 23, 32 } }, { 96, 74, 40, { 15, 24, 33 } },
    { 120, 64, 35, { 16, 25, 35 } }, { 156, 50, 29, { 16, 27, 37 } }, { 192, 40, 25, { 16, 28, 39 } },
    { 228, 36, 25, { 16, 28, 39 } }, { 264, 39, 28, { 16, 28, 38 } }, { 300, 50, 33, { 16, 26, 36 } },
    { 336, 66, 39, { 16, 25, 34 } }, { 360, 79, 42, { 16, 24, 33 } }, { 384, 92, 43, { 16, 23, 32 } },
    { 408, 110, 48, { 17, 22, 30 } }, { 432, 142, 48, { 18, 21, 28 } }, { 444, 155, 54, { 18, 21, 27 } },
    { 456, 168, 59, { 19, 19, 25 } }, { 466, 175, 56, { 19, 20, 26 } }, { 475, 181, 52, { 19, 22, 30 } }
};

/* The Shut down button by rows of 22: white and black on its face and black on its outline, in percent. */
static const struct { BYTE White; BYTE Black; BYTE Line; } g_AsButton[] =
{
    { 0, 0, 30 }, { 70, 2, 16 }, { 50, 4, 28 }, { 42, 5, 33 }, { 37, 6, 33 }, { 33, 9, 33 }, { 30, 9, 34 }, { 26, 9, 37 },
    { 22, 14, 42 }, { 18, 15, 46 }, { 12, 17, 52 }, { 0, 17, 65 }, { 0, 13, 51 }, { 0, 12, 47 }, { 0, 12, 43 }, { 0, 10, 38 },
    { 0, 9, 33 }, { 0, 7, 32 }, { 0, 6, 31 }, { 4, 0, 26 }, { 37, 0, 14 }, { 0, 0, 30 }
};

static const struct
{
    UINT Label;
    INT Place;
    INT Y;
} g_AsPlaces[] =
{
    { 0, SM2C_PROFILE, 44 },
    { IDS_SM2_DOCUMENTS, SM2C_DOCUMENTS, 79 },
    { IDS_SM2_PICTURES, SM2C_PICTURES, 114 },
    { IDS_SM2_MUSIC, SM2C_MUSIC, 149 },
    { IDS_SM2_GAMES, SM2C_GAMES, 187 },
    { IDS_SM2_COMPUTER, SM2C_COMPUTER, 222 },
    { IDS_AS_CONTROLPANEL, SM2C_CONTROL, 260 },
    { IDS_AS_DEVICES, SM2C_PRINTERS, 295 },
    { IDS_AS_DEFAULTS, AS_DEFAULTS, 330 },
    { IDS_AS_HELP, AS_HELP, 365 }
};

typedef CWinTraits<WS_POPUP | WS_CLIPCHILDREN, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED> CAeroStartTraits;

class CAeroStartWnd : public CWindowImpl<CAeroStartWnd, CWindow, CAeroStartTraits>
{
public:
    DECLARE_WND_CLASS_EX(L"LiberNTAeroStart", 0, COLOR_WINDOW)

    ITrayWindow *m_Tray;
    HWND m_hwndTray;
    HWND m_hwndEdit;
    HFONT m_hFont;
    HFONT m_hCue;
    HFONT m_hGlassFont;
    HBRUSH m_hWhite;
    SM2_DATA m_Data;
    CAtlArray<ASROW> m_Rows;
    CAtlArray<ASICON> m_Icons;
    ASVIEW m_View;
    INT m_Dpi;
    INT m_Hot;
    INT m_Scroll;
    INT m_ScrollMax;
    INT m_Edge;
    BOOL m_bTracking;
    BOOL m_bInMenu;
    ULONGLONG m_LastDismiss;
    HBITMAP m_hbmFrame;
    ULONG *m_Bits;
    POINT m_Origin;
    SIZE m_Screen;

    CAeroStartWnd() :
        m_Tray(NULL), m_hwndTray(NULL), m_hwndEdit(NULL), m_hFont(NULL), m_hCue(NULL), m_hGlassFont(NULL),
        m_hWhite(CreateSolidBrush(RGB(255, 255, 255))), m_View(ASV_MAIN), m_Dpi(96), m_Hot(-1), m_Scroll(0),
        m_ScrollMax(0), m_Edge(ABE_BOTTOM), m_bTracking(FALSE), m_bInMenu(FALSE), m_LastDismiss(0), m_hbmFrame(NULL),
        m_Bits(NULL)
    {
        ZeroMemory(&m_Data, sizeof(m_Data));
        ZeroMemory(&m_Origin, sizeof(m_Origin));
        ZeroMemory(&m_Screen, sizeof(m_Screen));
    }

    ~CAeroStartWnd()
    {
        ClearIcons();
        if (m_hFont)
            DeleteObject(m_hFont);
        if (m_hCue)
            DeleteObject(m_hCue);
        if (m_hGlassFont)
            DeleteObject(m_hGlassFont);
        if (m_hWhite)
            DeleteObject(m_hWhite);
        if (m_hbmFrame)
            DeleteObject(m_hbmFrame);
    }

    INT Sc(INT Value) const
    {
        return MulDiv(Value, m_Dpi, 96);
    }

    RECT Box(INT Left, INT Top, INT Right, INT Bottom) const
    {
        RECT rc = { Sc(Left), Sc(Top + AS_OVERHANG), Sc(Right), Sc(Bottom + AS_OVERHANG) };

        return rc;
    }

    VOID ClearIcons()
    {
        for (SIZE_T i = 0; i < m_Icons.GetCount(); i++)
        {
            if (m_Icons[i].Icon)
                DestroyIcon(m_Icons[i].Icon);
        }
        m_Icons.SetCount(0);
    }

    HICON ItemIcon(SM2ITEM *Item, INT Size)
    {
        ASICON Entry = { Item, Size, NULL };

        for (SIZE_T i = 0; i < m_Icons.GetCount(); i++)
        {
            if (m_Icons[i].Item == Item && m_Icons[i].Size == Size)
                return m_Icons[i].Icon;
        }
        if (Item->bFolder)
        {
            SHSTOCKICONINFO Info = { sizeof(Info) };

            if (SUCCEEDED(SHGetStockIconInfo(SIID_FOLDER, SHGSI_ICONLOCATION, &Info)))
                PrivateExtractIconsW(Info.szPath, Info.iIcon, Size, Size, &Entry.Icon, NULL, 1, 0);
        }
        else
            Entry.Icon = StartMenu2_LoadItemIcon(Item, Size);
        m_Icons.Add(Entry);
        return Entry.Icon;
    }

    VOID Over(INT x, INT y, COLORREF Color, INT Alpha)
    {
        ULONG *Pixel, Old, Keep = 255 - Alpha;

        if (x < 0 || y < 0 || x >= Sc(AS_WIDTH) || y >= Sc(AS_HEIGHT) || Alpha <= 0)
            return;
        Pixel = m_Bits + (SIZE_T)y * Sc(AS_WIDTH) + x;
        Old = *Pixel;
        *Pixel = ((Alpha + ((Old >> 24) * Keep + 127) / 255) << 24) |
                 (((GetRValue(Color) * Alpha + ((Old >> 16) & 0xFF) * Keep + 127) / 255) << 16) |
                 (((GetGValue(Color) * Alpha + ((Old >> 8) & 0xFF) * Keep + 127) / 255) << 8) |
                 ((GetBValue(Color) * Alpha + (Old & 0xFF) * Keep + 127) / 255);
    }

    static INT Cover(const RECT &rc, INT Radius, INT x, INT y, BOOL SquareFoot = FALSE)
    {
        double dx = 0, dy = 0, Distance;

        if (x < rc.left || y < rc.top || x >= rc.right || y >= rc.bottom)
            return 0;
        if (x < rc.left + Radius)
            dx = rc.left + Radius - (x + 0.5);
        else if (x >= rc.right - Radius)
            dx = x + 0.5 - (rc.right - Radius);
        if (y < rc.top + Radius)
            dy = rc.top + Radius - (y + 0.5);
        else if (y >= rc.bottom - Radius && !SquareFoot)
            dy = y + 0.5 - (rc.bottom - Radius);
        if (dx <= 0 || dy <= 0)
            return 255;
        Distance = Radius + 0.5 - sqrt(dx * dx + dy * dy);
        return Distance <= 0 ? 0 : Distance >= 1 ? 255 : (INT)(Distance * 255 + 0.5);
    }

    static COLORREF Mix(COLORREF From, COLORREF To, INT Step, INT Count)
    {
        Count = max(1, Count);
        return RGB(GetRValue(From) + (GetRValue(To) - GetRValue(From)) * Step / Count,
                   GetGValue(From) + (GetGValue(To) - GetGValue(From)) * Step / Count,
                   GetBValue(From) + (GetBValue(To) - GetBValue(From)) * Step / Count);
    }

    VOID Fill(const RECT &rc, INT Radius, COLORREF Top, COLORREF Bottom, INT AlphaTop = 255, INT AlphaBottom = 255)
    {
        INT Last = rc.bottom - rc.top - 1;

        for (INT y = rc.top; y < rc.bottom; y++)
        {
            COLORREF Color = Mix(Top, Bottom, y - rc.top, Last);
            INT Alpha = AlphaTop + (AlphaBottom - AlphaTop) * (y - rc.top) / max(1, Last);

            for (INT x = rc.left; x < rc.right; x++)
                Over(x, y, Color, Alpha * Cover(rc, Radius, x, y) / 255);
        }
    }

    VOID Outline(const RECT &rc, INT Radius, COLORREF Color, INT Alpha, BOOL SquareFoot = FALSE)
    {
        RECT rcInner = rc;

        InflateRect(&rcInner, -1, -1);
        for (INT y = rc.top; y < rc.bottom; y++)
        {
            for (INT x = rc.left; x < rc.right; x++)
            {
                INT Edge = Cover(rc, Radius, x, y, SquareFoot) - Cover(rcInner, max(0, Radius - 1), x, y, SquareFoot);

                if (Edge > 0)
                    Over(x, y, Color, Alpha * Edge / 255);
            }
        }
    }

    static VOID GlassAt(INT y, float *Values)
    {
        SIZE_T i = 1;
        float t;

        while (i < _countof(g_AsGlass) - 1 && y > g_AsGlass[i].Y)
            i++;
        const ASSTOP &a = g_AsGlass[i - 1], &b = g_AsGlass[i];
        t = min(1.0f, (float)(y - a.Y) / (b.Y - a.Y));
        Values[0] = a.Level + (b.Level - a.Level) * t;
        Values[1] = (a.Light + (b.Light - a.Light) * t) / 100.0f;
        for (INT c = 0; c < 3; c++)
            Values[2 + c] = a.Tint[c] + (b.Tint[c] - a.Tint[c]) * t;
    }

    VOID PaintGlass()
    {
        RECT rcBody = Box(0, 0, AS_WIDTH, AS_BODY_HEIGHT), rcInner = rcBody, rc;
        INT Radius = Sc(6);

        ZeroMemory(m_Bits, (SIZE_T)Sc(AS_WIDTH) * Sc(AS_HEIGHT) * sizeof(ULONG));
        InflateRect(&rcInner, -1, -1);
        for (INT y = rcInner.top; y < rcInner.bottom; y++)
        {
            float Glass[5];

            GlassAt(MulDiv(y - rcBody.top, 96, m_Dpi), Glass);
            for (INT x = rcInner.left; x < rcInner.right; x++)
            {
                float Light = Glass[1] * AeroLight((m_Origin.x + x) * 1024.0f / max(1, m_Screen.cx),
                                                   (m_Origin.y + y) * 768.0f / max(1, m_Screen.cy),
                                                   (m_Origin.x + Sc(AS_WIDTH) / 2) * 1024.0f / max(1, m_Screen.cx));
                float Share = Cover(rcInner, Radius - 1, x, y, TRUE) / 255.0f;
                ULONG Pixel = (ULONG)((255.0f - Glass[0]) * Share + 0.5f) << 24;

                for (INT c = 0; c < 3; c++)
                    Pixel |= (ULONG)((Glass[2 + c] + Light) * Share + 0.5f) << (16 - 8 * c);
                m_Bits[(SIZE_T)y * Sc(AS_WIDTH) + x] = Pixel;
            }
        }
        Outline(rcBody, Radius, RGB(5, 0, 0), 178, TRUE);
        Outline(rcInner, Radius - 1, RGB(255, 255, 255), 66, TRUE);

        rc = Box(7, 7, 261, 469);
        Outline(rc, Sc(6), RGB(255, 255, 255), 60);
        InflateRect(&rc, -1, -1);
        Outline(rc, Sc(5), RGB(66, 70, 72), 150);
        InflateRect(&rc, -1, -1);
        Fill(rc, Sc(3), RGB(255, 255, 255), RGB(255, 255, 255));
        rc.top = Sc(422 + AS_OVERHANG);
        Fill(rc, Sc(3), RGB(241, 245, 251), RGB(241, 245, 251));
        rc = Box(9, 422, 259, 425);
        Fill(rc, 0, RGB(204, 217, 234), RGB(232, 238, 247));
        rc = Box(9, 425, 259, 428);
        Fill(rc, 0, RGB(237, 242, 249), RGB(241, 245, 251));
        rc = Box(20, 391, 252, 392);
        Fill(rc, 0, RGB(214, 229, 245), RGB(214, 229, 245));

        rc = Box(21, 434, 243, 456);
        Fill(rc, 0, RGB(255, 255, 255), RGB(255, 255, 255));
        Outline(rc, 0, RGB(173, 173, 175), 255);
        rc.bottom = rc.top + 1;
        Fill(rc, 0, RGB(63, 64, 64), RGB(63, 64, 64));

        rc = Box(274, 185, 398, 186);
        Fill(rc, 0, RGB(255, 255, 255), RGB(255, 255, 255), 28, 28);
        rc = Box(274, 258, 398, 259);
        Fill(rc, 0, RGB(255, 255, 255), RGB(255, 255, 255), 28, 28);

        PaintButtons(Box(267, 434, 361, 456), Sc(338));

        for (SIZE_T i = 0; i < m_Rows.GetCount(); i++)
        {
            if ((INT)i != m_Hot)
                continue;
            if (m_Rows[i].Kind == ASK_PLACE)
            {
                Fill(m_Rows[i].rc, Sc(3), RGB(255, 255, 255), RGB(255, 255, 255), 56, 28);
                Outline(m_Rows[i].rc, Sc(3), RGB(0, 0, 0), 120);
            }
            else if (m_Rows[i].Kind <= ASK_SWITCH)
            {
                RECT rcHot = m_Rows[i].rc;

                Fill(rcHot, Sc(2), RGB(210, 230, 252), RGB(180, 213, 252));
                Outline(rcHot, Sc(2), RGB(112, 153, 201), 255);
                InflateRect(&rcHot, -1, -1);
                Outline(rcHot, Sc(1), RGB(232, 241, 253), 255);
            }
        }

        rc = Box(307, -25, 364, 32);
        Outline(rc, Sc(5), RGB(0, 0, 0), 150);
        InflateRect(&rc, -1, -1);
        Fill(rc, Sc(4), RGB(210, 229, 243), RGB(107, 153, 187), 235, 235);
        Outline(rc, Sc(4), RGB(255, 255, 255), 225);
        rc = Box(311, -21, 360, 28);
        Fill(rc, 0, RGB(200, 224, 255), RGB(140, 186, 247));
        Outline(rc, 0, RGB(90, 97, 101), 255);
    }

    BOOL IsHot(ASKIND Kind) const
    {
        return m_Hot >= 0 && m_Hot < (INT)m_Rows.GetCount() && m_Rows[m_Hot].Kind == Kind;
    }

    VOID PaintButtons(const RECT &rc, INT Split)
    {
        INT One = max(1, Sc(1)), Height = rc.bottom - rc.top, Rows = _countof(g_AsButton);

        for (INT y = rc.top; y < rc.bottom; y++)
        {
            INT Row = min(Rows - 1, (y - rc.top) * Rows / max(1, Height));

            for (INT x = rc.left; x < rc.right; x++)
            {
                BOOL Hot = IsHot(x < Split ? ASK_SHUTDOWN : ASK_ARROW);
                INT Left = (x < Split ? x - rc.left : x - Split) / One, Right = ((x < Split ? Split : rc.right - One) - 1 - x) / One;
                INT End = min(x - rc.left, rc.right - 1 - x) / One, Edge = min(Left - 1, Right);

                if (Row == 0 || Row == Rows - 1)
                {
                    Over(x, y, RGB(0, 0, 0), End ? 77 : 38);
                    continue;
                }
                if (End == 0 || (x >= Split && x < Split + One))
                {
                    Over(x, y, RGB(0, 0, 0), g_AsButton[Row].Line * 255 / 100);
                    continue;
                }
                if (End == 1 && (Row == 1 || Row == Rows - 2))
                {
                    Over(x, y, RGB(255, 255, 255), 38);
                    continue;
                }
                Over(x, y, RGB(0, 0, 0), g_AsButton[Row].Black * 255 / 100);
                Over(x, y, RGB(255, 255, 255), g_AsButton[Row].White * 255 / 100);
                if (Row > 1 && Row < Rows - 2)
                    Over(x, y, RGB(255, 255, 255), Edge == 0 ? 71 : Edge == 1 ? 15 : 0);
                if (Hot)
                    Over(x, y, RGB(170, 220, 255), 56);
            }
        }
    }

    VOID Text(HDC hdc, PCWSTR psz, RECT rc, COLORREF Color, UINT Flags = DT_LEFT)
    {
        SetTextColor(hdc, Color);
        DrawTextW(hdc, psz, -1, &rc, Flags | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    VOID Arrow(HDC hdc, INT x, INT y, BOOL bLeft, COLORREF Color)
    {
        INT Size = Sc(4);
        POINT Points[3] = { { bLeft ? x + Size : x, y - Size }, { bLeft ? x + Size : x, y + Size },
                            { bLeft ? x : x + Size, y } };
        HBRUSH hbr = CreateSolidBrush(Color);
        HPEN hPen = CreatePen(PS_SOLID, 1, Color);
        HGDIOBJ hOldBrush = SelectObject(hdc, hbr), hOldPen = SelectObject(hdc, hPen);

        Polygon(hdc, Points, 3);
        SelectObject(hdc, hOldPen);
        SelectObject(hdc, hOldBrush);
        DeleteObject(hPen);
        DeleteObject(hbr);
    }

    VOID PaintContent(HDC hdc)
    {
        HGDIOBJ hOld = SelectObject(hdc, m_hFont);
        WCHAR szText[128];
        RECT rc;

        for (SIZE_T i = 0; i < m_Rows.GetCount(); i++)
        {
            const ASROW &Row = m_Rows[i];

            rc = Row.rc;
            SelectObject(hdc, m_hFont);
            switch (Row.Kind)
            {
                case ASK_APP:
                case ASK_FOLDER:
                {
                    INT Size = m_View == ASV_MAIN ? Sc(32) : Sc(16);
                    HICON hIcon = ItemIcon(Row.Item, Size);
                    INT x = Sc((m_View == ASV_MAIN ? 13 : 12) + Row.Depth * 16);

                    if (hIcon)
                        DrawIconEx(hdc, x, (rc.top + rc.bottom - Size) / 2, hIcon, Size, Size, 0, NULL, DI_NORMAL);
                    rc.left = Sc((m_View == ASV_MAIN ? 51 : 33) + Row.Depth * 16);
                    Text(hdc, Row.Item->szName, rc, RGB(0, 0, 0));
                    break;
                }
                case ASK_SWITCH:
                    LoadStringW(hExplorerInstance, m_View == ASV_MAIN ? IDS_SM2_ALLPROGRAMS : IDS_SM2_BACK, szText,
                                _countof(szText));
                    Arrow(hdc, Sc(20), (rc.top + rc.bottom) / 2, m_View != ASV_MAIN, RGB(0, 0, 0));
                    rc.left = Sc(49);
                    Text(hdc, szText, rc, RGB(0, 0, 0));
                    break;
                case ASK_PLACE:
                    if (g_AsPlaces[Row.Data].Label)
                        LoadStringW(hExplorerInstance, g_AsPlaces[Row.Data].Label, szText, _countof(szText));
                    else
                        StringCchCopyW(szText, _countof(szText), m_Data.UserName ? m_Data.UserName : L"");
                    SelectObject(hdc, m_hGlassFont);
                    rc.left = Sc(274);
                    rc.bottom -= Sc(2);
                    Text(hdc, szText, rc, RGB(255, 255, 255));
                    break;
                case ASK_SHUTDOWN:
                    LoadStringW(hExplorerInstance, IDS_SM2_SHUTDOWN, szText, _countof(szText));
                    rc.bottom -= Sc(2);
                    SelectObject(hdc, m_hGlassFont);
                    Text(hdc, szText, rc, RGB(255, 255, 255), DT_CENTER);
                    break;
                case ASK_ARROW:
                    ShellAeroPaintPlay(hdc, Sc(347), (rc.top + rc.bottom) / 2, Sc(96));
                    break;
            }
        }
        if (m_View == ASV_SEARCH && m_Rows.GetCount() && m_Rows[0].Kind == ASK_PLACE)
        {
            LoadStringW(hExplorerInstance, IDS_SM2_NOMATCH, szText, _countof(szText));
            Text(hdc, szText, Box(20, 12, 252, 34), RGB(109, 109, 109));
        }
        /* TODO: show the account picture; the tile carries the initial of the user name until then */
        szText[0] = m_Data.UserName ? m_Data.UserName[0] : UNICODE_NULL;
        szText[1] = UNICODE_NULL;
        CharUpperBuffW(szText, 1);
        Text(hdc, szText, Box(312, -20, 359, 27), RGB(0, 0, 0), DT_CENTER);
        ShellAeroPaintMagnifier(hdc, Sc(224), Sc(439 + AS_OVERHANG), Sc(96));
        SelectObject(hdc, hOld);
        ShellPlasmaPrintChildren(m_hWnd, hdc, RGB(0, 0, 0));
    }

    static VOID ContentThunk(PVOID Context, HDC hdc)
    {
        ((CAeroStartWnd *)Context)->PaintContent(hdc);
    }

    VOID Redraw()
    {
        INT Width = Sc(AS_WIDTH), Height = Sc(AS_HEIGHT);
        SHELL_PLASMA_LAYER Layer;

        if (!m_hbmFrame)
        {
            BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };

            m_hbmFrame = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (PVOID *)&m_Bits, NULL, 0);
            if (!m_hbmFrame)
                return;
        }
        GdiFlush();
        PaintGlass();
        if (ShellRenderPlasmaLayer(Width, Height, ContentThunk, this, &Layer))
        {
            ShellBlendPlasmaLayer(m_hbmFrame, &Layer, 0, 255);
            ShellFreePlasmaLayer(&Layer);
        }
        ShellPresentLayered(m_hWnd, m_hbmFrame, Width, Height);
    }

    VOID Blur()
    {
        DWM_BLURBEHIND Behind = { DWM_BB_ENABLE | DWM_BB_BLURREGION, TRUE, NULL, FALSE };
        RECT rc = Box(0, 0, AS_WIDTH, AS_BODY_HEIGHT);

        Behind.hRgnBlur = CreateRoundRectRgn(rc.left, rc.top, rc.right + 1, rc.bottom + 1 + Sc(12), Sc(12), Sc(12));
        SetPropW(m_hWnd, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(12, 100));
        DwmEnableBlurBehindWindow(m_hWnd, &Behind);
        if (Behind.hRgnBlur)
            DeleteObject(Behind.hRgnBlur);
    }

    VOID AddRow(ASKIND Kind, const RECT &rc, SM2ITEM *Item, INT Data, INT Depth = 0)
    {
        ASROW Row = { Kind, rc, Item, Data, Depth };

        m_Rows.Add(Row);
    }

    VOID AddTree(SM2ITEM *Parent, INT Depth, INT &Index)
    {
        for (INT Pass = 0; Pass < 2; Pass++)
        {
            for (SIZE_T i = 0; i < Parent->Children.GetCount(); i++)
            {
                SM2ITEM *Item = Parent->Children[i];

                if (Item->bFolder != (Pass == 1))
                    continue;
                AddListRow(Item, Depth, Index);
                if (Item->bFolder && Item->bExpanded)
                    AddTree(Item, Depth + 1, Index);
            }
        }
    }

    VOID AddListRow(SM2ITEM *Item, INT Depth, INT &Index)
    {
        INT Top = 11 + (Index - m_Scroll) * AS_TREE_ROW;

        if (Index >= m_Scroll && Top + AS_TREE_ROW <= 390)
            AddRow(Item->bFolder ? ASK_FOLDER : ASK_APP, Box(11, Top, 257, Top + AS_TREE_ROW), Item, 0, Depth);
        Index++;
    }

    static BOOL Contains(const CAtlArray<SM2ITEM *> &Items, SM2ITEM *Item)
    {
        for (SIZE_T i = 0; i < Items.GetCount(); i++)
        {
            if (Items[i] == Item || !Items[i]->szName.CompareNoCase(Item->szName))
                return TRUE;
        }
        return FALSE;
    }

    VOID AddMain(const CAtlArray<SM2ITEM *> *Source, CAtlArray<SM2ITEM *> &Shown)
    {
        for (SIZE_T i = 0; Source && i < Source->GetCount() && Shown.GetCount() < 10; i++)
        {
            SM2ITEM *Item = (*Source)[i];
            INT Top = 10 + (INT)Shown.GetCount() * AS_ROW;

            if (Contains(Shown, Item))
                continue;
            AddRow(ASK_APP, Box(11, Top, 257, Top + AS_ROW), Item, 0);
            Shown.Add(Item);
        }
    }

    VOID Layout()
    {
        INT Index = 0;

        m_Rows.SetCount(0);
        m_ScrollMax = 0;
        if (m_View == ASV_MAIN)
        {
            CAtlArray<SM2ITEM *> Shown;

            AddMain(m_Data.Recent, Shown);
            AddMain(m_Data.Apps, Shown);
        }
        else if (m_View == ASV_TREE && m_Data.Root)
            AddTree(m_Data.Root, 0, Index);
        else if (m_View == ASV_SEARCH)
        {
            WCHAR szQuery[256];
            const CAtlArray<SM2ITEM *> *Results;

            ::GetWindowTextW(m_hwndEdit, szQuery, _countof(szQuery));
            Results = StartMenu2_Search(szQuery);
            for (SIZE_T i = 0; Results && i < Results->GetCount(); i++)
                AddListRow((*Results)[i], 0, Index);
        }
        m_ScrollMax = max(0, Index - 19);
        if (m_View != ASV_SEARCH)
            AddRow(ASK_SWITCH, Box(11, 395, 257, 418), NULL, 0);
        for (INT i = 0; i < (INT)_countof(g_AsPlaces); i++)
            AddRow(ASK_PLACE, Box(265, g_AsPlaces[i].Y, 405, g_AsPlaces[i].Y + 34), NULL, i);
        AddRow(ASK_SHUTDOWN, Box(267, 434, 339, 456), NULL, 0);
        AddRow(ASK_ARROW, Box(339, 434, 361, 456), NULL, 0);
        if (m_Hot >= (INT)m_Rows.GetCount())
            m_Hot = -1;
    }

    VOID SetView(ASVIEW View)
    {
        POINT pt;

        m_View = View;
        m_Scroll = 0;
        m_Hot = View == ASV_SEARCH ? 0 : -1;
        Layout();
        if (View != ASV_SEARCH && GetCursorPos(&pt) && ScreenToClient(&pt))
            m_Hot = HitTest(pt);
        if (m_Hot == 0 && m_Rows[0].Kind > ASK_SWITCH)
            m_Hot = -1;
        Redraw();
    }

    INT HitTest(POINT pt) const
    {
        for (SIZE_T i = 0; i < m_Rows.GetCount(); i++)
        {
            if (PtInRect(&m_Rows[i].rc, pt))
                return (INT)i;
        }
        return -1;
    }

    VOID PowerMenu()
    {
        static const struct
        {
            UINT Label;
            INT Command;
        } Commands[] = { { IDS_SM2_LOGOFF, SM2F_LOGOFF }, { IDS_SM2_LOCK, SM2F_LOCK }, { 0, 0 },
                         { IDS_SM2_RESTART, SM2F_RESTART }, { 0, 0 }, { IDS_SM2_SLEEP, SM2F_SLEEP },
                         { IDS_SM2_HIBERNATE, SM2F_HIBERNATE } };
        HMENU hMenu = CreatePopupMenu();
        POINT pt = { Sc(361), Sc(456 + AS_OVERHANG) };
        WCHAR szText[64];
        INT Command;

        if (!hMenu)
            return;
        for (SIZE_T i = 0; i < _countof(Commands); i++)
        {
            if (!Commands[i].Label)
                AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
            else if (LoadStringW(hExplorerInstance, Commands[i].Label, szText, _countof(szText)))
                AppendMenuW(hMenu, StartMenu2_IsPowerCommandAllowed(Commands[i].Command) ? MF_STRING : MF_GRAYED,
                            Commands[i].Command, szText);
        }
        ClientToScreen(&pt);
        m_bInMenu = TRUE;
        Command = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_BOTTOMALIGN, pt.x, pt.y, 0, m_hWnd, NULL);
        m_bInMenu = FALSE;
        DestroyMenu(hMenu);
        if (Command)
        {
            Hide();
            StartMenu2_DoPowerCommand(m_hwndTray, Command);
        }
        else if (GetForegroundWindow() != m_hWnd)
            Hide();
    }

    VOID Activate(INT Index)
    {
        ASROW Row;

        if (Index < 0 || Index >= (INT)m_Rows.GetCount())
            return;
        Row = m_Rows[Index];
        switch (Row.Kind)
        {
            case ASK_APP:
                Hide();
                StartMenu2_LaunchItem(Row.Item);
                break;
            case ASK_FOLDER:
                Row.Item->bExpanded = !Row.Item->bExpanded;
                Layout();
                Redraw();
                break;
            case ASK_SWITCH:
                SetView(m_View == ASV_MAIN ? ASV_TREE : ASV_MAIN);
                break;
            case ASK_PLACE:
                Hide();
                if (g_AsPlaces[Row.Data].Place == AS_DEFAULTS)
                    StartMenu2_Execute(NULL, L"ms-settings:defaultapps");
                else if (g_AsPlaces[Row.Data].Place == AS_HELP)
                    StartMenu2_Execute(NULL, L"https://libernt.com/");
                else
                    StartMenu2_OpenPlace(g_AsPlaces[Row.Data].Place);
                break;
            case ASK_SHUTDOWN:
                Hide();
                StartMenu2_DoPowerCommand(m_hwndTray, SM2F_SHUTDOWN);
                break;
            case ASK_ARROW:
                PowerMenu();
                break;
        }
    }

    VOID ScrollTo(INT Position)
    {
        Position = max(0, min(Position, m_ScrollMax));
        if (Position == m_Scroll)
            return;
        m_Scroll = Position;
        Layout();
        Redraw();
    }

    BOOL OnKey(UINT vk)
    {
        INT Count = (INT)m_Rows.GetCount();

        switch (vk)
        {
            case VK_ESCAPE:
                if (m_View == ASV_SEARCH)
                    ::SetWindowTextW(m_hwndEdit, L"");
                else if (m_View == ASV_TREE)
                    SetView(ASV_MAIN);
                else
                    Hide();
                return TRUE;
            case VK_RETURN:
                Activate(m_Hot);
                return TRUE;
            case VK_UP:
            case VK_DOWN:
                if (Count)
                    m_Hot = m_Hot < 0 ? (vk == VK_DOWN ? 0 : Count - 1) : (m_Hot + (vk == VK_DOWN ? 1 : Count - 1)) % Count;
                Redraw();
                return TRUE;
            case VK_PRIOR:
            case VK_NEXT:
                ScrollTo(m_Scroll + (vk == VK_NEXT ? 18 : -18));
                return TRUE;
        }
        return FALSE;
    }

    static LRESULT CALLBACK EditProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR Id, DWORD_PTR Ref)
    {
        CAeroStartWnd *pThis = (CAeroStartWnd *)Ref;

        switch (uMsg)
        {
            case WM_KEYDOWN:
                if (pThis->OnKey((UINT)wParam))
                    return 0;
                break;
            case WM_CHAR:
                if (wParam == L'\r' || wParam == 27 || wParam == L'\t')
                    return 0;
                break;
            case WM_MOUSEWHEEL:
                return ::SendMessageW(pThis->m_hWnd, uMsg, wParam, lParam);
            case WM_PRINTCLIENT:
            {
                LRESULT Result = DefSubclassProc(hwnd, uMsg, wParam, lParam);

                if (!::GetWindowTextLengthW(hwnd))
                {
                    HDC hdc = (HDC)wParam;
                    HGDIOBJ hOld = SelectObject(hdc, pThis->m_hCue);
                    WCHAR szCue[64];
                    RECT rc;

                    ::GetClientRect(hwnd, &rc);
                    LoadStringW(hExplorerInstance, IDS_SM2_SEARCH, szCue, _countof(szCue));
                    SetBkMode(hdc, TRANSPARENT);
                    pThis->Text(hdc, szCue, rc, RGB(109, 109, 109));
                    SelectObject(hdc, hOld);
                }
                return Result;
            }
        }
        return DefSubclassProc(hwnd, uMsg, wParam, lParam);
    }

    LRESULT OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        m_hwndEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, m_hWnd,
                                     (HMENU)(INT_PTR)AS_EDIT, hExplorerInstance, NULL);
        if (!m_hwndEdit)
            return -1;
        SetWindowSubclass(m_hwndEdit, EditProc, 1, (DWORD_PTR)this);
        ShellPlasmaAttachChild(m_hwndEdit, m_hWnd);
        return 0;
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        PAINTSTRUCT ps;

        BeginPaint(&ps);
        EndPaint(&ps);
        Redraw();
        return 0;
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return 1;
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        INT Hot = HitTest(pt);

        if (!m_bTracking)
        {
            TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, m_hWnd, 0 };

            m_bTracking = TrackMouseEvent(&Track);
        }
        if (Hot != m_Hot)
        {
            m_Hot = Hot;
            Redraw();
        }
        return 0;
    }

    LRESULT OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        m_bTracking = FALSE;
        if (m_Hot >= 0 && !m_bInMenu)
        {
            m_Hot = -1;
            Redraw();
        }
        return 0;
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

        Activate(HitTest(pt));
        return 0;
    }

    LRESULT OnMouseWheel(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        ScrollTo(m_Scroll - 3 * GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA);
        return 0;
    }

    LRESULT OnCommand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (LOWORD(wParam) == AS_EDIT && HIWORD(wParam) == EN_CHANGE && IsWindowVisible())
            SetView(::GetWindowTextLengthW(m_hwndEdit) ? ASV_SEARCH : ASV_MAIN);
        return 0;
    }

    LRESULT OnCtlColorEdit(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        SetTextColor((HDC)wParam, RGB(0, 0, 0));
        SetBkColor((HDC)wParam, RGB(255, 255, 255));
        return (LRESULT)m_hWhite;
    }

    LRESULT OnActivate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (LOWORD(wParam) == WA_INACTIVE && !m_bInMenu && IsWindowVisible())
        {
            m_LastDismiss = GetTickCount64();
            Hide();
        }
        return 0;
    }

    LRESULT OnSetFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        ::SetFocus(m_hwndEdit);
        return 0;
    }

    HRESULT Popup(ITrayWindow *Tray, HWND hwndTray, HWND hwndPanel, const RECT *prcButton, UINT uEdge, BOOL bFromClick)
    {
        MONITORINFO Monitor = { sizeof(Monitor) };
        NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
        POINT ptButton = { prcButton->left, prcButton->top };
        RECT rcPanel, rcEdit;
        INT x, y;

        if (IsWindowVisible() || (bFromClick && GetTickCount64() - m_LastDismiss < 300))
            return S_FALSE;
        m_Tray = Tray;
        m_hwndTray = hwndTray;
        m_Edge = uEdge;
        m_Dpi = max(96, (INT)GetDpiForWindow(hwndTray));
        ClearIcons();
        if (m_hbmFrame)
            DeleteObject(m_hbmFrame);
        m_hbmFrame = NULL;
        if (!StartMenu2_RefreshData(&m_Data))
            ZeroMemory(&m_Data, sizeof(m_Data));
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
        Metrics.lfMessageFont.lfHeight = -Sc(12);
        if (m_hFont)
            DeleteObject(m_hFont);
        m_hFont = CreateFontIndirectW(&Metrics.lfMessageFont);
        Metrics.lfMessageFont.lfItalic = TRUE;
        if (m_hCue)
            DeleteObject(m_hCue);
        if (m_hGlassFont)
            DeleteObject(m_hGlassFont);
        m_hCue = CreateFontIndirectW(&Metrics.lfMessageFont);
        Metrics.lfMessageFont.lfItalic = FALSE;
        Metrics.lfMessageFont.lfQuality = ANTIALIASED_QUALITY;
        m_hGlassFont = CreateFontIndirectW(&Metrics.lfMessageFont);
        ::SetWindowTextW(m_hwndEdit, L"");
        ::SendMessageW(m_hwndEdit, WM_SETFONT, (WPARAM)m_hFont, FALSE);
        rcEdit = Box(28, 437, 220, 453);
        ::MoveWindow(m_hwndEdit, rcEdit.left, rcEdit.top, rcEdit.right - rcEdit.left, rcEdit.bottom - rcEdit.top, FALSE);
        m_View = ASV_MAIN;
        m_Scroll = 0;
        m_Hot = -1;
        Layout();

        GetMonitorInfoW(MonitorFromPoint(ptButton, MONITOR_DEFAULTTONEAREST), &Monitor);
        ::GetWindowRect(hwndPanel, &rcPanel);
        x = uEdge == ABE_LEFT ? rcPanel.right : uEdge == ABE_RIGHT ? rcPanel.left - Sc(AS_WIDTH) : Monitor.rcMonitor.left;
        y = uEdge == ABE_BOTTOM ? rcPanel.top - Sc(AS_HEIGHT) : uEdge == ABE_TOP ? rcPanel.bottom - Sc(AS_OVERHANG)
                                                                                 : Monitor.rcMonitor.top;
        x = max(Monitor.rcMonitor.left, min(x, Monitor.rcMonitor.right - Sc(AS_WIDTH)));
        m_Origin.x = x - Monitor.rcMonitor.left;
        m_Origin.y = y - Monitor.rcMonitor.top;
        m_Screen.cx = Monitor.rcMonitor.right - Monitor.rcMonitor.left;
        m_Screen.cy = Monitor.rcMonitor.bottom - Monitor.rcMonitor.top;
        SetWindowPos(HWND_TOPMOST, x, y, Sc(AS_WIDTH), Sc(AS_HEIGHT), SWP_NOACTIVATE);
        Blur();
        Redraw();
        ShowWindow(SW_SHOWNOACTIVATE);
        ::SetForegroundWindow(m_hWnd);
        ::SetFocus(m_hwndEdit);
        if (m_hwndTray)
            SetWindowPos(m_hwndTray, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return S_OK;
    }

    VOID Hide()
    {
        if (!IsWindow() || !IsWindowVisible())
            return;
        ShowWindow(SW_HIDE);
        if (m_Tray)
            Tray_OnStartMenuDismissed(m_Tray);
    }

    BEGIN_MSG_MAP(CAeroStartWnd)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_MOUSEWHEEL, OnMouseWheel)
        MESSAGE_HANDLER(WM_COMMAND, OnCommand)
        MESSAGE_HANDLER(WM_CTLCOLOREDIT, OnCtlColorEdit)
        MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
        MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
    END_MSG_MAP()
};

static CAeroStartWnd *g_pAeroStart;

HRESULT AeroStart_Popup(IN ITrayWindow *Tray, IN HWND hwndTray, IN HWND hwndPanel, IN const RECT *prcStartBtn,
                        IN UINT uPosition, IN BOOL bFromClick)
{
    if (!ShellPlasmaComposited())
        return E_NOTIMPL;
    if (!g_pAeroStart)
    {
        g_pAeroStart = new CAeroStartWnd();
        if (!g_pAeroStart)
            return E_OUTOFMEMORY;
        if (!g_pAeroStart->Create(NULL, CWindow::rcDefault, NULL))
        {
            delete g_pAeroStart;
            g_pAeroStart = NULL;
            return E_FAIL;
        }
    }
    return g_pAeroStart->Popup(Tray, hwndTray, hwndPanel, prcStartBtn, uPosition, bFromClick);
}

BOOL AeroStart_IsVisible(VOID)
{
    return g_pAeroStart && g_pAeroStart->IsWindow() && g_pAeroStart->IsWindowVisible();
}

VOID AeroStart_Hide(VOID)
{
    if (g_pAeroStart)
        g_pAeroStart->Hide();
}

VOID AeroStart_Destroy(VOID)
{
    if (g_pAeroStart)
    {
        if (g_pAeroStart->IsWindow())
            g_pAeroStart->DestroyWindow();
        delete g_pAeroStart;
        g_pAeroStart = NULL;
    }
}
