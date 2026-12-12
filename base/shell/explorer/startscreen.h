/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start screen typography, tiles and desktop preview
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#include <limits.h>
#include "startlayout.h"

struct START_PLACE
{
    UINT Label;
    int Command;
    LPCWSTR Glyph;
    COLORREF Color;
};

static const START_PLACE StartPlaces[] =
{
    { IDS_SM2_DOCUMENTS, SM2C_DOCUMENTS, L"document_20_regular", RGB(0, 130, 138) },
    { IDS_SM2_PICTURES, SM2C_PICTURES, L"image_20_regular", RGB(0, 104, 173) },
    { IDS_SM2_MUSIC, SM2C_MUSIC, L"music_note_2_20_regular", RGB(216, 70, 27) },
    { IDS_SM2_GAMES, SM2C_GAMES, L"games_20_regular", RGB(86, 155, 16) },
    { IDS_SM2_COMPUTER, SM2C_COMPUTER, L"desktop_20_regular", RGB(85, 49, 156) },
    { IDS_SM2_NETWORK, SM2C_NETWORK, L"globe_20_regular", RGB(0, 145, 189) },
    { IDS_SM2_SETTINGS, SM2C_CONTROL, L"settings_24_regular", RGB(33, 99, 163) },
    { IDS_SM2_PANEL, SM2C_CONTROLPANEL, L"window_apps_20_regular", RGB(166, 25, 82) },
};

class CStartScreen
{
    BOOL m_Started = FALSE;
    HBITMAP m_Desktop = NULL;
    WCHAR m_Path[MAX_PATH] = {};
    FILETIME m_Time = {};
    HFONT m_Title = NULL, m_Date = NULL, m_Name = NULL, m_Label = NULL;
    HICON m_Places[_countof(StartPlaces)] = {};
    HICON m_Profile = NULL, m_Search = NULL;
    int m_Dpi = 0;

    static HFONT Font(int height, int weight)
    {
        return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    }

    static void Fill(HDC dc, const RECT &rect, COLORREF color)
    {
        SetDCBrushColor(dc, color);
        FillRect(dc, &rect, (HBRUSH)GetStockObject(DC_BRUSH));
    }

    static void Text(HDC dc, HFONT font, RECT bounds, LPCWSTR text, UINT flags, COLORREF color = RGB(255,255,255))
    {
        HGDIOBJ old = font ? SelectObject(dc, font) : NULL;
        SetTextColor(dc, color);
        DrawTextW(dc, text, -1, &bounds, flags | DT_NOPREFIX | DT_END_ELLIPSIS);
        if (old)
            SelectObject(dc, old);
    }

    void ClearImages()
    {
        for (HICON &icon : m_Places)
        {
            if (icon)
                DestroyIcon(icon);
            icon = NULL;
        }
        if (m_Profile) DestroyIcon(m_Profile);
        if (m_Search) DestroyIcon(m_Search);
        if (m_Desktop) DeleteObject(m_Desktop);
        if (m_Title) DeleteObject(m_Title);
        if (m_Date) DeleteObject(m_Date);
        if (m_Name) DeleteObject(m_Name);
        if (m_Label) DeleteObject(m_Label);
        m_Profile = m_Search = NULL;
        m_Title = m_Date = m_Name = m_Label = NULL;
        m_Desktop = NULL;
        m_Path[0] = 0;
    }

    void RefreshDesktop()
    {
        WCHAR path[MAX_PATH];
        WIN32_FILE_ATTRIBUTE_DATA data;
        if (!m_Started || !SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(path), path, 0) ||
            !path[0] || PathIsUNCW(path) || PathIsNetworkPathW(path) ||
            !GetFileAttributesExW(path, GetFileExInfoStandard, &data))
        {
            if (m_Desktop)
                DeleteObject(m_Desktop);
            m_Desktop = NULL;
            return;
        }
        if (m_Desktop && !lstrcmpiW(path, m_Path) && !CompareFileTime(&m_Time, &data.ftLastWriteTime))
            return;

        if (m_Desktop)
            DeleteObject(m_Desktop);
        m_Desktop = NULL;
        Gdiplus::Bitmap image(path, FALSE);
        if (image.GetLastStatus() != Gdiplus::Ok || !image.GetWidth() || !image.GetHeight())
            return;
        INT w = 2 * Grid.Edge + Grid.Gap, h = Grid.Edge;
        INT srcW = image.GetWidth(), srcH = image.GetHeight();
        INT cropW = min(srcW, MulDiv(w, srcH, h));
        INT cropH = min(srcH, MulDiv(h, srcW, w));
        Gdiplus::Bitmap thumbnail(w, h, PixelFormat32bppRGB);
        {
            Gdiplus::Graphics graphics(&thumbnail);
            graphics.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
            if (graphics.DrawImage(&image, Gdiplus::Rect(0, 0, w, h), (srcW - cropW) / 2, (srcH - cropH) / 2,
                                   cropW, cropH, Gdiplus::UnitPixel) != Gdiplus::Ok)
                return;
        }
        if (thumbnail.GetHBITMAP(Gdiplus::Color(0, 0, 0), &m_Desktop) == Gdiplus::Ok)
        {
            StringCchCopyW(m_Path, _countof(m_Path), path);
            m_Time = data.ftLastWriteTime;
        }
    }

    void DrawDate(HDC dc, RECT rc)
    {
        SYSTEMTIME now;
        WCHAR day[12] = {}, weekday[64] = {};
        GetLocalTime(&now);
        GetDateFormatW(LOCALE_USER_DEFAULT, 0, &now, L"d", day, _countof(day));
        GetDateFormatW(LOCALE_USER_DEFAULT, 0, &now, L"dddd", weekday, _countof(weekday));
        rc.top += Grid.Gap / 2;
        rc.right -= Grid.Gap;
        Text(dc, m_Date, rc, day, DT_TOP | DT_RIGHT | DT_SINGLELINE);
        rc.top += Grid.Edge * 53 / 100;
        Text(dc, m_Label, rc, weekday, DT_TOP | DT_RIGHT | DT_SINGLELINE);
    }

public:
    START_GRID Grid = {};
    COLORREF Background = RGB(24, 0, 82), Panel = RGB(42, 13, 102);
    INT Tiles = 0, Limit = 0;
    RECT Find = {}, Profile = {}, SearchBox = {};
    int Scale(int value) const { return max(1, MulDiv(value, Grid.Edge, 120)); }

    void Reset()
    {
        ClearImages();
        if (m_Started)
            ShellFrame::Shutdown();
        m_Started = FALSE;
        m_Dpi = 0;
    }

    void Prepare(SIZE size, INT dpi)
    {
        START_GRID next = StartGridLayout(size.cx, size.cy, dpi);
        if (!m_Started)
            m_Started = ShellFrame::Startup();
        if (dpi != m_Dpi || next.Edge != Grid.Edge)
        {
            ClearImages();
            Grid = next;
            m_Dpi = dpi;
            m_Title = Font(Scale(54), FW_LIGHT);
            m_Date = Font(Scale(57), FW_LIGHT);
            m_Name = Font(Scale(22), FW_LIGHT);
            m_Label = Font(Scale(13), FW_NORMAL);
            if (m_Started)
            {
                for (UINT i = 0; i < _countof(StartPlaces); ++i)
                    m_Places[i] = ShellFrame::CreateGlyphIcon(StartPlaces[i].Glyph, Scale(49), RGB(255,255,255));
                m_Profile = ShellFrame::CreateGlyphIcon(L"person_20_regular", Scale(32), RGB(255,255,255));
                m_Search = ShellFrame::CreateGlyphIcon(L"search_16_regular", Scale(24), RGB(255,255,255));
            }
        }
        Grid = next;
        RefreshDesktop();
    }

    void Layout(SIZE size)
    {
        INT right = size.cx - Grid.Left, y = Grid.Top / 2 - Scale(20);
        SetRect(&Profile, right - min(Scale(265), size.cx / 3), y, right, y + Scale(42));
        SetRect(&Find, right + Scale(14), y, right + Scale(56), y + Scale(42));
        if (Find.right > size.cx - Grid.Gap)
        {
            int offset = size.cx - Grid.Gap - Find.right;
            OffsetRect(&Find, offset, 0);
            OffsetRect(&Profile, offset, 0);
        }
        SetRect(&SearchBox, size.cx - min(Scale(340), size.cx / 2), 0, size.cx, size.cy);
    }

    void DrawBackground(HDC dc, SIZE size, BOOL searching, const RECT &search, LPCWSTR name, BOOL overUser, BOOL overFind)
    {
        RECT all = {0, 0, size.cx, size.cy};
        Fill(dc, all, Background);
        SetBkMode(dc, TRANSPARENT);
        const int h = size.cy, w = size.cx;
        for (int i = 0; i < 10; ++i)
        {
            POINT wave[] = { {0, h - Scale(18 + i * 4)}, {w / 3, h - Scale(108 - i * 7)},
                             {w * 2 / 3, h + Scale(120 - i * 4)}, {w, h - Scale(135 + i * 10)} };
            HPEN pen = CreatePen(PS_SOLID, 1, ShellLiftColor(Background, 12 + i));
            if (pen)
            {
                HGDIOBJ old = SelectObject(dc, pen);
                PolyBezier(dc, wave, ARRAYSIZE(wave));
                SelectObject(dc, old);
                DeleteObject(pen);
            }
        }
        RECT title = { Grid.Left - Scale(3), 0, Profile.left, Grid.Top };
        Text(dc, m_Title, title, SM2Str(searching ? IDS_SM2_APPS : IDS_START), DT_SINGLELINE | DT_VCENTER);
        if (searching)
        {
            Fill(dc, SearchBox, Panel);
            RECT label = { search.left, Scale(24), search.right, search.top };
            Text(dc, m_Name, label, SM2Str(IDS_SM2_FIND), DT_SINGLELINE | DT_VCENTER);
            Fill(dc, search, RGB(255,255,255));
            RECT icon = { search.right - Scale(32), search.top + 2, search.right - 2, search.bottom - 2 };
            Fill(dc, icon, RGB(81, 52, 164));
            if (m_Search) DrawIconEx(dc, icon.left + Scale(3), (icon.top + icon.bottom - Scale(24)) / 2,
                                     m_Search, Scale(24), Scale(24), 0, NULL, DI_NORMAL);
            return;
        }
        RECT account = Profile;
        account.right -= Scale(52);
        if (overUser)
            Fill(dc, Profile, Panel);
        Text(dc, m_Name, account, name, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        RECT avatar = {Profile.right - Scale(42), Profile.top, Profile.right, Profile.bottom};
        Fill(dc, avatar, RGB(96, 75, 159));
        if (m_Profile) DrawIconEx(dc, avatar.left + Scale(5), avatar.top + Scale(5), m_Profile,
                                  Scale(32), Scale(32), 0, NULL, DI_NORMAL);
        if (overFind)
            Fill(dc, Find, Panel);
        if (m_Search) DrawIconEx(dc, Find.left + Scale(9), Find.top + Scale(9), m_Search,
                                 Scale(24), Scale(24), 0, NULL, DI_NORMAL);
    }

    void DrawTile(HDC dc, const SM2ROW &row, LPCWSTR label, HICON icon, int index, BOOL hot, BOOL down, BOOL focused)
    {
        static const COLORREF colors[] =
        {
            RGB(0, 122, 205), RGB(95, 55, 174), RGB(0, 132, 108), RGB(183, 26, 82),
            RGB(43, 82, 158), RGB(181, 73, 29), RGB(0, 129, 158), RGB(74, 137, 22)
        };
        RECT rc = row.rc;
        COLORREF color = colors[index % _countof(colors)];
        BOOL desktop = row.nType == SM2R_DESKTOP;
        if (row.nType == SM2R_RIGHT)
        {
            for (UINT i = 0; i < _countof(StartPlaces); ++i)
            {
                if (StartPlaces[i].Command != row.nData)
                    continue;
                icon = m_Places[i];
                color = StartPlaces[i].Color;
                break;
            }
        }
        else if (row.nType == SM2R_DATE)
            color = RGB(81, 52, 164);
        else if (desktop)
            color = GetSysColor(COLOR_BACKGROUND);

        if (focused || hot)
        {
            RECT outline = rc;
            InflateRect(&outline, Scale(3), Scale(3));
            Fill(dc, outline, focused ? RGB(255,255,255) : ShellLiftColor(color, 62));
            if (focused)
            {
                InflateRect(&outline, -Scale(2), -Scale(2));
                Fill(dc, outline, Background);
            }
        }
        if (down)
            InflateRect(&rc, -Scale(3), -Scale(3));
        Fill(dc, rc, color);

        if (desktop && m_Desktop)
        {
            HDC src = CreateCompatibleDC(dc);
            if (src)
            {
                HGDIOBJ old = SelectObject(src, m_Desktop);
                BitBlt(dc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, 0, 0, SRCCOPY);
                SelectObject(src, old);
                DeleteDC(src);
            }
        }
        else if (row.nType == SM2R_DATE)
            DrawDate(dc, rc);
        else if (icon)
        {
            int side = Scale(row.nType == SM2R_RIGHT ? 49 : 32);
            DrawIconEx(dc, (rc.left + rc.right - side) / 2, (rc.top + rc.bottom - side) / 2 - Scale(5),
                       icon, side, side, 0, NULL, DI_NORMAL);
        }

        RECT caption = { rc.left + Scale(10), rc.top, rc.right - Scale(6), rc.bottom - Scale(7) };
        if (desktop)
        {
            RECT shadow = caption;
            OffsetRect(&shadow, 1, 1);
            Text(dc, m_Label, shadow, label, DT_BOTTOM | DT_SINGLELINE, RGB(0, 0, 0));
        }
        Text(dc, m_Label, caption, label, DT_BOTTOM | DT_SINGLELINE);
    }

    void DrawEmpty(HDC dc, RECT bounds)
    {
        bounds.left = Grid.Left;
        Text(dc, m_Name, bounds, SM2Str(IDS_SM2_NOMATCH), DT_TOP | DT_WORDBREAK);
    }

    void DrawScroll(HDC dc, const RECT &track, const RECT &thumb, BOOL pressed)
    {
        Fill(dc, track, Panel);
        Fill(dc, thumb, pressed ? RGB(255, 255, 255) : ShellLiftColor(Panel, 104));
    }
};
