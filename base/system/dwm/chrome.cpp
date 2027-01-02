/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Independent GPU non-client window chrome and analytical border
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 * COPYRIGHT:   Copyright 2026 Earzu Chan
 */

#include <windows.h>
#include <d3d11.h>
#include <vssym32.h>
#include <string.h>

#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

#include "chrome.h"
#include "gpud3d_internal.h"
#include "gpugeometry.h"
#include "gpublurdamage.h"

extern "C" {
#include "framebuttons.h"
INT WINAPI InternalGetWindowText(HWND hWnd, LPWSTR lpString, INT nMaxCount);
}

namespace
{
struct ChromeButtonAtlasSlot
{
    ULONG SurfaceId;
    ULONG Signature;
    ULONG Stamp;
    RECTL Bounds;
    DwmGpuTexture Image;
};

struct ChromeCaptionSlot
{
    ULONGLONG WindowHandle;
    LONG Width;
    LONG Height;
    ULONG ButtonSignature;
    ULONG ChromeFlags;
    ULONG LayerKey;
    ULONG TextColor;
    ULONG TitleStamp;
    ULONGLONG IconHandle;
    ULONG Stamp;
    DwmGpuTexture Image;
};

struct ChromeState
{
    ChromeButtonAtlasSlot ButtonAtlases[8];
    ULONG ButtonStamp;
    ChromeCaptionSlot Captions[16];
    ULONG CaptionStamp;
};

ChromeState g_Chrome;

static void
SetRectConstants(DwmGpuConstants &Data, LONGLONG Left, LONGLONG Top,
                 LONGLONG Right, LONGLONG Bottom)
{
    Data.Rectangle[0] = (FLOAT)Left;
    Data.Rectangle[1] = (FLOAT)Top;
    Data.Rectangle[2] = (FLOAT)Right;
    Data.Rectangle[3] = (FLOAT)Bottom;
}

static void
SetBrushColor(FLOAT *Dst, COLORREF Color, FLOAT Alpha)
{
    Dst[0] = GetRValue(Color) / 255.0f;
    Dst[1] = GetGValue(Color) / 255.0f;
    Dst[2] = GetBValue(Color) / 255.0f;
    Dst[3] = Alpha;
}

static ID3D11ShaderResourceView *
AcquireButtonAtlasView(const DWM_WIN *Window, RECTL *OutBounds)
{
    ULONG Signature = DwmFrameButtonSignature(Window);
    ULONG Oldest = 0;

    if (!DwmFrameButtonBounds(Window, OutBounds))
        return NULL;

    for (ULONG i = 0; i < ARRAYSIZE(g_Chrome.ButtonAtlases); ++i)
    {
        ChromeButtonAtlasSlot &Slot = g_Chrome.ButtonAtlases[i];
        if (Slot.Image.View != NULL && Slot.SurfaceId == Window->SurfaceId &&
            Slot.Signature == Signature &&
            EqualRect((const RECT *)&Slot.Bounds, (const RECT *)OutBounds))
        {
            Slot.Stamp = ++g_Chrome.ButtonStamp;
            return Slot.Image.View;
        }
        if (Slot.Image.View == NULL || Slot.Stamp < g_Chrome.ButtonAtlases[Oldest].Stamp)
            Oldest = i;
    }

    ULONG *Pixels = DwmFrameButtonAtlas(Window, OutBounds);
    if (Pixels == NULL)
        return NULL;
    LONG Width = OutBounds->right - OutBounds->left;
    LONG Height = OutBounds->bottom - OutBounds->top;
    ChromeButtonAtlasSlot &Target = g_Chrome.ButtonAtlases[Oldest];
    BOOL Created = DwmGpuInternalCreateTexture(Target.Image, Width, Height, FALSE,
                                               (const BYTE *)Pixels,
                                               (ULONG)Width * sizeof(ULONG));
    HeapFree(GetProcessHeap(), 0, Pixels);
    if (!Created)
    {
        SetRectEmpty((RECT *)OutBounds);
        return NULL;
    }
    Target.SurfaceId = Window->SurfaceId;
    Target.Signature = Signature;
    Target.Bounds = *OutBounds;
    Target.Stamp = ++g_Chrome.ButtonStamp;
    return Target.Image.View;
}

static void
PaintNoRedirectionCaptionPass(HDC Dc, const DWM_WIN *Window, LONG Width, LONG Height,
                              HFONT Font, COLORREF TitleColor, const WCHAR *Title, INT TitleLen)
{
    BOOL ToolWindow = (Window->ChromeFlags & DWM_CHROME_TOOLWINDOW) != 0;
    BOOL HasSysMenu = (Window->ChromeFlags & DWM_CHROME_SYSMENU) != 0;
    BOOL Rtl = (Window->ChromeFlags & DWM_CHROME_RTL_LAYOUT) != 0;
    LNT_CAPTION_METRICS Layout = {};
    BOOL Themed = DwmFrameCaptionLayout(Window, &Layout);
    LONG FrameX = max(0L, Window->FrameBorderX);
    LONG Near = Themed ? FrameX + Layout.TitleMargin : max(Window->ClientX, 8L);
    LONG Far = Themed ? FrameX + Layout.SideMargin : max(Window->ClientX, 8L);
    LONG ButtonGap = Themed ? Layout.SideMargin : 6;
    LONG LeftEdge = Rtl ? Far : Near;
    LONG RightEdge = Width - (Rtl ? Near : Far);
    LONG Top = Themed ? max(0L, Window->FrameBorderY) + Layout.TopMargin : 0;
    LONG Bottom = Themed ? Height - Layout.BottomMargin : Height;

    for (ULONG b = 0; b < DWM_CAPTION_BUTTONS; ++b)
    {
        const RECTL &Btn = Window->CaptionButtons[b];
        if (Btn.right <= Btn.left || Btn.bottom <= Btn.top)
            continue;
        if (Window->CaptionState & DWM_CAPTION_STATE_RIGHT(b))
            RightEdge = min(RightEdge, Btn.left - ButtonGap);
        else
            LeftEdge = max(LeftEdge, Btn.right + ButtonGap);
    }

    if (HasSysMenu && !ToolWindow)
    {
        INT IconW = GetSystemMetrics(SM_CXSMICON);
        INT IconH = GetSystemMetrics(SM_CYSMICON);
        if (Themed)
            IconW = IconH = min(Layout.IconWidth, Layout.ButtonSize);
        LONG IconY = Themed ? Top + (Layout.ButtonSize - IconH) / 2 : max(0L, (Height - IconH) / 2);
        HICON Icon = Window->IconHandle != 0 ? (HICON)(ULONG_PTR)Window->IconHandle : NULL;
        LONG IconX = Rtl ? max(LeftEdge, RightEdge - IconW) : LeftEdge;
        BOOL IconDrawn = FALSE;

        if (Themed)
        {
            LONG Inset = FrameX + Layout.IconLeft + (Layout.IconWidth - IconW) / 2;
            IconX = Rtl ? Width - Inset - IconW : Inset;
        }
        if (Icon != NULL)
            IconDrawn = DrawIconEx(Dc, IconX, IconY, Icon, IconW, IconH, 0, NULL, DI_NORMAL);
        if (!IconDrawn)
        {
            HICON Fallback = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
            if (Fallback != NULL)
                IconDrawn = DrawIconEx(Dc, IconX, IconY, Fallback, IconW, IconH, 0, NULL, DI_NORMAL);
        }
        if (IconDrawn)
        {
            LONG TextInset = FrameX + Layout.IconLeft + Layout.IconWidth + Layout.IconGap;
            if (Themed && Rtl)
                RightEdge = Width - TextInset;
            else if (Themed)
                LeftEdge = TextInset;
            else if (Rtl)
                RightEdge = IconX - 6;
            else
                LeftEdge = IconX + IconW + 6;
        }
    }

    if (TitleLen > 0 && RightEdge > LeftEdge)
    {
        RECT TextRect = {LeftEdge, Top, RightEdge, Bottom};
        HGDIOBJ OldFont = Font != NULL ? SelectObject(Dc, Font) : NULL;
        SetBkMode(Dc, TRANSPARENT);
        SetTextColor(Dc, TitleColor);
        UINT Format = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX |
                      (Rtl ? (DT_RIGHT | DT_RTLREADING) : DT_LEFT);
        if (Themed && Layout.TitleAlignment == CA_CENTER)
        {
            RECT Extent = TextRect;
            DrawTextW(Dc, Title, TitleLen, &Extent, (Format & ~DT_END_ELLIPSIS) | DT_CALCRECT);
            LONG TextWidth = Extent.right - Extent.left;
            if (TextWidth < RightEdge - LeftEdge)
            {
                TextRect.left = min(max((Width - TextWidth) / 2, LeftEdge), RightEdge - TextWidth);
                TextRect.right = TextRect.left + TextWidth;
            }
        }
        else if (Themed && Layout.TitleAlignment == CA_RIGHT)
        {
            Format = Rtl ? (Format & ~DT_RIGHT) : (Format | DT_RIGHT);
        }
        DrawTextW(Dc, Title, TitleLen, &TextRect, Format);
        if (OldFont != NULL)
            SelectObject(Dc, OldFont);
    }
}

static LONG
DwmChromeCaptionHeight(const DWM_WIN *Window)
{
    return Window->CaptionHeight > 0 ? Window->CaptionHeight : Window->ClientY;
}

static COLORREF
ResolveCaptionTextColor(const DWM_WIN *Window)
{
    BOOL Active = (Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0;
    BOOL Dark = (Window->LayerFlags & DWM_WINDOW_DARK) != 0;

    if (Window->ChromeFlags & DWM_CHROME_CLASSIC)
        return GetSysColor(Active ? COLOR_CAPTIONTEXT : COLOR_INACTIVECAPTIONTEXT);
    if (Window->TextColor != DWM_COLOR_DEFAULT)
        return (COLORREF)Window->TextColor;
    if (!Dark && Window->BackdropColor != 0)
    {
        COLORREF Bg = (COLORREF)Window->BackdropColor;
        ULONG Luma = (77u * GetRValue(Bg) + 151u * GetGValue(Bg) + 28u * GetBValue(Bg)) >> 8;
        if (Luma < 128u)
            Dark = TRUE;
    }
    if (Dark)
        return Active ? RGB(255, 255, 255) : RGB(180, 180, 180);
    return Active ? RGB(20, 20, 20) : RGB(115, 115, 115);
}

static void
PaintClassicCaptionBar(HDC Dc, const DWM_WIN *Window, LONG Width, LONG Height,
                       HFONT Font, COLORREF TitleColor, const WCHAR *Title, INT TitleLen,
                       RECT *OutBarRect)
{
    BOOL Active = (Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0;
    BOOL ToolWindow = (Window->ChromeFlags & DWM_CHROME_TOOLWINDOW) != 0;
    BOOL HasSysMenu = (Window->ChromeFlags & DWM_CHROME_SYSMENU) != 0;
    BOOL Rtl = (Window->ChromeFlags & DWM_CHROME_RTL_LAYOUT) != 0;
    LONG FrameX = max(0L, Window->FrameBorderX);
    LONG FrameY = max(0L, Window->FrameBorderY);
    LONG BorderY = max(1L, GetSystemMetrics(SM_CYBORDER));
    LONG BarL = min(FrameX, Width);
    LONG BarR = max(BarL, Width - FrameX);
    LONG BarT = min(FrameY, Height);
    LONG BarB = max(BarT, Height - BorderY);
    BOOL Gradient = TRUE;

    OutBarRect->left = BarL;
    OutBarRect->top = BarT;
    OutBarRect->right = BarR;
    OutBarRect->bottom = Height;

    if (BarR <= BarL || BarB <= BarT)
        return;

    SystemParametersInfoW(SPI_GETGRADIENTCAPTIONS, 0, &Gradient, 0);
    COLORREF C0 = GetSysColor(Active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION);
    COLORREF C1 = Gradient ? GetSysColor(Active ? COLOR_GRADIENTACTIVECAPTION : COLOR_GRADIENTINACTIVECAPTION) : C0;

    if (C0 == C1 || BarR - BarL <= 1)
    {
        RECT Fill = {BarL, BarT, BarR, BarB};
        SetBkColor(Dc, C0);
        ExtTextOutW(Dc, 0, 0, ETO_OPAQUE, &Fill, NULL, 0, NULL);
    }
    else
    {
        LONG Span = BarR - BarL;
        LONG R0 = GetRValue(C0), G0 = GetGValue(C0), B0 = GetBValue(C0);
        LONG R1 = GetRValue(C1), G1 = GetGValue(C1), B1 = GetBValue(C1);
        for (LONG x = 0; x < Span; ++x)
        {
            COLORREF Col = RGB(R0 + ((R1 - R0) * x) / (Span - 1),
                               G0 + ((G1 - G0) * x) / (Span - 1),
                               B0 + ((B1 - B0) * x) / (Span - 1));
            RECT ColRc = {BarL + x, BarT, BarL + x + 1, BarB};
            SetBkColor(Dc, Col);
            ExtTextOutW(Dc, 0, 0, ETO_OPAQUE, &ColRc, NULL, 0, NULL);
        }
    }

    /* 1px separator line below classic title bar */
    if (Height > BarB)
    {
        RECT Sep = {BarL, BarB, BarR, Height};
        SetBkColor(Dc, GetSysColor(COLOR_3DFACE));
        ExtTextOutW(Dc, 0, 0, ETO_OPAQUE, &Sep, NULL, 0, NULL);
    }

    LONG LeftEdge = BarL + 3;
    LONG RightEdge = BarR - 3;
    for (ULONG b = 0; b < DWM_CAPTION_BUTTONS; ++b)
    {
        const RECTL &Btn = Window->CaptionButtons[b];
        if (Btn.right <= Btn.left || Btn.bottom <= Btn.top)
            continue;
        if (Window->CaptionState & DWM_CAPTION_STATE_RIGHT(b))
            RightEdge = min(RightEdge, Btn.left - 3);
        else
            LeftEdge = max(LeftEdge, Btn.right + 3);
    }

    if (HasSysMenu && !ToolWindow)
    {
        INT IconW = GetSystemMetrics(SM_CXSMICON);
        INT IconH = GetSystemMetrics(SM_CYSMICON);
        LONG CapH = BarB - BarT;
        if (IconH > CapH - 2 && CapH > 4)
            IconW = IconH = CapH - 2;
        LONG IconY = BarT + max(0L, (CapH - IconH) / 2);
        HICON Icon = Window->IconHandle != 0 ? (HICON)(ULONG_PTR)Window->IconHandle : NULL;
        LONG IconX = Rtl ? max(LeftEdge, RightEdge - IconW) : LeftEdge;
        BOOL IconDrawn = FALSE;

        if (Icon != NULL)
            IconDrawn = DrawIconEx(Dc, IconX, IconY, Icon, IconW, IconH, 0, NULL, DI_NORMAL);
        if (!IconDrawn)
        {
            HICON Fallback = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
            if (Fallback != NULL)
                IconDrawn = DrawIconEx(Dc, IconX, IconY, Fallback, IconW, IconH, 0, NULL, DI_NORMAL);
        }
        if (IconDrawn)
        {
            if (Rtl)
                RightEdge = IconX - 4;
            else
                LeftEdge = IconX + IconW + 4;
        }
    }

    if (TitleLen > 0 && RightEdge > LeftEdge)
    {
        RECT TextRect = {LeftEdge, BarT, RightEdge, BarB};
        HGDIOBJ OldFont = Font != NULL ? SelectObject(Dc, Font) : NULL;
        SetBkMode(Dc, TRANSPARENT);
        SetTextColor(Dc, TitleColor);
        UINT Format = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX |
                      (Rtl ? (DT_RIGHT | DT_RTLREADING) : DT_LEFT);
        DrawTextW(Dc, Title, TitleLen, &TextRect, Format);
        if (OldFont != NULL)
            SelectObject(Dc, OldFont);
    }
}

static ID3D11ShaderResourceView *
AcquireNoRedirectionCaptionView(const DWM_WIN *Window)
{
    LONG Width = Window->cx;
    LONG Height = DwmChromeCaptionHeight(Window);
    if (Width <= 0 || Height <= 0 || Width > 8192 || Height > 256)
        return NULL;

    ULONG BtnSig = DwmFrameButtonSignature(Window);
    ULONG LayerKey = Window->LayerFlags & (DWM_WINDOW_ACTIVE | DWM_WINDOW_DARK);
    ULONG ChromeKey = Window->ChromeFlags & (DWM_CHROME_SYSMENU | DWM_CHROME_TOOLWINDOW |
                                             DWM_CHROME_RTL_LAYOUT | DWM_CHROME_MAXIMIZED |
                                             DWM_CHROME_CLASSIC);
    COLORREF TitleColor = ResolveCaptionTextColor(Window);
    ULONG Oldest = 0;

    for (ULONG i = 0; i < ARRAYSIZE(g_Chrome.Captions); ++i)
    {
        ChromeCaptionSlot &Slot = g_Chrome.Captions[i];
        if (Slot.Image.View != NULL &&
            Slot.WindowHandle == Window->WindowHandle &&
            Slot.Width == Width &&
            Slot.Height == Height &&
            Slot.ButtonSignature == BtnSig &&
            Slot.ChromeFlags == ChromeKey &&
            Slot.LayerKey == LayerKey &&
            Slot.TextColor == (ULONG)TitleColor &&
            Slot.TitleStamp == Window->TitleStamp &&
            Slot.IconHandle == Window->IconHandle)
        {
            Slot.Stamp = ++g_Chrome.CaptionStamp;
            return Slot.Image.View;
        }
        if (Slot.Image.View == NULL || Slot.Stamp < g_Chrome.Captions[Oldest].Stamp)
            Oldest = i;
    }

    ULONG PixelCount = (ULONG)Width * (ULONG)Height;
    ULONG *BlackCopy = (ULONG *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)PixelCount * sizeof(ULONG));
    ULONG *Premul = (ULONG *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)PixelCount * sizeof(ULONG));
    if (BlackCopy == NULL || Premul == NULL)
    {
        if (BlackCopy != NULL) HeapFree(GetProcessHeap(), 0, BlackCopy);
        if (Premul != NULL) HeapFree(GetProcessHeap(), 0, Premul);
        return NULL;
    }

    HDC Dc = CreateCompatibleDC(NULL);
    BITMAPINFO Bmi = {};
    Bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Bmi.bmiHeader.biWidth = Width;
    Bmi.bmiHeader.biHeight = -Height;
    Bmi.bmiHeader.biPlanes = 1;
    Bmi.bmiHeader.biBitCount = 32;
    Bmi.bmiHeader.biCompression = BI_RGB;
    ULONG *Bits = NULL;
    HBITMAP Dib = Dc != NULL ? CreateDIBSection(Dc, &Bmi, DIB_RGB_COLORS, (void **)&Bits, NULL, 0) : NULL;
    if (Dib == NULL || Bits == NULL)
    {
        if (Dib != NULL) DeleteObject(Dib);
        if (Dc != NULL) DeleteDC(Dc);
        HeapFree(GetProcessHeap(), 0, BlackCopy);
        HeapFree(GetProcessHeap(), 0, Premul);
        return NULL;
    }

    WCHAR Title[256] = {};
    INT TitleLen = 0;
    if (Window->WindowHandle != 0 && Window->TitleStamp != 0)
    {
        TitleLen = InternalGetWindowText((HWND)(ULONG_PTR)Window->WindowHandle,
                                         Title, ARRAYSIZE(Title));
        if (TitleLen < 0)
            TitleLen = 0;
    }

    NONCLIENTMETRICSW Metrics = {sizeof(Metrics)};
    HFONT Font = NULL;
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
    {
        Font = CreateFontIndirectW((Window->ChromeFlags & DWM_CHROME_TOOLWINDOW) ?
                                   &Metrics.lfSmCaptionFont : &Metrics.lfCaptionFont);
    }

    HGDIOBJ OldBmp = SelectObject(Dc, Dib);

    if (Window->ChromeFlags & DWM_CHROME_CLASSIC)
    {
        RECT BarRect = {};
        ZeroMemory(Bits, (SIZE_T)PixelCount * sizeof(ULONG));
        ZeroMemory(Premul, (SIZE_T)PixelCount * sizeof(ULONG));
        PaintClassicCaptionBar(Dc, Window, Width, Height, Font, TitleColor, Title, TitleLen, &BarRect);
        GdiFlush();
        for (LONG y = max(0L, BarRect.top); y < min(Height, BarRect.bottom); ++y)
        {
            for (LONG x = max(0L, BarRect.left); x < min(Width, BarRect.right); ++x)
            {
                Premul[(SIZE_T)y * (ULONG)Width + (ULONG)x] =
                    0xFF000000u | (Bits[(SIZE_T)y * (ULONG)Width + (ULONG)x] & 0x00FFFFFFu);
            }
        }
    }
    else
    {
        ZeroMemory(Bits, (SIZE_T)PixelCount * sizeof(ULONG));
        PaintNoRedirectionCaptionPass(Dc, Window, Width, Height, Font, TitleColor, Title, TitleLen);
        GdiFlush();
        CopyMemory(BlackCopy, Bits, (SIZE_T)PixelCount * sizeof(ULONG));

        for (ULONG i = 0; i < PixelCount; ++i)
            Bits[i] = 0x00FFFFFFu;
        PaintNoRedirectionCaptionPass(Dc, Window, Width, Height, Font, TitleColor, Title, TitleLen);
        GdiFlush();

        for (ULONG i = 0; i < PixelCount; ++i)
        {
            ULONG Black = BlackCopy[i];
            ULONG White = Bits[i];
            LONG Br = (LONG)((Black >> 16) & 0xFFu);
            LONG Bg = (LONG)((Black >> 8) & 0xFFu);
            LONG Bb = (LONG)(Black & 0xFFu);
            LONG Wr = (LONG)((White >> 16) & 0xFFu);
            LONG Wg = (LONG)((White >> 8) & 0xFFu);
            LONG Wb = (LONG)(White & 0xFFu);
            LONG Diff = ((Wr - Br) + (Wg - Bg) + (Wb - Bb) + 1) / 3;
            LONG Alpha = 255 - Diff;
            if (Alpha <= 0)
            {
                Premul[i] = 0;
            }
            else
            {
                if (Alpha > 255)
                    Alpha = 255;
                ULONG A = (ULONG)Alpha;
                ULONG R = (ULONG)max(0, min(Alpha, Br));
                ULONG G = (ULONG)max(0, min(Alpha, Bg));
                ULONG B = (ULONG)max(0, min(Alpha, Bb));
                Premul[i] = (A << 24) | (R << 16) | (G << 8) | B;
            }
        }
    }

    if (Window->CaptionState & DWM_CAPTION_STATE_VALID)
    {
        for (ULONG b = 0; b < DWM_CAPTION_BUTTONS; ++b)
        {
            const RECTL &Btn = Window->CaptionButtons[b];
            const ULONG *BtnPixels = DwmFrameButtonImage(Window, b);
            if (BtnPixels == NULL)
                continue;
            LONG BtnW = Btn.right - Btn.left;
            LONG BtnH = Btn.bottom - Btn.top;
            for (LONG y = 0; y < BtnH; ++y)
            {
                LONG DstY = Btn.top + y;
                if (DstY < 0 || DstY >= Height)
                    continue;
                for (LONG x = 0; x < BtnW; ++x)
                {
                    LONG DstX = Btn.left + x;
                    if (DstX < 0 || DstX >= Width)
                        continue;
                    ULONG Src = BtnPixels[(SIZE_T)y * (ULONG)BtnW + (ULONG)x];
                    ULONG Sa = Src >> 24;
                    if (Sa == 255)
                    {
                        Premul[(SIZE_T)DstY * (ULONG)Width + (ULONG)DstX] = Src;
                    }
                    else if (Sa != 0)
                    {
                        ULONG Dst = Premul[(SIZE_T)DstY * (ULONG)Width + (ULONG)DstX];
                        ULONG Inv = 255u - Sa;
                        ULONG OutA = Sa + (((Dst >> 24) * Inv + 127u) / 255u);
                        ULONG OutR = ((Src >> 16) & 0xFFu) + ((((Dst >> 16) & 0xFFu) * Inv + 127u) / 255u);
                        ULONG OutG = ((Src >> 8) & 0xFFu) + ((((Dst >> 8) & 0xFFu) * Inv + 127u) / 255u);
                        ULONG OutB = (Src & 0xFFu) + (((Dst & 0xFFu) * Inv + 127u) / 255u);
                        Premul[(SIZE_T)DstY * (ULONG)Width + (ULONG)DstX] =
                            (min(OutA, 255u) << 24) | (min(OutR, 255u) << 16) |
                            (min(OutG, 255u) << 8) | min(OutB, 255u);
                    }
                }
            }
        }
    }

    SelectObject(Dc, OldBmp);
    if (Font != NULL)
        DeleteObject(Font);
    DeleteObject(Dib);
    DeleteDC(Dc);
    HeapFree(GetProcessHeap(), 0, BlackCopy);

    ChromeCaptionSlot &Target = g_Chrome.Captions[Oldest];
    BOOL Created = DwmGpuInternalCreateTexture(Target.Image, Width, Height, FALSE,
                                               (const BYTE *)Premul,
                                               (ULONG)Width * sizeof(ULONG));
    HeapFree(GetProcessHeap(), 0, Premul);
    if (!Created)
        return NULL;

    Target.WindowHandle = Window->WindowHandle;
    Target.Width = Width;
    Target.Height = Height;
    Target.ButtonSignature = BtnSig;
    Target.ChromeFlags = ChromeKey;
    Target.LayerKey = LayerKey;
    Target.TextColor = (ULONG)TitleColor;
    Target.TitleStamp = Window->TitleStamp;
    Target.IconHandle = Window->IconHandle;
    Target.Stamp = ++g_Chrome.CaptionStamp;
    return Target.Image.View;
}

static COLORREF
ResolveCaptionFrameColor(const DWM_WIN *Window)
{
    if (DWM_COLOR_IS_SET(Window->CaptionColor))
        return (COLORREF)Window->CaptionColor;
    if (Window->CaptionColor == DWM_COLOR_NONE)
        return (Window->LayerFlags & DWM_WINDOW_DARK) ? RGB(0, 0, 0) : RGB(255, 255, 255);
    if (Window->BackdropColor != 0)
        return (COLORREF)Window->BackdropColor;

    COLORREF Fill;
    if ((Window->LayerFlags & DWM_WINDOW_FRAME_ALPHA) != 0 &&
        (Window->ChromeFlags & DWM_CHROME_OPAQUE_PAINT) == 0 && DwmFrameFillColor(Window, &Fill))
        return Fill;

    BOOL Active = (Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0;
    BOOL Dark = (Window->LayerFlags & DWM_WINDOW_DARK) != 0;
    if (Dark)
        return Active ? RGB(32, 32, 32) : RGB(43, 43, 43);
    return Active ? RGB(243, 243, 243) : RGB(249, 249, 249);
}

static BOOL
DrawCustomCaptionColorBands(DwmGpuTexture &Canvas, const DWM_WIN *Window,
                            const DWM_GPU_WINDOW_GEOMETRY &Geometry,
                            FLOAT WinAlpha, FLOAT CornerRadius)
{
    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();
    LONGLONG WinL = Geometry.Left;
    LONGLONG WinT = Geometry.Top;
    LONGLONG WinR = Geometry.Left + Geometry.Width;
    LONGLONG WinB = Geometry.Top + Geometry.Height;
    LONGLONG CliL = WinL + Window->ClientX;
    LONGLONG CliT = WinT + Window->ClientY;
    LONGLONG CliR = WinL + Window->ClientX + Window->ClientWidth;
    LONGLONG CliB = WinT + Window->ClientY + Window->ClientHeight;

    RECT Bands[4];
    ULONG Count = 0;
    if (CliT > WinT && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, WinL, WinT, WinR, CliT))
        ++Count;
    if (CliB < WinB && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, WinL, CliB, WinR, WinB))
        ++Count;
    LONGLONG MidT = max(WinT, CliT);
    LONGLONG MidB = min(WinB, CliB);
    if (MidB > MidT)
    {
        if (CliL > WinL && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, WinL, MidT, CliL, MidB))
            ++Count;
        if (CliR < WinR && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, CliR, MidT, WinR, MidB))
            ++Count;
    }

    return DwmBackdropRenderSolidBands(Canvas, WinL, WinT, Geometry.Width, Geometry.Height,
                                       Bands, Count, ResolveCaptionFrameColor(Window),
                                       WinAlpha, CornerRadius);
}

static BOOL
DrawAnalyticalBorder(DwmGpuTexture &Canvas, const DWM_WIN *Window,
                     const DWM_GPU_WINDOW_GEOMETRY &Geometry,
                     FLOAT WinAlpha, FLOAT CornerRadius)
{
    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();
    LONGLONG WinL = Geometry.Left;
    LONGLONG WinT = Geometry.Top;
    LONGLONG WinR = Geometry.Left + Geometry.Width;
    LONGLONG WinB = Geometry.Top + Geometry.Height;

    BOOL Active = (Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0;
    BOOL Dark = (Window->LayerFlags & DWM_WINDOW_DARK) != 0;
    COLORREF BorderRgb;
    FLOAT BorderAlpha;

    if (Window->BorderColor != DWM_COLOR_DEFAULT)
    {
        BorderRgb = (COLORREF)Window->BorderColor;
        BorderAlpha = 1.0f;
    }
    else if (Dark)
    {
        BorderRgb = Active ? RGB(76, 76, 76) : RGB(56, 56, 56);
        BorderAlpha = Active ? 0.78f : 0.55f;
    }
    else
    {
        BorderRgb = Active ? RGB(117, 117, 117) : RGB(140, 140, 140);
        BorderAlpha = Active ? 0.42f : 0.30f;
    }

    DwmGpuConstants Data = {};
    SetRectConstants(Data, WinL, WinT, WinR, WinB);
    Data.ClientRect[0] = (FLOAT)WinL;
    Data.ClientRect[1] = (FLOAT)WinT;
    Data.ClientRect[2] = (FLOAT)Geometry.Width;
    Data.ClientRect[3] = (FLOAT)Geometry.Height;
    Data.SourceSize[2] = WinAlpha;
    Data.SourceSize[3] = CornerRadius;
    SetBrushColor(Data.Brush, BorderRgb, BorderAlpha);

    LONG Band = max((LONG)CornerRadius + 2L, 2L);
    RECT Strips[4];
    ULONG StripCount = 0;

    if (Geometry.Height <= Band * 2 || Geometry.Width <= Band * 2)
    {
        if (DwmGpuDamageBounds(&Strips[0], CanvasW, CanvasH, WinL, WinT, WinR, WinB))
            StripCount = 1;
    }
    else
    {
        if (DwmGpuDamageBounds(&Strips[StripCount], CanvasW, CanvasH, WinL, WinT, WinR, WinT + Band))
            ++StripCount;
        if (DwmGpuDamageBounds(&Strips[StripCount], CanvasW, CanvasH, WinL, WinB - Band, WinR, WinB))
            ++StripCount;
        if (DwmGpuDamageBounds(&Strips[StripCount], CanvasW, CanvasH,
                               WinL, WinT + Band, WinL + 2, WinB - Band))
            ++StripCount;
        if (DwmGpuDamageBounds(&Strips[StripCount], CanvasW, CanvasH,
                               WinR - 2, WinT + Band, WinR, WinB - Band))
            ++StripCount;
    }

    for (ULONG i = 0; i < StripCount; ++i)
    {
        if (DwmGpuInternalDrawIntersects(Strips[i]) &&
            !DwmGpuInternalDraw(Canvas, DwmShaderBorder, DwmGpuInternalClipDraw(Strips[i]),
                                Data, NULL, NULL, TRUE, TRUE))
        {
            return FALSE;
        }
    }
    return TRUE;
}
} // namespace

extern "C" void
DwmChromeResetResources(void)
{
    for (ULONG i = 0; i < ARRAYSIZE(g_Chrome.ButtonAtlases); ++i)
    {
        g_Chrome.ButtonAtlases[i].Image.Reset();
        g_Chrome.ButtonAtlases[i].SurfaceId = 0;
        g_Chrome.ButtonAtlases[i].Signature = 0;
        g_Chrome.ButtonAtlases[i].Stamp = 0;
    }
    g_Chrome.ButtonStamp = 0;
    for (ULONG i = 0; i < ARRAYSIZE(g_Chrome.Captions); ++i)
    {
        g_Chrome.Captions[i].Image.Reset();
        g_Chrome.Captions[i].WindowHandle = 0;
        g_Chrome.Captions[i].Stamp = 0;
    }
    g_Chrome.CaptionStamp = 0;
}

extern "C" BOOL
DwmChromeRenderExtendedButtons(const DWM_WIN *Window, LONG OriginX, LONG OriginY)
{
    if (!DwmGpuInternalIsActive() || Window == NULL)
        return FALSE;

    if ((Window->ChromeFlags & DWM_CHROME_CLASSIC) && !(Window->LayerFlags & DWM_WINDOW_FRAME_ALPHA))
        return TRUE;

    BOOL NoRedirection = (Window->ChromeFlags & DWM_CHROME_NO_REDIRECTION) != 0;
    BOOL HasDwmCaption = ((Window->ChromeFlags & (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_DWM_CAPTION)) != 0) &&
                         (Window->ChromeFlags & DWM_CHROME_HAS_CAPTION) != 0 &&
                         DwmChromeCaptionHeight(Window) > 0;
    BOOL HasExtendedButtons = !HasDwmCaption &&
                              ((Window->LayerFlags & DWM_WINDOW_FRAME_ALPHA) != 0 ||
                               (NoRedirection && (Window->CaptionState & DWM_CAPTION_STATE_VALID) != 0));
    if (!HasExtendedButtons)
        return TRUE;

    DWM_GPU_WINDOW_GEOMETRY Geometry;
    if (!DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return TRUE;

    FLOAT WinAlpha = (Window->LayerFlags & DWM_LWA_ALPHA) ? min(Window->Alpha, 255u) / 255.0f : 1.0f;
    if (WinAlpha <= 0.0f)
        return TRUE;

    DwmGpuTexture *Canvas = DwmGpuInternalCanvas();
    if (Canvas == NULL)
        return FALSE;

    RECTL BtnBounds;
    if (!DwmFrameButtonBounds(Window, &BtnBounds))
        return TRUE;

    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();
    LONGLONG WinL = Geometry.Left;
    LONGLONG WinT = Geometry.Top;
    LONGLONG WinR = Geometry.Left + Geometry.Width;
    LONGLONG WinB = Geometry.Top + Geometry.Height;
    FLOAT CornerRadius = (FLOAT)min(Window->CornerRadius,
                                    (ULONG)min(Geometry.Width / 2, Geometry.Height / 2));

    LONGLONG BtnL = WinL + BtnBounds.left;
    LONGLONG BtnT = WinT + BtnBounds.top;
    LONGLONG BtnR = WinL + BtnBounds.right;
    LONGLONG BtnB = WinT + BtnBounds.bottom;
    RECT BtnClip;
    if (DwmGpuDamageBounds(&BtnClip, CanvasW, CanvasH, BtnL, BtnT, BtnR, BtnB) &&
        DwmGpuInternalDrawIntersects(BtnClip))
    {
        ID3D11ShaderResourceView *BtnView = AcquireButtonAtlasView(Window, &BtnBounds);
        if (BtnView != NULL)
        {
            DwmGpuConstants Data = {};
            SetRectConstants(Data, BtnL, BtnT, BtnR, BtnB);
            Data.ClientRect[0] = (FLOAT)WinL;
            Data.ClientRect[1] = (FLOAT)WinT;
            Data.ClientRect[2] = (FLOAT)WinR;
            Data.ClientRect[3] = (FLOAT)WinB;
            Data.SourceSize[2] = WinAlpha;
            Data.SourceSize[3] = CornerRadius;
            if (!DwmGpuInternalDraw(*Canvas, DwmShaderChrome, DwmGpuInternalClipDraw(BtnClip),
                                    Data, BtnView, NULL, TRUE, TRUE))
            {
                return FALSE;
            }
        }
    }
    return TRUE;
}

static BOOL
DrawClassicFrameBands(DwmGpuTexture &Canvas, const DWM_WIN *Window,
                      const DWM_GPU_WINDOW_GEOMETRY &Geometry, FLOAT WinAlpha)
{
    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();
    LONGLONG WinL = Geometry.Left;
    LONGLONG WinT = Geometry.Top;
    LONGLONG WinR = Geometry.Left + Geometry.Width;
    LONGLONG WinB = Geometry.Top + Geometry.Height;
    LONGLONG FrameX = max(0L, Window->FrameBorderX);
    LONGLONG FrameY = max(0L, Window->FrameBorderY);
    LONGLONG CapH = (Window->ChromeFlags & DWM_CHROME_HAS_CAPTION) ? DwmChromeCaptionHeight(Window) : FrameY;

    LONGLONG InL = min(WinL + FrameX, WinR);
    LONGLONG InR = max(InL, WinR - FrameX);
    LONGLONG InT = min(WinT + max(FrameY, CapH), WinB);
    LONGLONG InB = max(InT, WinB - FrameY);

    /* 1. Classic 3DFACE frame body across the 4 outer border bands */
    RECT Bands[4];
    ULONG Count = 0;
    if (InT > WinT && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, WinL, WinT, WinR, InT))
        ++Count;
    if (InB < WinB && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, WinL, InB, WinR, WinB))
        ++Count;
    if (InB > InT)
    {
        if (InL > WinL && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, WinL, InT, InL, InB))
            ++Count;
        if (InR < WinR && DwmGpuDamageBounds(&Bands[Count], CanvasW, CanvasH, InR, InT, WinR, InB))
            ++Count;
    }
    if (Count > 0 &&
        !DwmBackdropRenderSolidBands(Canvas, WinL, WinT, Geometry.Width, Geometry.Height,
                                     Bands, Count, GetSysColor(COLOR_3DFACE), WinAlpha, 0.0f))
    {
        return FALSE;
    }

    /* 2. Authentic 90s 3D raised bevel around outer perimeter (DPI-scaled, skipped when maximized) */
    if (!(Window->ChromeFlags & DWM_CHROME_MAXIMIZED) && Geometry.Width >= 4 && Geometry.Height >= 4)
    {
        HDC ScreenDc = GetDC(NULL);
        LONG Dpi = ScreenDc ? GetDeviceCaps(ScreenDc, LOGPIXELSY) : 96;
        if (ScreenDc)
            ReleaseDC(NULL, ScreenDc);
        LONG Step = max(1L, (Dpi + 48) / 96);
        LONG MaxStep = min(FrameX, FrameY) / 2;
        if (MaxStep >= 1 && Step > MaxStep)
            Step = MaxStep;
        RECT Edge[2];
        ULONG N;

        /* Outer top-left: 3DLIGHT */
        N = 0;
        if (DwmGpuDamageBounds(&Edge[N], CanvasW, CanvasH, WinL, WinT, WinR - Step, WinT + Step)) ++N;
        if (DwmGpuDamageBounds(&Edge[N], CanvasW, CanvasH, WinL, WinT, WinL + Step, WinB - Step)) ++N;
        if (N > 0 && !DwmBackdropRenderSolidBands(Canvas, WinL, WinT, Geometry.Width, Geometry.Height,
                                                  Edge, N, GetSysColor(COLOR_3DLIGHT), WinAlpha, 0.0f))
            return FALSE;

        /* Outer bottom-right: 3DDKSHADOW */
        N = 0;
        if (DwmGpuDamageBounds(&Edge[N], CanvasW, CanvasH, WinL, WinB - Step, WinR, WinB)) ++N;
        if (DwmGpuDamageBounds(&Edge[N], CanvasW, CanvasH, WinR - Step, WinT, WinR, WinB)) ++N;
        if (N > 0 && !DwmBackdropRenderSolidBands(Canvas, WinL, WinT, Geometry.Width, Geometry.Height,
                                                  Edge, N, GetSysColor(COLOR_3DDKSHADOW), WinAlpha, 0.0f))
            return FALSE;

        /* Inner top-left (+Step): 3DHILIGHT */
        N = 0;
        if (DwmGpuDamageBounds(&Edge[N], CanvasW, CanvasH, WinL + Step, WinT + Step, WinR - 2 * Step, WinT + 2 * Step)) ++N;
        if (DwmGpuDamageBounds(&Edge[N], CanvasW, CanvasH, WinL + Step, WinT + Step, WinL + 2 * Step, WinB - 2 * Step)) ++N;
        if (N > 0 && !DwmBackdropRenderSolidBands(Canvas, WinL, WinT, Geometry.Width, Geometry.Height,
                                                  Edge, N, GetSysColor(COLOR_3DHILIGHT), WinAlpha, 0.0f))
            return FALSE;

        /* Inner bottom-right (-Step): 3DSHADOW */
        N = 0;
        if (DwmGpuDamageBounds(&Edge[N], CanvasW, CanvasH, WinL + Step, WinB - 2 * Step, WinR - Step, WinB - Step)) ++N;
        if (DwmGpuDamageBounds(&Edge[N], CanvasW, CanvasH, WinR - 2 * Step, WinT + Step, WinR - Step, WinB - Step)) ++N;
        if (N > 0 && !DwmBackdropRenderSolidBands(Canvas, WinL, WinT, Geometry.Width, Geometry.Height,
                                                  Edge, N, GetSysColor(COLOR_3DSHADOW), WinAlpha, 0.0f))
            return FALSE;
    }

    return TRUE;
}

extern "C" BOOL
DwmChromeRenderWindow(const DWM_WIN *Window, LONG OriginX, LONG OriginY)
{
    if (!DwmGpuInternalIsActive() || Window == NULL)
        return FALSE;

    BOOL Classic = (Window->ChromeFlags & DWM_CHROME_CLASSIC) != 0;
    BOOL NoRedirection = (Window->ChromeFlags & DWM_CHROME_NO_REDIRECTION) != 0;
    BOOL HasDwmCaption = ((Window->ChromeFlags & (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_DWM_CAPTION)) != 0) &&
                         (Window->ChromeFlags & DWM_CHROME_HAS_CAPTION) != 0 &&
                         DwmChromeCaptionHeight(Window) > 0;
    BOOL HasBorder = !Classic &&
                     (Window->ChromeFlags & DWM_CHROME_HAS_BORDER) != 0 &&
                     Window->BorderColor != DWM_COLOR_NONE;

    if (!Classic && !HasDwmCaption && !HasBorder)
        return TRUE;

    DWM_GPU_WINDOW_GEOMETRY Geometry;
    if (!DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return TRUE;

    FLOAT WinAlpha = (Window->LayerFlags & DWM_LWA_ALPHA) ? min(Window->Alpha, 255u) / 255.0f : 1.0f;
    if (WinAlpha <= 0.0f)
        return TRUE;

    DwmGpuTexture *Canvas = DwmGpuInternalCanvas();
    if (Canvas == NULL)
        return FALSE;

    LONG CanvasW = DwmGpuInternalCanvasWidth();
    LONG CanvasH = DwmGpuInternalCanvasHeight();
    LONGLONG WinL = Geometry.Left;
    LONGLONG WinT = Geometry.Top;
    LONGLONG WinR = Geometry.Left + Geometry.Width;
    LONGLONG WinB = Geometry.Top + Geometry.Height;
    FLOAT CornerRadius = Classic ? 0.0f :
                         (FLOAT)min(Window->CornerRadius,
                                    (ULONG)min(Geometry.Width / 2, Geometry.Height / 2));

    if (Classic && !DrawClassicFrameBands(*Canvas, Window, Geometry, WinAlpha))
        return FALSE;

    if (HasDwmCaption)
    {
        LONGLONG CapH = DwmChromeCaptionHeight(Window);
        if (!Classic)
        {
            BOOL HasLayer1Backdrop = Window->BackdropType >= DWM_BACKDROP_MAIN &&
                                     Window->BackdropType <= DWM_BACKDROP_TABBED &&
                                     Window->BackdropRegion != 0;
            BOOL Layer1CoversCaptionColor = HasLayer1Backdrop &&
                                            Window->BackdropRegion == DWM_BACKDROP_REGION_NONCLIENT;
            if (!HasLayer1Backdrop ||
                (DWM_COLOR_IS_SET(Window->CaptionColor) && !Layer1CoversCaptionColor))
            {
                if (NoRedirection)
                {
                    if (!DrawCustomCaptionColorBands(*Canvas, Window, Geometry, WinAlpha, CornerRadius))
                        return FALSE;
                }
                else if (CapH > 0)
                {
                    RECT TopBand;
                    if (DwmGpuDamageBounds(&TopBand, CanvasW, CanvasH, WinL, WinT, WinR, WinT + CapH) &&
                        !DwmBackdropRenderSolidBands(*Canvas, WinL, WinT, Geometry.Width, Geometry.Height,
                                                     &TopBand, 1, ResolveCaptionFrameColor(Window),
                                                     WinAlpha, CornerRadius))
                    {
                        return FALSE;
                    }
                }
            }
        }

        RECT CapClip;
        if (CapH > 0 &&
            DwmGpuDamageBounds(&CapClip, CanvasW, CanvasH, WinL, WinT, WinR, WinT + CapH) &&
            DwmGpuInternalDrawIntersects(CapClip))
        {
            ID3D11ShaderResourceView *CaptionView = AcquireNoRedirectionCaptionView(Window);
            if (CaptionView != NULL)
            {
                DwmGpuConstants Data = {};
                SetRectConstants(Data, WinL, WinT, WinR, WinT + CapH);
                Data.ClientRect[0] = (FLOAT)WinL;
                Data.ClientRect[1] = (FLOAT)WinT;
                Data.ClientRect[2] = (FLOAT)WinR;
                Data.ClientRect[3] = (FLOAT)WinB;
                Data.SourceSize[2] = WinAlpha;
                Data.SourceSize[3] = CornerRadius;
                if (!DwmGpuInternalDraw(*Canvas, DwmShaderChrome, DwmGpuInternalClipDraw(CapClip),
                                        Data, CaptionView, NULL, TRUE, TRUE))
                {
                    return FALSE;
                }
            }
        }
    }

    if (HasBorder && !DrawAnalyticalBorder(*Canvas, Window, Geometry, WinAlpha, CornerRadius))
        return FALSE;

    return TRUE;
}
