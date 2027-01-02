/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify the area DWM reports as moved shows the picture it had at its former place
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <libernt/dwmframe.h>
#include <hostcheck.h>
#include <string.h>
#include "base/system/dwm/gpupointer.h"
#include "base/system/dwm/gpumoves.h"

enum { Width = 400, Height = 300, OriginX = -100, OriginY = -50, WindowCount = 5 };

BOOL WINAPI SetRect(LPRECT Rect, INT Left, INT Top, INT Right, INT Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
    return TRUE;
}

BOOL WINAPI SetRectEmpty(LPRECT Rect)
{
    return SetRect(Rect, 0, 0, 0, 0);
}

BOOL WINAPI IsRectEmpty(const RECT *Rect)
{
    return Rect->left >= Rect->right || Rect->top >= Rect->bottom;
}

BOOL WINAPI EqualRect(const RECT *First, const RECT *Second)
{
    return memcmp(First, Second, sizeof(*First)) == 0;
}

BOOL WINAPI OffsetRect(LPRECT Rect, INT X, INT Y)
{
    return SetRect(Rect, Rect->left + X, Rect->top + Y, Rect->right + X, Rect->bottom + Y);
}

BOOL WINAPI IntersectRect(LPRECT Rect, const RECT *First, const RECT *Second)
{
    if (IsRectEmpty(First) || IsRectEmpty(Second) || First->left >= Second->right || Second->left >= First->right ||
        First->top >= Second->bottom || Second->top >= First->bottom)
    {
        SetRectEmpty(Rect);
        return FALSE;
    }
    return SetRect(Rect, max(First->left, Second->left), max(First->top, Second->top),
                   min(First->right, Second->right), min(First->bottom, Second->bottom));
}

static const RECT Canvas = {OriginX, OriginY, OriginX + Width, OriginY + Height};
static const RECT Shadow = {8, 4, 8, 12};
static DWM_PLACES Places;
static ULONG Before[Height][Width], After[Height][Width];
static ULONG Seed = 1;

static ULONG Random(ULONG Limit)
{
    Seed = Seed * 1103515245u + 12345u;
    return (Seed >> 16) % Limit;
}

static void Fill(ULONG Picture[Height][Width], const RECT *Area, const DWM_WIN *Window, ULONG Kind)
{
    LONG X, Y;

    for (Y = max(Area->top, Canvas.top); Y < min(Area->bottom, Canvas.bottom); ++Y)
        for (X = max(Area->left, Canvas.left); X < min(Area->right, Canvas.right); ++X)
            Picture[Y - OriginY][X - OriginX] = Window == NULL ? Kind :
                ((ULONG)Window->BaseUpdateId << 24) ^ (Window->SurfaceId << 20) ^ (Kind << 18) ^
                ((ULONG)(Y - Window->y + 32) << 9) ^ (ULONG)(X - Window->x + 32);
}

/* The frame area and the shadow take a value of their screen place: they do not move with the window */
static void Compose(ULONG Picture[Height][Width], const DWM_WIN *Windows, ULONG Count, const RECT *Pointer)
{
    LONG X, Y;
    ULONG Index;

    for (Y = 0; Y < Height; ++Y)
        for (X = 0; X < Width; ++X)
            Picture[Y][X] = 0x80000000u | (ULONG)(Y * Width + X);
    for (Index = 0; Index < Count; ++Index)
    {
        RECT Reach, Inner;

        DwmPlaceReach(&Windows[Index], &Shadow, &Reach);
        for (Y = max(Reach.top, Canvas.top); Y < min(Reach.bottom, Canvas.bottom); ++Y)
            for (X = max(Reach.left, Canvas.left); X < min(Reach.right, Canvas.right); ++X)
                Picture[Y - OriginY][X - OriginX] ^= 0x40000000u + (Windows[Index].SurfaceId << 20);
        if (DwmPlaceInner(&Windows[Index], &Inner))
        {
            OffsetRect(&Inner, Windows[Index].x, Windows[Index].y);
            Fill(Picture, &Inner, &Windows[Index], 1);
        }
    }
    if (!IsRectEmpty(Pointer))
        Fill(Picture, Pointer, NULL, 0x12345678);
}

static void MakeWindow(DWM_WIN *Window, ULONG Id, LONG X, LONG Y, LONG Cx, LONG Cy)
{
    memset(Window, 0, sizeof(*Window));
    Window->SurfaceId = Id;
    Window->Generation = 1;
    Window->x = X;
    Window->y = Y;
    Window->cx = Cx;
    Window->cy = Cy;
    Window->Alpha = 255;
    Window->BaseGeneration = 1;
    Window->BaseUpdateId = 1;
    Window->ClientX = 6;
    Window->ClientY = 24;
    Window->ClientWidth = Cx - 12;
    Window->ClientHeight = Cy - 30;
    Window->CornerRadius = 4;
    Window->LayerFlags = DWM_WINDOW_NC_SHADOW;
}

static BOOL Find(const DWM_WIN *Windows, ULONG Count, const DWM_POINTER *Pointer, DWM_MOVE *Move)
{
    LONG X, Y;
    ULONG Wrong = 0;
    BOOL Found = DwmFindMove(&Places, Windows, Count, &Shadow, &Canvas, Pointer, Move);

    Compose(After, Windows, Count, &Pointer->Rect);
    HOST_CHECK(Found == !IsRectEmpty(&Move->Rect));
    if (!Found)
        return FALSE;
    HOST_CHECK(Move->Rect.left >= Canvas.left && Move->Rect.right <= Canvas.right);
    HOST_CHECK(Move->Rect.top >= Canvas.top && Move->Rect.bottom <= Canvas.bottom);
    HOST_CHECK(Move->Rect.left - Move->Offset.x >= Canvas.left && Move->Rect.right - Move->Offset.x <= Canvas.right);
    HOST_CHECK(Move->Rect.top - Move->Offset.y >= Canvas.top && Move->Rect.bottom - Move->Offset.y <= Canvas.bottom);
    for (Y = Move->Rect.top; Y < Move->Rect.bottom; ++Y)
        for (X = Move->Rect.left; X < Move->Rect.right; ++X)
            if (After[Y - OriginY][X - OriginX] != Before[Y - Move->Offset.y - OriginY][X - Move->Offset.x - OriginX])
                ++Wrong;
    HOST_CHECK(Wrong == 0);
    return TRUE;
}

static void Record(const DWM_WIN *Windows, ULONG Count, const DWM_POINTER *Pointer)
{
    DwmRecordPlaces(&Places, Windows, Count, &Shadow, &Canvas);
    Compose(Before, Windows, Count, &Pointer->Drawn);
}

static void TestOneWindow(void)
{
    DWM_WIN Windows[2];
    DWM_POINTER Pointer = {0};
    DWM_MOVE Move;
    RECT Expected;

    MakeWindow(&Windows[0], 1, 0, 0, 200, 150);
    Places.Valid = FALSE;
    HOST_CHECK(!Find(Windows, 1, &Pointer, &Move));
    Record(Windows, 1, &Pointer);
    HOST_CHECK(!Find(Windows, 1, &Pointer, &Move));
    Windows[0].x += 30;
    Windows[0].y -= 10;
    HOST_CHECK(Find(Windows, 1, &Pointer, &Move));
    SetRect(&Expected, 36, 14, 224, 134);
    HOST_CHECK(EqualRect(&Move.Rect, &Expected));
    HOST_CHECK(Move.Offset.x == 30 && Move.Offset.y == -10);

    Windows[0].BaseUpdateId++;
    HOST_CHECK(!Find(Windows, 1, &Pointer, &Move));
    Windows[0].BaseUpdateId--;
    Windows[0].Generation++;
    HOST_CHECK(!Find(Windows, 1, &Pointer, &Move));
    Windows[0].Generation--;
    Windows[0].cx++;
    HOST_CHECK(!Find(Windows, 1, &Pointer, &Move));
    Windows[0].cx--;
    Windows[0].LayerFlags |= DWM_LWA_ALPHA;
    HOST_CHECK(Find(Windows, 1, &Pointer, &Move));
    Windows[0].Alpha = 254;
    HOST_CHECK(!Find(Windows, 1, &Pointer, &Move));
    Windows[0].Alpha = 255;
    Windows[0].LayerFlags |= DWM_WINDOW_SHAPED;
    HOST_CHECK(!Find(Windows, 1, &Pointer, &Move));
    Windows[0].LayerFlags &= ~DWM_WINDOW_SHAPED;

    Places.Width++;
    HOST_CHECK(!Find(Windows, 1, &Pointer, &Move));
    Places.Width--;
    Places.OriginX++;
    HOST_CHECK(!Find(Windows, 1, &Pointer, &Move));
    Places.OriginX--;

    MakeWindow(&Windows[1], 2, 20, -20, 220, 200);
    HOST_CHECK(!Find(Windows, 2, &Pointer, &Move));
    HOST_CHECK(Find(Windows, 1, &Pointer, &Move));
}

static void TestManyFrames(void)
{
    DWM_WIN Windows[WindowCount];
    DWM_POINTER Pointer = {0};
    DWM_MOVE Move;
    ULONG Round, Index, Found = 0;

    for (Round = 0; Round < 400; ++Round)
    {
        for (Index = 0; Index < WindowCount; ++Index)
        {
            MakeWindow(&Windows[Index], Index + 1, OriginX - 20 + (LONG)Random(Width), OriginY - 20 + (LONG)Random(Height),
                       60 + (LONG)Random(240), 60 + (LONG)Random(200));
            if (Random(5) == 0)
                Windows[Index].LayerFlags |= DWM_WINDOW_SHAPED;
        }
        SetRectEmpty(&Pointer.Drawn);
        if (Random(2))
        {
            LONG X = OriginX + (LONG)Random(Width), Y = OriginY + (LONG)Random(Height);
            SetRect(&Pointer.Drawn, X, Y, X + 12, Y + 19);
        }
        Record(Windows, WindowCount, &Pointer);
        SetRectEmpty(&Pointer.Rect);
        if (Random(2))
        {
            LONG X = OriginX + (LONG)Random(Width), Y = OriginY + (LONG)Random(Height);
            SetRect(&Pointer.Rect, X, Y, X + 12, Y + 19);
        }
        for (Index = 0; Index < WindowCount; ++Index)
        {
            if (Random(2))
            {
                Windows[Index].x += (LONG)Random(41) - 20;
                Windows[Index].y += (LONG)Random(41) - 20;
            }
            if (Random(4) == 0)
                Windows[Index].BaseUpdateId++;
        }
        if (Random(3) == 0)
        {
            DWM_WIN Raised = Windows[0];
            memmove(&Windows[0], &Windows[1], (WindowCount - 1) * sizeof(Windows[0]));
            Windows[WindowCount - 1] = Raised;
        }
        Found += Find(Windows, WindowCount, &Pointer, &Move);
    }
    HOST_CHECK(Found > 100);
}

int main(void)
{
    TestOneWindow();
    TestManyFrames();
    HOST_CHECK_DONE();
}
