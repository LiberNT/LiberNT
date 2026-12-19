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

    BOOL HasPrefix(PCWSTR Image, PCWSTR Prefix) const
    {
        return m_Engine->HasFrame(m_Style, Image, Prefix) == S_OK;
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

    BOOL IconSize(PCWSTR Base, INT Slot, PWSTR Name, INT Length, INT *Size) const
    {
        static const INT Sizes[] = { 48, 32, 28, 24, 20, 16, 12 };
        float ViewBox;

        for (UINT i = 0; i < _countof(Sizes); i++)
        {
            if (Sc(Sizes[i]) > Slot)
                continue;
            StringCchPrintfW(Name, Length, L"%s_%d_regular", Base, Sizes[i]);
            if (ShellFrame::IconPath(Name, &ViewBox))
            {
                *Size = Sc(Sizes[i]);
                return TRUE;
            }
        }
        return FALSE;
    }

    VOID DrawIcon(HDC hdc, PCWSTR Base, const RECT &rcSlot, COLORREF Ink) const
    {
        WCHAR Name[96];
        INT Slot = min(rcSlot.right - rcSlot.left, rcSlot.bottom - rcSlot.top), Size;

        if (Base && IconSize(Base, Slot, Name, _countof(Name), &Size))
            DrawGlyph(hdc, Name, (rcSlot.left + rcSlot.right - Size) / 2, (rcSlot.top + rcSlot.bottom - Size) / 2, Size, Ink);
    }

    static VOID DrawHIcon(HDC hdc, HICON hIcon, const RECT &rcSlot)
    {
        INT Size = min(rcSlot.right - rcSlot.left, rcSlot.bottom - rcSlot.top);

        if (hIcon)
            DrawIconEx(hdc, (rcSlot.left + rcSlot.right - Size) / 2, (rcSlot.top + rcSlot.bottom - Size) / 2, hIcon, Size,
                       Size, 0, NULL, DI_NORMAL);
    }

    HDC BeginLayer(HDC hdc, const RECT &rc, HBITMAP *phbm) const
    {
        BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), rc.right - rc.left, -(rc.bottom - rc.top), 1, 32, BI_RGB } };
        PVOID Bits = NULL;
        HDC hdcLayer;

        *phbm = NULL;
        if (rc.right <= rc.left || rc.bottom <= rc.top)
            return NULL;
        *phbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
        hdcLayer = *phbm ? CreateCompatibleDC(hdc) : NULL;
        if (!hdcLayer)
        {
            if (*phbm)
                DeleteObject(*phbm);
            *phbm = NULL;
            return NULL;
        }
        SelectObject(hdcLayer, *phbm);
        SetViewportOrgEx(hdcLayer, -rc.left, -rc.top, NULL);
        SetBkMode(hdcLayer, TRANSPARENT);
        return hdcLayer;
    }

    static VOID EndLayer(HDC hdc, HDC hdcLayer, HBITMAP hbm, const RECT &rc, BYTE Alpha)
    {
        BLENDFUNCTION Blend = { AC_SRC_OVER, 0, Alpha, AC_SRC_ALPHA };
        BITMAP Bitmap;

        if (!hdcLayer)
            return;
        GdiFlush();
        if (GetObjectW(hbm, sizeof(Bitmap), &Bitmap) && Bitmap.bmBits)
        {
            PBYTE Bits = (PBYTE)Bitmap.bmBits;

            for (LONG i = 0; i < Bitmap.bmWidth * Bitmap.bmHeight; i++, Bits += 4)
            {
                if (Bits[3] == 0 && (Bits[0] | Bits[1] | Bits[2]))
                    Bits[3] = 255;
            }
        }
        SetViewportOrgEx(hdcLayer, 0, 0, NULL);
        GdiAlphaBlend(hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, hdcLayer, 0, 0, rc.right - rc.left,
                      rc.bottom - rc.top, Blend);
        DeleteDC(hdcLayer);
        DeleteObject(hbm);
    }

    SIZE ElementExtent(PCWSTR Image, PCWSTR Element, INT DefaultCx, INT DefaultCy) const
    {
        SIZE Size;

        if (m_Engine->ElementSize(m_Style, Image, Element, m_Dpi, &Size) != S_OK)
        {
            Size.cx = Sc(DefaultCx);
            Size.cy = Sc(DefaultCy);
        }
        return Size;
    }

    VOID DrawElementAt(HDC hdc, PCWSTR Image, PCWSTR Element, const RECT &rc) const
    {
        if (rc.right > rc.left && rc.bottom > rc.top)
            m_Engine->DrawElement(m_Style, hdc, &rc, Image, Element, LntColorSetWindow, LntSvgStatusNormal);
    }

    SIZE SwitchSize(HDC hdc, HFONT hFont, PCWSTR Icon, PCWSTR Text) const
    {
        SIZE Size = { Sc(38), Sc(22) };

        if (Icon || (Text && Text[0]))
            Size.cx += Sc(4);
        if (Icon)
            Size.cx += Sc(16);
        if (Text && Text[0])
            Size.cx += (Icon ? Sc(4) : 0) + TextWidth(hdc, hFont, Text);
        return Size;
    }

    VOID DrawSwitch(HDC hdc, INT X, INT Y, BOOL bOn, BOOL bHot, BOOL bEnabled, PCWSTR Icon, PCWSTR Text, HFONT hFont) const
    {
        SIZE Bar = ElementExtent(L"widgets/switch", L"hint-bar-size", 38, 16);
        SIZE Handle = ElementExtent(L"widgets/switch", L"handle", 22, 22);
        INT W = Sc(38), H = Sc(22), HandleX, TextX = X + W + Sc(4);
        RECT rcAll = { X, Y - Sc(3), X + W + Sc(400), Y + H + Sc(3) }, rcBar, rcHandle, rc;
        COLORREF Ink = Color(LntColorSetWindow, LntForegroundNormal);
        HBITMAP hbm = NULL;
        HDC hdcDraw = bEnabled ? hdc : BeginLayer(hdc, rcAll, &hbm);

        if (!hdcDraw)
            hdcDraw = hdc;
        SetRect(&rcBar, X + Sc(1), Y + (H - Bar.cy) / 2, X + W - Sc(1), Y + (H - Bar.cy) / 2 + Bar.cy);
        HandleX = X + (bOn ? W - Handle.cx : 0);
        SetRect(&rcHandle, HandleX, Y + (H - Handle.cy) / 2, HandleX + Handle.cx, Y + (H - Handle.cy) / 2 + Handle.cy);
        if (bOn)
        {
            SetRect(&rc, rcBar.left, rcBar.top, rcHandle.right - Sc(1), rcBar.bottom);
            DrawFrame(hdcDraw, rc, L"widgets/switch", L"active", LntColorSetButton);
        }
        else
            DrawFrame(hdcDraw, rcBar, L"widgets/switch", L"inactive", LntColorSetButton);
        if (m_Engine->ElementSize(m_Style, L"widgets/switch", L"handle-shadow", m_Dpi, &Bar) == S_OK)
        {
            SetRect(&rc, (rcHandle.left + rcHandle.right - Bar.cx) / 2, (rcHandle.top + rcHandle.bottom - Bar.cy) / 2,
                    (rcHandle.left + rcHandle.right + Bar.cx) / 2, (rcHandle.top + rcHandle.bottom + Bar.cy) / 2);
            DrawElementAt(hdcDraw, L"widgets/switch", L"handle-shadow", rc);
        }
        DrawElementAt(hdcDraw, L"widgets/switch", bHot && bEnabled ? L"handle-hover" : L"handle", rcHandle);
        if (Icon)
        {
            SetRect(&rc, TextX, Y + (H - Sc(16)) / 2, TextX + Sc(16), Y + (H - Sc(16)) / 2 + Sc(16));
            DrawIcon(hdcDraw, Icon, rc, Ink);
            TextX += Sc(16) + Sc(4);
        }
        if (Text && Text[0])
        {
            SetRect(&rc, TextX, Y, TextX + TextWidth(hdc, hFont, Text) + Sc(2), Y + H);
            DrawText2(hdcDraw, Text, rc, Ink, hFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        if (hdcDraw != hdc)
            EndLayer(hdc, hdcDraw, hbm, rcAll, 153);
    }

    INT SliderHandle() const
    {
        return ElementExtent(L"widgets/slider", L"hint-handle-size", 20, 20).cx;
    }

    VOID DrawSlider(HDC hdc, const RECT &rc, INT Value, INT Maximum, BOOL bHot, BOOL bPressed, INT Ticks) const
    {
        LNT_FRAME_MARGINS Groove;
        INT W = rc.right - rc.left, H = rc.bottom - rc.top, GrooveH, Handle = SliderHandle(), Fill, HandleX;
        RECT rcGroove, rcFill, rcHandle, rcShadow;
        SIZE Shadow;

        FrameMargins(L"widgets/slider", L"groove", &Groove);
        GrooveH = max(Sc(6), Groove.Top + Groove.Bottom);
        Maximum = max(1, Maximum);
        Value = max(0, min(Value, Maximum));
        SetRect(&rcGroove, rc.left, rc.top + (H - GrooveH + 1) / 2, rc.right, rc.top + (H - GrooveH + 1) / 2 + GrooveH);
        DrawFrame(hdc, rcGroove, L"widgets/slider", L"groove", LntColorSetButton);
        Fill = (INT)((double)Value * (W - Sc(10)) / Maximum + Sc(10) + 0.5);
        SetRect(&rcFill, rcGroove.left, rcGroove.top, rcGroove.left + Fill, rcGroove.bottom);
        DrawFrame(hdc, rcFill, L"widgets/slider", L"groove-highlight", LntColorSetButton);
        if (Ticks > 1)
        {
            COLORREF Highlight = Color(LntColorSetWindow, LntDecorationFocus);
            COLORREF Faint = Mix(Color(LntColorSetWindow, LntForegroundNormal), Color(LntColorSetWindow, LntBackgroundNormal), 77);

            for (INT i = 0; i < Ticks; i++)
            {
                INT X = rc.left + Sc(10) + MulDiv(W - Sc(20) - 1, i, Ticks - 1);
                RECT rcTick = { X, rcGroove.bottom + Sc(1), X + max(1, Sc(1)), rcGroove.bottom + Sc(1) + Sc(7) };
                HBRUSH hbr = CreateSolidBrush(X <= rcFill.right ? Highlight : Faint);

                FillRect(hdc, &rcTick, hbr);
                DeleteObject(hbr);
            }
        }
        HandleX = rc.left + (INT)((double)Value * (W - Handle) / Maximum + 0.5);
        SetRect(&rcHandle, HandleX, rc.top + (H - Handle) / 2, HandleX + Handle, rc.top + (H - Handle) / 2 + Handle);
        if (!bPressed && m_Engine->ElementSize(m_Style, L"widgets/slider", L"horizontal-slider-shadow", m_Dpi, &Shadow) == S_OK)
        {
            SetRect(&rcShadow, (rcHandle.left + rcHandle.right - Shadow.cx) / 2,
                    (rcHandle.top + rcHandle.bottom - Shadow.cy) / 2, (rcHandle.left + rcHandle.right + Shadow.cx) / 2,
                    (rcHandle.top + rcHandle.bottom + Shadow.cy) / 2);
            DrawElementAt(hdc, L"widgets/slider", L"horizontal-slider-shadow", rcShadow);
        }
        DrawElementAt(hdc, L"widgets/slider", L"horizontal-slider-handle", rcHandle);
        if (bHot || bPressed)
            DrawElementAt(hdc, L"widgets/slider", L"horizontal-slider-hover", rcHandle);
    }

    INT SliderValue(const RECT &rc, INT X, INT Maximum) const
    {
        INT Handle = SliderHandle(), Span = max(1, (INT)(rc.right - rc.left) - Handle);

        return max(0, min(Maximum, (INT)((double)(X - rc.left - Handle / 2) * Maximum / Span + 0.5)));
    }

    VOID DrawLine(HDC hdc, INT Left, INT Right, INT CenterY) const
    {
        SIZE Line = ElementExtent(L"widgets/line", L"horizontal-line", 0, 1);
        RECT rc = { Left, CenterY - Line.cy / 2, Right, CenterY - Line.cy / 2 + max(1, (INT)Line.cy) };

        DrawElementAt(hdc, L"widgets/line", L"horizontal-line", rc);
    }

    VOID DrawSectionHeader(HDC hdc, INT Left, INT Top, INT Right, PCWSTR Text, HFONT hBold, INT FontH) const
    {
        COLORREF Ink = Mix(Color(LntColorSetWindow, LntForegroundNormal), Color(LntColorSetWindow, LntBackgroundNormal), 191);
        INT Width = min((INT)(Right - Left), TextWidth(hdc, hBold, Text) + Sc(1));
        RECT rc = { Left, Top, Left + Width, Top + FontH };

        DrawText2(hdc, Text, rc, Ink, hBold, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (rc.right + Sc(8) < Right)
            DrawLine(hdc, rc.right + Sc(8), Right, Top + FontH / 2);
    }

    SIZE TextButtonSize(HDC hdc, HFONT hFont, PCWSTR Icon, PCWSTR Text, BOOL bRaised) const
    {
        LNT_FRAME_MARGINS Pad;
        SIZE Size;
        INT IconPx = bRaised ? Sc(16) : Sc(22);

        if (!bRaised || !FrameMargins(L"widgets/button", L"normal", &Pad))
        {
            if (!FrameMargins(L"widgets/button", L"toolbutton-hover", &Pad))
                Pad.Left = Pad.Right = Pad.Top = Pad.Bottom = Sc(4);
        }
        Size.cx = Pad.Left + (Icon ? IconPx + Sc(4) : 0) + TextWidth(hdc, hFont, Text) + Pad.Right;
        Size.cy = max(Sc(30), max(IconPx, LineHeight(hFont)) + Pad.Top + Pad.Bottom);
        return Size;
    }

    VOID DrawTextButton(HDC hdc, const RECT &rc, HFONT hFont, PCWSTR Icon, PCWSTR Text, BOOL bRaised, BOOL bHot,
                        BOOL bPressed) const
    {
        LNT_FRAME_MARGINS Pad, Shadow;
        INT IconPx = bRaised ? Sc(16) : Sc(22), X;
        COLORREF Ink = Color(bRaised ? LntColorSetButton : LntColorSetWindow, LntForegroundNormal);
        RECT rcIcon, rcText;

        if (bRaised)
        {
            FrameMargins(L"widgets/button", L"normal", &Pad);
            if (FrameMargins(L"widgets/button", L"shadow", &Shadow) && !bPressed)
            {
                RECT rcShadow = rc;

                InflateRect(&rcShadow, Sc(3), Sc(3));
                DrawFrame(hdc, rcShadow, L"widgets/button", L"shadow", LntColorSetButton);
            }
            DrawFrame(hdc, rc, L"widgets/button", bPressed && HasPrefix(L"widgets/button", L"pressed") ? L"pressed" : L"normal",
                      LntColorSetButton);
        }
        else
        {
            if (!FrameMargins(L"widgets/button", L"toolbutton-hover", &Pad))
                Pad.Left = Pad.Right = Pad.Top = Pad.Bottom = Sc(4);
            if (bHot && HasPrefix(L"widgets/button", L"toolbutton-hover"))
                DrawFrame(hdc, rc, L"widgets/button", L"toolbutton-hover", LntColorSetButton);
            if (bPressed && HasPrefix(L"widgets/button", L"toolbutton-pressed"))
                DrawFrame(hdc, rc, L"widgets/button", L"toolbutton-pressed", LntColorSetButton);
        }
        X = rc.left + Pad.Left;
        if (Icon)
        {
            SetRect(&rcIcon, X, (rc.top + rc.bottom - IconPx) / 2, X + IconPx, (rc.top + rc.bottom - IconPx) / 2 + IconPx);
            DrawIcon(hdc, Icon, rcIcon, Ink);
            X += IconPx + Sc(4);
        }
        SetRect(&rcText, X, rc.top, rc.right - Pad.Right + Sc(1), rc.bottom);
        DrawText2(hdc, Text, rcText, Ink, hFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    VOID DrawToolIcon(HDC hdc, const RECT &rc, PCWSTR Icon, BOOL bHot, BOOL bPressed, BOOL bChecked, INT IconPx) const
    {
        RECT rcIcon;

        if (bHot && HasPrefix(L"widgets/button", L"toolbutton-hover"))
            DrawFrame(hdc, rc, L"widgets/button", L"toolbutton-hover", LntColorSetButton);
        if ((bPressed || bChecked) && HasPrefix(L"widgets/button", L"toolbutton-pressed"))
            DrawFrame(hdc, rc, L"widgets/button", L"toolbutton-pressed", LntColorSetButton);
        SetRect(&rcIcon, (rc.left + rc.right - IconPx) / 2, (rc.top + rc.bottom - IconPx) / 2,
                (rc.left + rc.right - IconPx) / 2 + IconPx, (rc.top + rc.bottom - IconPx) / 2 + IconPx);
        DrawIcon(hdc, Icon, rcIcon, Color(LntColorSetWindow, LntForegroundNormal));
    }

    INT WrappedHeight(HDC hdc, HFONT hFont, PCWSTR Text, INT Width, INT MaxLines, INT LineH) const
    {
        RECT rc = { 0, 0, Width, 0 };
        HGDIOBJ hOld = SelectObject(hdc, hFont);
        INT Height = DrawTextW(hdc, Text, -1, &rc, DT_WORDBREAK | DT_EDITCONTROL | DT_CALCRECT | DT_NOPREFIX);

        SelectObject(hdc, hOld);
        if (MaxLines > 0)
            Height = min(Height, MaxLines * LineH);
        return Text && Text[0] ? Height : 0;
    }

    INT PlaceholderHeight(HDC hdc, INT Width, PCWSTR Text, PCWSTR Explanation, PCWSTR Button, HFONT hHeading, INT HeadingH,
                          HFONT hFont, INT FontH) const
    {
        INT Height = Sc(96) + Sc(18) + WrappedHeight(hdc, hHeading, Text, Width, 0, HeadingH);

        if (Explanation && Explanation[0])
            Height += Sc(18) + WrappedHeight(hdc, hFont, Explanation, Width, 0, FontH);
        if (Button)
            Height += Sc(18) + Sc(18) + Sc(30);
        return Height;
    }

    VOID DrawPlaceholder(HDC hdc, const RECT &rcView, INT Width, PCWSTR Icon, PCWSTR Text, PCWSTR Explanation,
                         PCWSTR Button, PCWSTR ButtonIcon, BOOL bButtonPressed, HFONT hHeading, INT HeadingH, HFONT hFont,
                         INT FontH, RECT *prcButton) const
    {
        COLORREF Back = Color(LntColorSetWindow, LntBackgroundNormal), Ink = Color(LntColorSetWindow, LntForegroundNormal);
        COLORREF Faded = Button ? Ink : Mix(Ink, Back, 191);
        INT Height = PlaceholderHeight(hdc, Width, Text, Explanation, Button, hHeading, HeadingH, hFont, FontH);
        INT Left = (rcView.left + rcView.right - Width) / 2, Y = rcView.top + (rcView.bottom - rcView.top - Height) / 2;
        RECT rc = { (rcView.left + rcView.right - Sc(96)) / 2, Y, (rcView.left + rcView.right - Sc(96)) / 2 + Sc(96), Y + Sc(96) };
        HBITMAP hbm = NULL;
        HDC hdcIcon = Button ? NULL : BeginLayer(hdc, rc, &hbm);

        if (prcButton)
            SetRectEmpty(prcButton);
        DrawIcon(hdcIcon ? hdcIcon : hdc, Icon, rc, Ink);
        if (hdcIcon)
            EndLayer(hdc, hdcIcon, hbm, rc, 191);
        Y += Sc(96) + Sc(18);
        SetRect(&rc, Left, Y, Left + Width, Y + WrappedHeight(hdc, hHeading, Text, Width, 0, HeadingH));
        DrawText2(hdc, Text, rc, Faded, hHeading, DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL);
        Y = rc.bottom;
        if (Explanation && Explanation[0])
        {
            Y += Sc(18);
            SetRect(&rc, Left, Y, Left + Width, Y + WrappedHeight(hdc, hFont, Explanation, Width, 0, FontH));
            DrawText2(hdc, Explanation, rc, Faded, hFont, DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL);
            Y = rc.bottom;
        }
        if (Button)
        {
            SIZE Size = TextButtonSize(hdc, hFont, ButtonIcon, Button, TRUE);

            Y += Sc(18) + Sc(18);
            SetRect(&rc, (rcView.left + rcView.right - Size.cx) / 2, Y, (rcView.left + rcView.right + Size.cx) / 2, Y + Size.cy);
            DrawTextButton(hdc, rc, hFont, ButtonIcon, Button, TRUE, FALSE, bButtonPressed);
            if (prcButton)
                *prcButton = rc;
        }
    }

    VOID DrawCentered(HDC hdc, PCWSTR Image, PCWSTR Element, const RECT &rcSlot) const
    {
        SIZE Size;
        RECT rc;

        if (m_Engine->ElementSize(m_Style, Image, Element, m_Dpi, &Size) != S_OK)
            return;
        SetRect(&rc, (rcSlot.left + rcSlot.right - Size.cx) / 2, (rcSlot.top + rcSlot.bottom - Size.cy) / 2,
                (rcSlot.left + rcSlot.right - Size.cx) / 2 + Size.cx, (rcSlot.top + rcSlot.bottom - Size.cy) / 2 + Size.cy);
        DrawElementAt(hdc, Image, Element, rc);
    }

    INT RadioSize() const
    {
        return ElementExtent(L"widgets/radiobutton", L"hint-size", 16, 16).cx;
    }

    VOID DrawRadio(HDC hdc, INT X, INT CenterY, BOOL bChecked, BOOL bHot, BOOL bPressed) const
    {
        INT Size = RadioSize();
        RECT rc = { X, CenterY - Size / 2, X + Size, CenterY - Size / 2 + Size };

        if (!bPressed)
            DrawCentered(hdc, L"widgets/radiobutton", L"shadow", rc);
        DrawCentered(hdc, L"widgets/radiobutton", L"normal", rc);
        if (bChecked || bPressed)
            DrawCentered(hdc, L"widgets/radiobutton", L"checked", rc);
        if (bHot)
            DrawCentered(hdc, L"widgets/radiobutton", L"hover", rc);
        if (bChecked)
            DrawCentered(hdc, L"widgets/radiobutton", L"symbol", rc);
    }

    VOID DrawListItem(HDC hdc, const RECT &rc, PCWSTR Icon, HICON hIcon, PCWSTR Title, PCWSTR Subtitle, HFONT hTitle,
                      HFONT hSmall, INT TitleH, INT SmallH, INT Right) const
    {
        COLORREF Back = Color(LntColorSetWindow, LntBackgroundNormal), Ink = Color(LntColorSetWindow, LntForegroundNormal);
        RECT rcIcon = { rc.left + Sc(4), (rc.top + rc.bottom - Sc(32)) / 2, rc.left + Sc(4) + Sc(32),
                        (rc.top + rc.bottom - Sc(32)) / 2 + Sc(32) };
        INT X = rcIcon.right + Sc(5), Height = TitleH + (Subtitle && Subtitle[0] ? SmallH : 0);
        RECT rcText = { X, (rc.top + rc.bottom - Height) / 2, Right, (rc.top + rc.bottom - Height) / 2 + TitleH };

        if (hIcon)
            DrawHIcon(hdc, hIcon, rcIcon);
        else
            DrawIcon(hdc, Icon, rcIcon, Ink);
        DrawText2(hdc, Title, rcText, Ink, hTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (Subtitle && Subtitle[0])
        {
            rcText.top = rcText.bottom;
            rcText.bottom = rcText.top + SmallH;
            DrawText2(hdc, Subtitle, rcText, Mix(Ink, Back, 191), hSmall, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    VOID DrawProgress(HDC hdc, const RECT &rc, INT Value, INT Maximum) const
    {
        SIZE Bar = ElementExtent(L"widgets/bar_meter_horizontal", L"hint-bar-size", 6, 6);
        RECT rcBar = { rc.left, rc.top + (rc.bottom - rc.top - Bar.cy) / 2, rc.right, rc.top + (rc.bottom - rc.top - Bar.cy) / 2 + Bar.cy };
        RECT rcFill = rcBar;

        DrawFrame(hdc, rcBar, L"widgets/bar_meter_horizontal", L"bar-inactive", LntColorSetWindow);
        rcFill.right = rcBar.left + MulDiv(rcBar.right - rcBar.left, max(0, min(Value, Maximum)), max(1, Maximum));
        DrawFrame(hdc, rcFill, L"widgets/bar_meter_horizontal", L"bar-active", LntColorSetWindow);
    }
};

struct PLASMA_FONTS
{
    HFONT Normal;
    HFONT Small;
    HFONT Bold;
    HFONT Heading1;
    HFONT Heading1Demi;
    HFONT Heading4Demi;
    INT NormalH;
    INT SmallH;
    INT Heading1H;
    INT Heading4H;
};

struct PLASMA_APPLET_ACTION
{
    INT Command;
    PCWSTR Icon;
    UINT Tooltip;
    BOOL bChecked;
};

class CPlasmaAppletHost
{
public:
    virtual HWND AppletWindow() = 0;
    virtual CPlasmaPainter *AppletPainter() = 0;
    virtual const PLASMA_FONTS *AppletFonts() = 0;
    virtual VOID AppletChanged(BOOL bRelayout) = 0;
    virtual VOID AppletHidePopup() = 0;
};

class CPlasmaApplet
{
public:
    CPlasmaAppletHost *m_Host;
    CPlasmaPainter *m_P;
    const PLASMA_FONTS *m_F;

    CPlasmaApplet() : m_Host(NULL), m_P(NULL), m_F(NULL)
    {
    }

    virtual ~CPlasmaApplet()
    {
    }

    VOID Attach(CPlasmaAppletHost *Host)
    {
        m_Host = Host;
        m_P = Host->AppletPainter();
        m_F = Host->AppletFonts();
    }

    INT Sc(INT Value) const
    {
        return m_P->Sc(Value);
    }

    virtual UINT TitleId() = 0;
    virtual PCWSTR ConfigureCommand() = 0;
    virtual UINT ConfigureTooltip() = 0;
    virtual UINT Actions(PLASMA_APPLET_ACTION *Actions, UINT Max)
    {
        return 0;
    }
    virtual VOID OnAction(INT Command, const RECT &rcButton)
    {
    }
    virtual VOID Open()
    {
    }
    virtual VOID Close()
    {
    }
    virtual BOOL Back()
    {
        return FALSE;
    }
    virtual INT HeaderHeight(HDC hdc)
    {
        return 0;
    }
    virtual INT FooterHeight(HDC hdc)
    {
        return 0;
    }
    virtual VOID Layout(HDC hdc, const RECT &rcHeader, const RECT &rcView, const RECT &rcFooter) = 0;
    virtual VOID Paint(HDC hdc) = 0;
    virtual VOID MouseMove(POINT pt, BOOL bPressed)
    {
    }
    virtual VOID MouseLeave()
    {
    }
    virtual VOID LButtonDown(POINT pt)
    {
    }
    virtual VOID LButtonUp(POINT pt)
    {
    }
    virtual VOID RButtonUp(POINT pt)
    {
    }
    virtual VOID Wheel(POINT pt, INT Delta)
    {
    }
    virtual BOOL KeyDown(WPARAM Key)
    {
        return FALSE;
    }
    virtual VOID Timer(UINT_PTR Id)
    {
    }
    virtual VOID Refresh()
    {
    }
    virtual BOOL Command(WPARAM wParam, LPARAM lParam)
    {
        return FALSE;
    }
    virtual HBRUSH CtlColor(HDC hdc, HWND hwndChild)
    {
        return NULL;
    }
    virtual VOID Focus()
    {
    }
};

CPlasmaApplet *PlasmaNotifications_Create(VOID);
CPlasmaApplet *PlasmaAudio_Create(VOID);
CPlasmaApplet *PlasmaPower_Create(VOID);
CPlasmaApplet *PlasmaMedia_Create(VOID);
BOOL PlasmaMedia_Present(VOID);
CPlasmaApplet *PlasmaBluetooth_Create(VOID);
CPlasmaApplet *PlasmaNetworks_Create(VOID);
