/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     True-alpha caption buttons for DWM window chrome
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 * COPYRIGHT:   Copyright 2026 Earzu Chan
 */

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/dwmframe.h>

#include "framebuttons.h"

#define DWM_FRAME_BUTTON_CACHE 24
#define DWM_FRAME_BUTTON_MAX   256
#define DWM_FRAME_BTN_CLASSIC  0x80000000u

typedef BOOL (WINAPI *PFN_DRAW_CAPTION_BUTTON)(HDC, const RECT *, UINT, ULONG, BOOL, BOOL);
typedef ULONG (WINAPI *PFN_CAPTION_BUTTON_GENERATION)(VOID);
typedef BOOL (WINAPI *PFN_FRAME_OUTLINE)(BOOL, COLORREF *);
typedef BOOL (WINAPI *PFN_CAPTION_LAYOUT)(UINT, PLNT_CAPTION_METRICS);

typedef struct _DWM_FRAME_BUTTON
{
    ULONG Button;
    ULONG State;
    ULONG Width;
    ULONG Height;
    ULONG Flags;
    ULONG Generation;
    ULONG Stamp;
    ULONG *Pixels;
} DWM_FRAME_BUTTON;

static DWM_FRAME_BUTTON g_frameButtons[DWM_FRAME_BUTTON_CACHE];
static ULONG g_frameButtonStamp;
static PFN_DRAW_CAPTION_BUTTON g_drawCaptionButton;
static PFN_CAPTION_BUTTON_GENERATION g_captionButtonGeneration;
static PFN_FRAME_OUTLINE g_frameOutline;
static PFN_CAPTION_LAYOUT g_captionLayout;
static BOOL g_drawCaptionButtonLoaded;

static VOID
DwmFrameLoadButtonDrawing(VOID)
{
    HMODULE Module;

    if (g_drawCaptionButtonLoaded)
        return;
    g_drawCaptionButtonLoaded = TRUE;
    Module = LoadLibraryW(L"uxtheme.dll");
    if (Module == NULL)
        return;
    g_drawCaptionButton = (PFN_DRAW_CAPTION_BUTTON)GetProcAddress(Module, "ThemeDwmDrawCaptionButton");
    g_captionButtonGeneration =
        (PFN_CAPTION_BUTTON_GENERATION)GetProcAddress(Module, "ThemeDwmCaptionButtonGeneration");
    g_frameOutline = (PFN_FRAME_OUTLINE)GetProcAddress(Module, "ThemeDwmGetFrameOutline");
    g_captionLayout = (PFN_CAPTION_LAYOUT)GetProcAddress(Module, "ThemeDwmGetCaptionLayout");
}

BOOL
DwmFrameCaptionLayout(const DWM_WIN *Window, PLNT_CAPTION_METRICS Metrics)
{
    DwmFrameLoadButtonDrawing();
    return g_captionLayout != NULL && g_captionLayout(GetDpiForWindow((HWND)(ULONG_PTR)Window->WindowHandle), Metrics);
}

static ULONG
DwmFrameButtonGeneration(VOID)
{
    DwmFrameLoadButtonDrawing();
    return g_captionButtonGeneration != NULL ? g_captionButtonGeneration() : 0;
}

static ULONG
DwmFrameButtonState(const DWM_WIN *Window, ULONG Button)
{
    ULONG Mask = DWM_CAPTION_STATE_HOT(Button) | DWM_CAPTION_STATE_PRESSED(Button) |
                 DWM_CAPTION_STATE_DISABLED(Button) | DWM_CAPTION_STATE_RESTORE |
                 DWM_CAPTION_STATE_TOOLWINDOW;

    /* A close button without the other two has its own shape */
    if (Button == DWM_CAPTION_BUTTON_CLOSE)
        Mask |= DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_MAXIMIZE) |
                DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_MINIMIZE);
    return Window->CaptionState & Mask;
}

static void
DwmFrameDrawFallbackButton(HDC Dc, const RECT *Rect, ULONG Button, ULONG State,
                           BOOL Active, BOOL Dark)
{
    BOOL Disabled = (State & DWM_CAPTION_STATE_DISABLED(Button)) != 0;
    BOOL Pressed = !Disabled && (State & DWM_CAPTION_STATE_PRESSED(Button)) != 0;
    BOOL Hot = !Disabled && !Pressed && (State & DWM_CAPTION_STATE_HOT(Button)) != 0;
    BOOL CloseFill = FALSE;
    COLORREF Foreground;
    HPEN Pen, OldPen;
    HBRUSH OldBrush;
    LONG CenterX, CenterY, Radius;

    if (Hot || Pressed)
    {
        COLORREF Fill;
        HBRUSH Brush;

        if (Button == DWM_CAPTION_BUTTON_CLOSE)
        {
            Fill = Pressed ? RGB(176, 39, 25) : RGB(196, 43, 28);
            CloseFill = TRUE;
        }
        else if (Dark)
        {
            Fill = Pressed ? RGB(58, 62, 70) : RGB(68, 72, 80);
        }
        else
        {
            Fill = Pressed ? RGB(224, 224, 224) : RGB(233, 233, 233);
        }
        Brush = CreateSolidBrush(Fill);
        if (Brush != NULL)
        {
            FillRect(Dc, Rect, Brush);
            DeleteObject(Brush);
        }
    }

    if (CloseFill)
        Foreground = RGB(255, 255, 255);
    else if (Disabled)
        Foreground = Dark ? RGB(105, 105, 105) : RGB(176, 176, 176);
    else if (!Active && !Hot && !Pressed)
        Foreground = Dark ? RGB(160, 160, 160) : RGB(130, 130, 130);
    else
        Foreground = Dark ? RGB(255, 255, 255) : RGB(0, 0, 0);

    CenterX = (Rect->left + Rect->right) / 2;
    CenterY = (Rect->top + Rect->bottom) / 2;
    Radius = min(Rect->right - Rect->left, Rect->bottom - Rect->top) / 6;
    if (Radius < 4)
        Radius = 4;

    Pen = CreatePen(PS_SOLID, 1, Foreground);
    if (Pen == NULL)
        return;
    OldPen = (HPEN)SelectObject(Dc, Pen);
    OldBrush = (HBRUSH)SelectObject(Dc, GetStockObject(NULL_BRUSH));

    if (Button == DWM_CAPTION_BUTTON_CLOSE)
    {
        MoveToEx(Dc, CenterX - Radius, CenterY - Radius, NULL);
        LineTo(Dc, CenterX + Radius + 1, CenterY + Radius + 1);
        MoveToEx(Dc, CenterX + Radius, CenterY - Radius, NULL);
        LineTo(Dc, CenterX - Radius - 1, CenterY + Radius + 1);
    }
    else if (Button == DWM_CAPTION_BUTTON_MAXIMIZE)
    {
        if (State & DWM_CAPTION_STATE_RESTORE)
        {
            Rectangle(Dc, CenterX - Radius + 2, CenterY - Radius - 1,
                      CenterX + Radius + 2, CenterY + Radius - 1);
            Rectangle(Dc, CenterX - Radius - 1, CenterY - Radius + 2,
                      CenterX + Radius - 1, CenterY + Radius + 2);
        }
        else
        {
            Rectangle(Dc, CenterX - Radius, CenterY - Radius,
                      CenterX + Radius + 1, CenterY + Radius + 1);
        }
    }
    else if (Button == DWM_CAPTION_BUTTON_MINIMIZE)
    {
        MoveToEx(Dc, CenterX - Radius, CenterY, NULL);
        LineTo(Dc, CenterX + Radius + 1, CenterY);
    }

    SelectObject(Dc, OldBrush);
    SelectObject(Dc, OldPen);
    DeleteObject(Pen);
}

static void
DwmFrameFillSolidRect(HDC Dc, LONG Left, LONG Top, LONG Right, LONG Bottom, COLORREF Color)
{
    if (Right <= Left || Bottom <= Top)
        return;
    SetBkColor(Dc, Color);
    {
        RECT Rc = {Left, Top, Right, Bottom};
        ExtTextOutW(Dc, 0, 0, ETO_OPAQUE, &Rc, NULL, 0, NULL);
    }
}

static void
DwmFrameDrawClassicGlyph(HDC Dc, const RECT *Rect, ULONG Button, ULONG State,
                         LONG Offset, COLORREF Color)
{
    LONG W = Rect->right - Rect->left;
    LONG H = Rect->bottom - Rect->top;
    LONG Inner = min(W, H) - 4;
    LONG Unit = max(1L, Inner / 11);
    LONG Thick = max(1L, (Inner + 5) / 11);
    LONG Cx = (Rect->left + Rect->right) / 2 + Offset;
    LONG Cy = (Rect->top + Rect->bottom) / 2 + Offset;
    LONG Half = max(3L, (Inner * 3) / 10);

    if (Button == DWM_CAPTION_BUTTON_MINIMIZE)
    {
        LONG BarW = max(4L, Half * 2);
        LONG BarH = max(2L, Thick * 2);
        LONG Top = Rect->bottom - 3 - BarH - max(0L, Unit - 1) + Offset;
        DwmFrameFillSolidRect(Dc, Cx - BarW / 2, Top, Cx - BarW / 2 + BarW, Top + BarH, Color);
    }
    else if (Button == DWM_CAPTION_BUTTON_MAXIMIZE)
    {
        if (State & DWM_CAPTION_STATE_RESTORE)
        {
            LONG BoxW = max(5L, (Half * 3) / 2);
            LONG BoxH = max(5L, (Half * 3) / 2);
            LONG TopBar = max(2L, Thick * 2);
            LONG Shift = max(2L, BoxW / 3);
            LONG BackL = Cx - BoxW / 2 + Shift / 2;
            LONG BackT = Cy - BoxH / 2 - Shift / 2;
            LONG FrontL = BackL - Shift;
            LONG FrontT = BackT + Shift;

            /* Back box (top + right edges visible) */
            DwmFrameFillSolidRect(Dc, BackL, BackT, BackL + BoxW, BackT + TopBar, Color);
            DwmFrameFillSolidRect(Dc, BackL + BoxW - Thick, BackT, BackL + BoxW, BackT + BoxH, Color);
            DwmFrameFillSolidRect(Dc, BackL, BackT, BackL + Thick, FrontT, Color);
            DwmFrameFillSolidRect(Dc, FrontL + BoxW, BackT + BoxH - Thick, BackL + BoxW, BackT + BoxH, Color);

            /* Front box */
            DwmFrameFillSolidRect(Dc, FrontL, FrontT, FrontL + BoxW, FrontT + TopBar, Color);
            DwmFrameFillSolidRect(Dc, FrontL, FrontT + BoxH - Thick, FrontL + BoxW, FrontT + BoxH, Color);
            DwmFrameFillSolidRect(Dc, FrontL, FrontT, FrontL + Thick, FrontT + BoxH, Color);
            DwmFrameFillSolidRect(Dc, FrontL + BoxW - Thick, FrontT, FrontL + BoxW, FrontT + BoxH, Color);
        }
        else
        {
            LONG BoxW = max(6L, Half * 2);
            LONG BoxH = max(6L, Half * 2);
            LONG TopBar = max(2L, Thick * 2);
            LONG L = Cx - BoxW / 2;
            LONG T = Cy - BoxH / 2;

            DwmFrameFillSolidRect(Dc, L, T, L + BoxW, T + TopBar, Color);
            DwmFrameFillSolidRect(Dc, L, T + BoxH - Thick, L + BoxW, T + BoxH, Color);
            DwmFrameFillSolidRect(Dc, L, T, L + Thick, T + BoxH, Color);
            DwmFrameFillSolidRect(Dc, L + BoxW - Thick, T, L + BoxW, T + BoxH, Color);
        }
    }
    else if (Button == DWM_CAPTION_BUTTON_CLOSE)
    {
        LONG Span = max(3L, Half);
        LONG Stroke = max(2L, Thick + (Inner >= 18 ? 1 : 0));
        LONG i;

        for (i = -Span; i <= Span; ++i)
        {
            LONG X1 = Cx + i - Stroke / 2;
            LONG X2 = Cx - i - Stroke / 2;
            LONG Y = Cy + i;
            DwmFrameFillSolidRect(Dc, X1, Y, X1 + Stroke, Y + 1, Color);
            DwmFrameFillSolidRect(Dc, X2, Y, X2 + Stroke, Y + 1, Color);
        }
    }
}

static void
DwmFrameDrawClassicButton(HDC Dc, const RECT *Rect, ULONG Button, ULONG State)
{
    BOOL Disabled = (State & DWM_CAPTION_STATE_DISABLED(Button)) != 0;
    BOOL Pressed = !Disabled && (State & DWM_CAPTION_STATE_PRESSED(Button)) != 0;
    LONG L = Rect->left, T = Rect->top, R = Rect->right, B = Rect->bottom;
    COLORREF Face = GetSysColor(COLOR_3DFACE);
    COLORREF Hi = GetSysColor(COLOR_3DHILIGHT);
    COLORREF Light = GetSysColor(COLOR_3DLIGHT);
    COLORREF Shadow = GetSysColor(COLOR_3DSHADOW);
    COLORREF DkShadow = GetSysColor(COLOR_3DDKSHADOW);

    DwmFrameFillSolidRect(Dc, L, T, R, B, Face);
    if (R - L >= 4 && B - T >= 4)
    {
        COLORREF OuterTL = Pressed ? DkShadow : Hi;
        COLORREF OuterBR = Pressed ? Hi : DkShadow;
        COLORREF InnerTL = Pressed ? Shadow : Light;
        COLORREF InnerBR = Pressed ? Light : Shadow;

        /* Outer 1px bevel */
        DwmFrameFillSolidRect(Dc, L, T, R - 1, T + 1, OuterTL);
        DwmFrameFillSolidRect(Dc, L, T, L + 1, B - 1, OuterTL);
        DwmFrameFillSolidRect(Dc, L, B - 1, R, B, OuterBR);
        DwmFrameFillSolidRect(Dc, R - 1, T, R, B, OuterBR);

        /* Inner 1px bevel */
        DwmFrameFillSolidRect(Dc, L + 1, T + 1, R - 2, T + 2, InnerTL);
        DwmFrameFillSolidRect(Dc, L + 1, T + 1, L + 2, B - 2, InnerTL);
        DwmFrameFillSolidRect(Dc, L + 1, B - 2, R - 1, B - 1, InnerBR);
        DwmFrameFillSolidRect(Dc, R - 2, T + 1, R - 1, B - 1, InnerBR);
    }

    if (Disabled)
    {
        DwmFrameDrawClassicGlyph(Dc, Rect, Button, State, 1, Hi);
        DwmFrameDrawClassicGlyph(Dc, Rect, Button, State, 0, Shadow);
    }
    else
    {
        DwmFrameDrawClassicGlyph(Dc, Rect, Button, State, Pressed ? 1 : 0, GetSysColor(COLOR_BTNTEXT));
    }
}

static void
DwmFramePaintButtonPass(HDC Dc, const RECT *Rect, const DWM_FRAME_BUTTON *Entry)
{
    BOOL Active = (Entry->Flags & DWM_WINDOW_ACTIVE) != 0;
    BOOL Dark = (Entry->Flags & DWM_WINDOW_DARK) != 0;

    if (Entry->Flags & DWM_FRAME_BTN_CLASSIC)
    {
        DwmFrameDrawClassicButton(Dc, Rect, Entry->Button, Entry->State);
        return;
    }
    if (g_drawCaptionButton != NULL &&
        g_drawCaptionButton(Dc, Rect, Entry->Button, Entry->State, Active, Dark))
    {
        return;
    }
    DwmFrameDrawFallbackButton(Dc, Rect, Entry->Button, Entry->State, Active, Dark);
}

static BOOL
DwmFrameRenderButton(DWM_FRAME_BUTTON *Entry)
{
    BITMAPINFO Info;
    HBITMAP Bitmap, Previous;
    ULONG *Bits = NULL;
    ULONG *BlackCopy = NULL;
    RECT Rect;
    HDC Dc;
    ULONG Count, Index;

    DwmFrameLoadButtonDrawing();

    Count = Entry->Width * Entry->Height;
    BlackCopy = (ULONG *)HeapAlloc(GetProcessHeap(), 0, Count * sizeof(ULONG));
    if (BlackCopy == NULL)
        return FALSE;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = (LONG)Entry->Width;
    Info.bmiHeader.biHeight = -(LONG)Entry->Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Dc = CreateCompatibleDC(NULL);
    if (Dc == NULL)
    {
        HeapFree(GetProcessHeap(), 0, BlackCopy);
        return FALSE;
    }
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (Bitmap == NULL || Bits == NULL)
    {
        if (Bitmap != NULL)
            DeleteObject(Bitmap);
        DeleteDC(Dc);
        HeapFree(GetProcessHeap(), 0, BlackCopy);
        return FALSE;
    }

    Previous = (HBITMAP)SelectObject(Dc, Bitmap);
    SetRect(&Rect, 0, 0, (LONG)Entry->Width, (LONG)Entry->Height);

    ZeroMemory(Bits, Count * sizeof(ULONG));
    DwmFramePaintButtonPass(Dc, &Rect, Entry);
    GdiFlush();
    CopyMemory(BlackCopy, Bits, Count * sizeof(ULONG));

    for (Index = 0; Index < Count; ++Index)
        Bits[Index] = 0x00FFFFFFu;
    DwmFramePaintButtonPass(Dc, &Rect, Entry);
    GdiFlush();

    Entry->Pixels = (ULONG *)HeapAlloc(GetProcessHeap(), 0, Count * sizeof(ULONG));
    if (Entry->Pixels != NULL)
    {
        for (Index = 0; Index < Count; ++Index)
        {
            ULONG Black = BlackCopy[Index];
            ULONG White = Bits[Index];
            LONG Br = (LONG)((Black >> 16) & 0xFFu);
            LONG Bg = (LONG)((Black >> 8) & 0xFFu);
            LONG Bb = (LONG)(Black & 0xFFu);
            LONG Wr = (LONG)((White >> 16) & 0xFFu);
            LONG Wg = (LONG)((White >> 8) & 0xFFu);
            LONG Wb = (LONG)(White & 0xFFu);
            LONG Diff = ((Wr - Br) + (Wg - Bg) + (Wb - Bb) + 1) / 3;
            LONG Alpha = 255 - Diff;
            ULONG A, R, G, B;

            if (Alpha <= 0)
            {
                Entry->Pixels[Index] = 0;
                continue;
            }
            if (Alpha > 255)
                Alpha = 255;
            A = (ULONG)Alpha;
            R = (ULONG)max(0, min(Alpha, Br));
            G = (ULONG)max(0, min(Alpha, Bg));
            B = (ULONG)max(0, min(Alpha, Bb));
            Entry->Pixels[Index] = (A << 24) | (R << 16) | (G << 8) | B;
        }
    }

    SelectObject(Dc, Previous);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    HeapFree(GetProcessHeap(), 0, BlackCopy);
    return Entry->Pixels != NULL;
}

const ULONG *
DwmFrameButtonImage(const DWM_WIN *Window, ULONG Button)
{
    DWM_FRAME_BUTTON *Entry, *Oldest = &g_frameButtons[0];
    const RECTL *Rect;
    ULONG Width, Height, State, Flags, Generation, Index;

    if (Button >= DWM_CAPTION_BUTTONS)
        return NULL;
    Rect = &Window->CaptionButtons[Button];
    if (Rect->right <= Rect->left || Rect->bottom <= Rect->top)
        return NULL;
    Width = (ULONG)(Rect->right - Rect->left);
    Height = (ULONG)(Rect->bottom - Rect->top);
    if (Width > DWM_FRAME_BUTTON_MAX || Height > DWM_FRAME_BUTTON_MAX)
        return NULL;
    State = DwmFrameButtonState(Window, Button);
    Flags = (Window->LayerFlags & (DWM_WINDOW_ACTIVE | DWM_WINDOW_DARK)) |
            ((Window->ChromeFlags & DWM_CHROME_CLASSIC) ? DWM_FRAME_BTN_CLASSIC : 0u);
    Generation = DwmFrameButtonGeneration();

    for (Index = 0; Index < DWM_FRAME_BUTTON_CACHE; ++Index)
    {
        Entry = &g_frameButtons[Index];
        if (Entry->Pixels != NULL && Entry->Button == Button && Entry->State == State &&
            Entry->Width == Width && Entry->Height == Height && Entry->Flags == Flags &&
            Entry->Generation == Generation)
        {
            Entry->Stamp = ++g_frameButtonStamp;
            return Entry->Pixels;
        }
        if (Entry->Pixels == NULL || Entry->Stamp < Oldest->Stamp)
            Oldest = Entry;
    }

    if (Oldest->Pixels != NULL)
        HeapFree(GetProcessHeap(), 0, Oldest->Pixels);
    ZeroMemory(Oldest, sizeof(*Oldest));
    Oldest->Button = Button;
    Oldest->State = State;
    Oldest->Width = Width;
    Oldest->Height = Height;
    Oldest->Flags = Flags;
    Oldest->Generation = Generation;
    Oldest->Stamp = ++g_frameButtonStamp;
    if (!DwmFrameRenderButton(Oldest))
    {
        ZeroMemory(Oldest, sizeof(*Oldest));
        return NULL;
    }
    return Oldest->Pixels;
}

VOID
DwmFrameInterior(const DWM_WIN *Window, RECTL *Interior)
{
    LONG Right = Window->ClientX + Window->ClientWidth;
    LONG Bottom = Window->ClientY + Window->ClientHeight;

    Interior->left = min(Window->ClientX + (LONG)Window->BackdropNcExtendLeft, Right);
    Interior->top = min(Window->ClientY + (LONG)Window->BackdropNcExtend, Bottom);
    Interior->right = max(Right - (LONG)Window->BackdropNcExtendRight, Interior->left);
    Interior->bottom = max(Bottom - (LONG)Window->BackdropNcExtendBottom, Interior->top);
}

BOOL
DwmFrameFillColor(const DWM_WIN *Window, COLORREF *Color)
{
    if ((Window->BlurFlags & (DWM_BLUR_ENABLE | DWM_BLUR_BACKGROUND_EFFECT)) != 0 ||
        (Window->BackdropType >= DWM_BACKDROP_MAIN && Window->BackdropType <= DWM_BACKDROP_TABBED &&
         Window->BackdropRegion != 0))
    {
        return FALSE;
    }
    if ((Window->ChromeFlags & DWM_CHROME_OPAQUE_PAINT) == 0)
    {
        *Color = (Window->LayerFlags & DWM_WINDOW_DARK) == 0 ? RGB(255, 255, 255) :
                 (Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0 ? RGB(0, 0, 0) : RGB(43, 43, 43);
        return TRUE;
    }
    *Color = GetSysColor((Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0 ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION);
    return TRUE;
}

ULONG
DwmFrameButtonSignature(const DWM_WIN *Window)
{
    ULONG Hash = 2166136261u, Button;

    for (Button = 0; Button < DWM_CAPTION_BUTTONS; ++Button)
    {
        Hash = (Hash ^ (ULONG)Window->CaptionButtons[Button].left) * 16777619u;
        Hash = (Hash ^ (ULONG)Window->CaptionButtons[Button].top) * 16777619u;
        Hash = (Hash ^ (ULONG)Window->CaptionButtons[Button].right) * 16777619u;
        Hash = (Hash ^ (ULONG)Window->CaptionButtons[Button].bottom) * 16777619u;
    }
    Hash = (Hash ^ Window->CaptionState) * 16777619u;
    Hash = (Hash ^ (Window->LayerFlags & (DWM_WINDOW_ACTIVE | DWM_WINDOW_DARK))) * 16777619u;
    Hash = (Hash ^ (Window->ChromeFlags & DWM_CHROME_CLASSIC)) * 16777619u;
    return (Hash ^ DwmFrameButtonGeneration()) * 16777619u;
}

BOOL
DwmFrameButtonBounds(const DWM_WIN *Window, RECTL *Bounds)
{
    ULONG Button;

    SetRectEmpty((RECT *)Bounds);
    if (!(Window->CaptionState & DWM_CAPTION_STATE_VALID))
        return FALSE;
    for (Button = 0; Button < DWM_CAPTION_BUTTONS; ++Button)
    {
        if (Window->CaptionButtons[Button].right > Window->CaptionButtons[Button].left &&
            Window->CaptionButtons[Button].bottom > Window->CaptionButtons[Button].top)
            UnionRect((RECT *)Bounds, (RECT *)Bounds, (const RECT *)&Window->CaptionButtons[Button]);
    }
    return !IsRectEmpty((RECT *)Bounds);
}

ULONG *
DwmFrameButtonAtlas(const DWM_WIN *Window, RECTL *Bounds)
{
    ULONG Width, Height, Button, Index, Count;
    ULONG *Pixels;
    LONG Row;

    if (!DwmFrameButtonBounds(Window, Bounds))
        return NULL;
    Width = (ULONG)(Bounds->right - Bounds->left);
    Height = (ULONG)(Bounds->bottom - Bounds->top);
    if (Width > DWM_FRAME_BUTTON_MAX * DWM_CAPTION_BUTTONS || Height > DWM_FRAME_BUTTON_MAX)
        return NULL;

    Count = Width * Height;
    Pixels = (ULONG *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Count * sizeof(ULONG));
    if (Pixels == NULL)
        return NULL;
    for (Button = 0; Button < DWM_CAPTION_BUTTONS; ++Button)
    {
        const RECTL *Rect = &Window->CaptionButtons[Button];
        const ULONG *Image = DwmFrameButtonImage(Window, Button);
        ULONG ButtonWidth;

        if (Image == NULL)
            continue;
        ButtonWidth = (ULONG)(Rect->right - Rect->left);
        for (Row = Rect->top; Row < Rect->bottom; ++Row)
        {
            ULONG *Dest = Pixels + (SIZE_T)(Row - Bounds->top) * Width + (ULONG)(Rect->left - Bounds->left);
            const ULONG *Source = Image + (SIZE_T)(Row - Rect->top) * ButtonWidth;

            for (Index = 0; Index < ButtonWidth; ++Index)
                Dest[Index] = Source[Index];
        }
    }
    return Pixels;
}

static ULONG
DwmFrameRgb(COLORREF Color)
{
    return ((Color & 0xFFu) << 16) | (Color & 0xFF00u) | ((Color >> 16) & 0xFFu);
}

BOOL
DwmFrameOutlineColor(const DWM_WIN *Window, ULONG *Rgb)
{
    COLORREF Color;

    DwmFrameLoadButtonDrawing();
    if (g_frameOutline == NULL || !(Window->LayerFlags & DWM_WINDOW_NC_SHADOW) ||
        !g_frameOutline((Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0, &Color))
        return FALSE;
    *Rgb = DwmFrameRgb(Color);
    return TRUE;
}

static BOOL
DwmFrameInsideRounded(LONGLONG X, LONGLONG Y, LONGLONG Left, LONGLONG Top, LONGLONG Right, LONGLONG Bottom,
                      LONGLONG Radius)
{
    LONGLONG Cx, Cy;

    if (X < Left || X > Right || Y < Top || Y > Bottom)
        return FALSE;
    if (X < Left + Radius)
        Cx = Left + Radius;
    else if (X > Right - Radius)
        Cx = Right - Radius;
    else
        return TRUE;
    if (Y < Top + Radius)
        Cy = Top + Radius;
    else if (Y > Bottom - Radius)
        Cy = Bottom - Radius;
    else
        return TRUE;
    return (X - Cx) * (X - Cx) + (Y - Cy) * (Y - Cy) <= Radius * Radius;
}

ULONG
DwmFrameOutlineCoverage(LONG X, LONG Y, LONG Width, LONG Height, LONG Radius)
{
    LONGLONG W = (LONGLONG)Width * 8, H = (LONGLONG)Height * 8, R = (LONGLONG)Radius * 8;
    ULONG Hits = 0, I, J;

    if (X < -1 || Y < -1 || X > Width || Y > Height || Width <= 0 || Height <= 0)
        return 0;
    for (J = 0; J < 4; ++J)
    {
        for (I = 0; I < 4; ++I)
        {
            LONGLONG Sx = (LONGLONG)X * 8 + 2 * I + 1, Sy = (LONGLONG)Y * 8 + 2 * J + 1;

            if (DwmFrameInsideRounded(Sx, Sy, -8, -8, W + 8, H + 8, Radius ? R + 8 : 0) &&
                !DwmFrameInsideRounded(Sx, Sy, 0, 0, W, H, R))
                ++Hits;
        }
    }
    return (Hits * 255 + 8) / 16;
}

static VOID
DwmFrameBlendPixel(ULONG *Pixel, ULONG Rgb, ULONG Cover)
{
    ULONG Result = *Pixel & 0xFF000000u, Shift;

    for (Shift = 0; Shift < 24; Shift += 8)
    {
        ULONG Source = (Rgb >> Shift) & 0xFFu, Target = (*Pixel >> Shift) & 0xFFu;

        Result |= ((Source * Cover + Target * (255 - Cover) + 127) / 255) << Shift;
    }
    *Pixel = Result;
}

static ULONG
DwmFrameScaleCover(ULONG Cover, const DWM_WIN *Window)
{
    if ((Window->LayerFlags & DWM_LWA_ALPHA) && Cover != 0)
        Cover = (Cover * Window->Alpha + 127) / 255;
    return Cover;
}

VOID
DwmFrameOutlineSpans(const DWM_WIN *Window, LONG OriginX, LONG OriginY, DWM_FRAME_SPAN_PROC Proc, PVOID Context)
{
    LONG Left = Window->x - OriginX, Top = Window->y - OriginY;
    LONG Radius = (LONG)min(Window->CornerRadius, (ULONG)min(Window->cx / 2, Window->cy / 2));
    LONG Row, Column, RunStart;
    ULONG Cover, RunCover;

    if (Window->cx <= 0 || Window->cy <= 0)
        return;
    for (Row = -1; Row <= Window->cy; ++Row)
    {
        if (Row >= Radius && Row < Window->cy - Radius)
        {
            if (Row != Radius)
                continue;
            Cover = DwmFrameScaleCover(DwmFrameOutlineCoverage(-1, Row, Window->cx, Window->cy, Radius), Window);
            if (Cover != 0)
                Proc(Left - 1, Top + Radius, Left, Top + Window->cy - Radius, Cover, Context);
            Cover = DwmFrameScaleCover(DwmFrameOutlineCoverage(Window->cx, Row, Window->cx, Window->cy, Radius),
                                       Window);
            if (Cover != 0)
                Proc(Left + Window->cx, Top + Radius, Left + Window->cx + 1, Top + Window->cy - Radius, Cover, Context);
            continue;
        }
        RunStart = -1;
        RunCover = 0;
        for (Column = -1; Column <= Window->cx; ++Column)
        {
            if (Row >= 0 && Row < Window->cy && Column >= Radius && Column < Window->cx - Radius)
                Cover = 0;
            else
                Cover = DwmFrameScaleCover(DwmFrameOutlineCoverage(Column, Row, Window->cx, Window->cy, Radius),
                                           Window);
            if (Cover == RunCover)
                continue;
            if (RunCover != 0)
                Proc(Left + RunStart, Top + Row, Left + Column, Top + Row + 1, RunCover, Context);
            RunStart = Column;
            RunCover = Cover;
        }
        if (RunCover != 0)
            Proc(Left + RunStart, Top + Row, Left + Window->cx + 1, Top + Row + 1, RunCover, Context);
    }
}

typedef struct _DWM_FRAME_BLEND
{
    ULONG *Pixels;
    LONG Width;
    LONG Height;
    RECT Clip;
    ULONG Rgb;
} DWM_FRAME_BLEND;

static VOID
DwmFrameBlendSpan(LONG Left, LONG Top, LONG Right, LONG Bottom, ULONG Cover, PVOID Context)
{
    DWM_FRAME_BLEND *Blend = (DWM_FRAME_BLEND *)Context;
    LONG X0 = max(max(Left, Blend->Clip.left), 0), X1 = min(min(Right, Blend->Clip.right), Blend->Width);
    LONG Y0 = max(max(Top, Blend->Clip.top), 0), Y1 = min(min(Bottom, Blend->Clip.bottom), Blend->Height);
    LONG X, Y;

    for (Y = Y0; Y < Y1; ++Y)
    {
        for (X = X0; X < X1; ++X)
            DwmFrameBlendPixel(&Blend->Pixels[(SIZE_T)Y * Blend->Width + X], Blend->Rgb, Cover);
    }
}

VOID
DwmFrameBlendOutline(ULONG *Pixels, LONG Width, LONG Height, const RECT *Clip, LONG OriginX, LONG OriginY,
                     const DWM_WIN *Window, ULONG Rgb)
{
    DWM_FRAME_BLEND Blend;

    if (Pixels == NULL)
        return;
    Blend.Pixels = Pixels;
    Blend.Width = Width;
    Blend.Height = Height;
    Blend.Clip = *Clip;
    Blend.Rgb = Rgb;
    DwmFrameOutlineSpans(Window, OriginX, OriginY, DwmFrameBlendSpan, &Blend);
}
