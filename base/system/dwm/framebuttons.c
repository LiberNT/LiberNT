/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Caption buttons drawn in extended window frames
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/dwmframe.h>

#include "framebuttons.h"

#define DWM_FRAME_BUTTON_CACHE 24
#define DWM_FRAME_BUTTON_MAX   256

typedef BOOL (WINAPI *PFN_DRAW_CAPTION_BUTTON)(HDC, const RECT *, UINT, ULONG, BOOL, BOOL);
typedef ULONG (WINAPI *PFN_CAPTION_BUTTON_GENERATION)(VOID);
typedef BOOL (WINAPI *PFN_FRAME_OUTLINE)(BOOL, COLORREF *);

typedef struct _DWM_FRAME_BUTTON
{
    ULONG Button;
    ULONG State;
    ULONG Width;
    ULONG Height;
    ULONG Background;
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
}

static ULONG
DwmFrameButtonGeneration(VOID)
{
    DwmFrameLoadButtonDrawing();
    return g_captionButtonGeneration != NULL ? g_captionButtonGeneration() : 0;
}

static ULONG
DwmFrameRgb(COLORREF Color)
{
    return ((Color & 0xFFu) << 16) | (Color & 0xFF00u) | ((Color >> 16) & 0xFFu);
}

ULONG
DwmFrameKey(const DWM_WIN *Window)
{
    BOOL Active = (Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0;

    if (Window->BackdropType >= DWM_BACKDROP_MAIN &&
        Window->BackdropType <= DWM_BACKDROP_TABBED &&
        Window->BackdropRegion != 0)
        return DwmFrameRgb((Active && !Window->ContentBackdrop) || Window->BackdropGlass != 0 ?
                           Window->BackdropColor : Window->BackdropColorization);
    return DwmFrameRgb(GetSysColor(Active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION));
}

static ULONG
DwmFrameButtonState(const DWM_WIN *Window, ULONG Button)
{
    return Window->CaptionState &
           (DWM_CAPTION_STATE_HOT(Button) | DWM_CAPTION_STATE_PRESSED(Button) |
            DWM_CAPTION_STATE_DISABLED(Button) | DWM_CAPTION_STATE_RESTORE |
            DWM_CAPTION_STATE_TOOLWINDOW);
}

static BOOL
DwmFrameRenderButton(DWM_FRAME_BUTTON *Entry)
{
    BITMAPINFO Info;
    HBITMAP Bitmap, Previous;
    ULONG *Bits = NULL;
    RECT Rect;
    HDC Dc;
    ULONG Count, Index;
    BOOL Drawn;

    DwmFrameLoadButtonDrawing();
    if (g_drawCaptionButton == NULL)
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
        return FALSE;
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (Bitmap == NULL || Bits == NULL)
    {
        if (Bitmap != NULL)
            DeleteObject(Bitmap);
        DeleteDC(Dc);
        return FALSE;
    }

    Count = Entry->Width * Entry->Height;
    for (Index = 0; Index < Count; ++Index)
        Bits[Index] = Entry->Background;
    Previous = SelectObject(Dc, Bitmap);
    SetRect(&Rect, 0, 0, (LONG)Entry->Width, (LONG)Entry->Height);
    Drawn = g_drawCaptionButton(Dc, &Rect, Entry->Button, Entry->State,
                                (Entry->Flags & DWM_WINDOW_ACTIVE) != 0,
                                (Entry->Flags & DWM_WINDOW_DARK) != 0);
    GdiFlush();
    if (Drawn)
    {
        Entry->Pixels = HeapAlloc(GetProcessHeap(), 0, Count * sizeof(ULONG));
        if (Entry->Pixels != NULL)
        {
            for (Index = 0; Index < Count; ++Index)
                Entry->Pixels[Index] = Bits[Index] & 0x00FFFFFFu;
        }
    }
    SelectObject(Dc, Previous);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Entry->Pixels != NULL;
}

const ULONG *
DwmFrameButtonImage(const DWM_WIN *Window, ULONG Button, ULONG Background)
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
    Flags = Window->LayerFlags & (DWM_WINDOW_ACTIVE | DWM_WINDOW_DARK);
    Generation = DwmFrameButtonGeneration();

    for (Index = 0; Index < DWM_FRAME_BUTTON_CACHE; ++Index)
    {
        Entry = &g_frameButtons[Index];
        if (Entry->Pixels != NULL && Entry->Button == Button && Entry->State == State &&
            Entry->Width == Width && Entry->Height == Height &&
            Entry->Background == Background && Entry->Flags == Flags && Entry->Generation == Generation)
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
    Oldest->Background = Background;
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

ULONG
DwmFrameButtonSignature(const DWM_WIN *Window, ULONG Background)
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
    Hash = (Hash ^ DwmFrameButtonGeneration()) * 16777619u;
    return (Hash ^ Background) * 16777619u;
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
DwmFrameButtonAtlas(const DWM_WIN *Window, ULONG Background, RECTL *Bounds)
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
    Pixels = HeapAlloc(GetProcessHeap(), 0, Count * sizeof(ULONG));
    if (Pixels == NULL)
        return NULL;
    for (Index = 0; Index < Count; ++Index)
        Pixels[Index] = Background | 0xFF000000u;
    for (Button = 0; Button < DWM_CAPTION_BUTTONS; ++Button)
    {
        const RECTL *Rect = &Window->CaptionButtons[Button];
        const ULONG *Image = DwmFrameButtonImage(Window, Button, Background);
        ULONG ButtonWidth;

        if (Image == NULL)
            continue;
        ButtonWidth = (ULONG)(Rect->right - Rect->left);
        for (Row = Rect->top; Row < Rect->bottom; ++Row)
        {
            ULONG *Dest = Pixels + (SIZE_T)(Row - Bounds->top) * Width + (ULONG)(Rect->left - Bounds->left);
            const ULONG *Source = Image + (SIZE_T)(Row - Rect->top) * ButtonWidth;

            for (Index = 0; Index < ButtonWidth; ++Index)
                Dest[Index] = Source[Index] | 0xFF000000u;
        }
    }
    return Pixels;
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
