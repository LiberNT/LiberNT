/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drawing helpers shared by the shell pop-ups that follow the Plasma layouts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <shellframe.h>

class CPlasmaPainter
{
public:
    HLNTSTYLE m_Style;
    const SHELL_THEME_ENGINE *m_Engine;
    INT m_Dpi;

    CPlasmaPainter() : m_Style(NULL), m_Engine(NULL), m_Dpi(96)
    {
    }

    ~CPlasmaPainter()
    {
        ShellClosePlasmaStyle(&m_Style);
    }

    VOID TakeStyle(HLNTSTYLE Style)
    {
        HDC hdc = GetDC(NULL);

        ShellClosePlasmaStyle(&m_Style);
        m_Style = Style;
        m_Engine = ShellThemeEngine();
        m_Dpi = GetDeviceCaps(hdc, LOGPIXELSY);
        ReleaseDC(NULL, hdc);
    }

    INT Sc(INT Value) const
    {
        return MulDiv(Value, m_Dpi, 96);
    }

    COLORREF Color(LNT_COLOR_SET Set, LNT_COLOR_ROLE Role, LNT_COLOR_STATE State = LntColorStateActive) const
    {
        COLORREF Result = Role >= LntForegroundNormal ? RGB(0, 0, 0) : RGB(255, 255, 255);

        if (m_Engine && m_Style)
            m_Engine->SchemeColor(m_Engine->StyleColors(m_Style), Set, State, Role, &Result);
        return Result;
    }

    static COLORREF Mix(COLORREF Over, COLORREF Under, INT Alpha)
    {
        return RGB((GetRValue(Over) * Alpha + GetRValue(Under) * (255 - Alpha) + 127) / 255,
                   (GetGValue(Over) * Alpha + GetGValue(Under) * (255 - Alpha) + 127) / 255,
                   (GetBValue(Over) * Alpha + GetBValue(Under) * (255 - Alpha) + 127) / 255);
    }

    BOOL FrameMargins(PCWSTR Image, PCWSTR Prefix, LNT_FRAME_MARGINS *Margins) const
    {
        ZeroMemory(Margins, sizeof(*Margins));
        return m_Engine->HasFrame(m_Style, Image, Prefix) == S_OK &&
               SUCCEEDED(m_Engine->FrameMargins(m_Style, Image, Prefix, LNT_FRAME_BORDER_ALL, m_Dpi, Margins));
    }

    PCWSTR FirstPrefix(PCWSTR Image, PCWSTR First, PCWSTR Second) const
    {
        if (m_Engine->HasFrame(m_Style, Image, First) == S_OK)
            return First;
        if (m_Engine->HasFrame(m_Style, Image, Second) == S_OK)
            return Second;
        return NULL;
    }

    VOID DrawFrame(HDC hdc, const RECT &rc, PCWSTR Image, PCWSTR Prefix, LNT_COLOR_SET Set, BYTE Alpha = 255,
                   DWORD Borders = LNT_FRAME_BORDER_ALL) const
    {
        HBITMAP hbm = NULL;
        HDC hdcMem;
        HGDIOBJ hOld;
        BLENDFUNCTION Blend = { AC_SRC_OVER, 0, Alpha, AC_SRC_ALPHA };

        if (rc.right <= rc.left || rc.bottom <= rc.top || !Image || !Alpha)
            return;
        if (Alpha == 255)
        {
            m_Engine->DrawFrame(m_Style, hdc, &rc, Image, Prefix, Borders, m_Dpi, Set, LntSvgStatusNormal);
            return;
        }
        if (FAILED(m_Engine->RenderFrame(m_Style, Image, Prefix, Borders, rc.right - rc.left, rc.bottom - rc.top, m_Dpi,
                                         Set, LntSvgStatusNormal, &hbm)) ||
            !hbm)
        {
            return;
        }
        hdcMem = CreateCompatibleDC(hdc);
        hOld = SelectObject(hdcMem, hbm);
        GdiAlphaBlend(hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, hdcMem, 0, 0, rc.right - rc.left,
                      rc.bottom - rc.top, Blend);
        SelectObject(hdcMem, hOld);
        DeleteDC(hdcMem);
        DeleteObject(hbm);
    }

    VOID DrawGlyph(HDC hdc, PCWSTR Name, INT X, INT Y, INT Size, COLORREF Ink) const
    {
        HICON hIcon = ShellFrame::CreateGlyphIcon(Name, Size, Ink);

        if (hIcon)
        {
            DrawIconEx(hdc, X, Y, hIcon, Size, Size, 0, NULL, DI_NORMAL);
            DestroyIcon(hIcon);
        }
    }

    static VOID DrawText2(HDC hdc, PCWSTR Text, RECT rc, COLORREF Ink, HFONT hFont, UINT Flags)
    {
        HGDIOBJ hOld = SelectObject(hdc, hFont);

        SetTextColor(hdc, Ink);
        DrawTextW(hdc, Text, -1, &rc, Flags | DT_NOPREFIX);
        SelectObject(hdc, hOld);
    }

    static INT TextWidth(HDC hdc, HFONT hFont, PCWSTR Text)
    {
        HGDIOBJ hOld = SelectObject(hdc, hFont);
        SIZE Size = { 0, 0 };

        GetTextExtentPoint32W(hdc, Text, lstrlenW(Text), &Size);
        SelectObject(hdc, hOld);
        return Size.cx;
    }

    static INT LineHeight(HFONT hFont)
    {
        TEXTMETRICW Text;
        HDC hdc = GetDC(NULL);
        HGDIOBJ hOld = SelectObject(hdc, hFont);

        GetTextMetricsW(hdc, &Text);
        SelectObject(hdc, hOld);
        ReleaseDC(NULL, hdc);
        return Text.tmAscent + Text.tmDescent;
    }

    static BOOL MessageFont(LOGFONTW *Font)
    {
        NONCLIENTMETRICSW Metrics;

        Metrics.cbSize = sizeof(Metrics);
        if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
            return GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(*Font), Font) != 0;
        *Font = Metrics.lfMessageFont;
        return TRUE;
    }
};
