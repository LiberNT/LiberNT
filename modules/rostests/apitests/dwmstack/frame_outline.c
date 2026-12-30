/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the window outline the compositor draws around themed frames
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include <libernt/lnttheme.h>
#include "../../../../base/system/dwm/framebuttons.h"

#define OUTLINE_SCREEN_WIDTH 64
#define OUTLINE_SCREEN_HEIGHT 48
#define OUTLINE_BACKGROUND 0xFF102030u
#define OUTLINE_COLOR 0x00C08040u

static VOID
TestCoverage(VOID)
{
    const LONG Width = 30, Height = 20;
    ULONG Corner = 0;

    ok(DwmFrameOutlineCoverage(15, -1, Width, Height, 0) == 255, "The top edge is not fully covered\n");
    ok(DwmFrameOutlineCoverage(-1, 10, Width, Height, 0) == 255, "The left edge is not fully covered\n");
    ok(DwmFrameOutlineCoverage(Width, 10, Width, Height, 0) == 255, "The right edge is not fully covered\n");
    ok(DwmFrameOutlineCoverage(15, Height, Width, Height, 0) == 255, "The bottom edge is not fully covered\n");
    ok(DwmFrameOutlineCoverage(-1, -1, Width, Height, 0) == 255, "A square corner is not covered\n");
    ok(DwmFrameOutlineCoverage(15, 0, Width, Height, 0) == 0, "The outline covers the window\n");
    ok(DwmFrameOutlineCoverage(15, -2, Width, Height, 0) == 0, "The outline is wider than one pixel\n");
    ok(DwmFrameOutlineCoverage(15, -1, Width, Height, 8) == 255, "The top edge of a rounded window is not covered\n");
    ok(DwmFrameOutlineCoverage(-1, -1, Width, Height, 8) == 0, "A rounded corner covers its outer corner pixel\n");
    for (LONG Y = -1; Y <= 7; Y++)
    {
        for (LONG X = -1; X <= 7; X++)
        {
            ULONG Cover = DwmFrameOutlineCoverage(X, Y, Width, Height, 8);

            Corner += Cover;
            ok(Cover == DwmFrameOutlineCoverage(Width - 1 - X, Y, Width, Height, 8) &&
                   Cover == DwmFrameOutlineCoverage(X, Height - 1 - Y, Width, Height, 8),
               "The corners of the outline are not symmetric at %ld,%ld\n", X, Y);
        }
    }
    ok(Corner > 255 * 12 && Corner < 255 * 15, "A rounded corner covers %lu instead of a quarter ring of 13.4 pixels\n",
       Corner / 255);
}

static VOID
TestBlend(VOID)
{
    static ULONG Screen[OUTLINE_SCREEN_WIDTH * OUTLINE_SCREEN_HEIGHT];
    RECT Clip = { 0, 0, OUTLINE_SCREEN_WIDTH, OUTLINE_SCREEN_HEIGHT };
    DWM_WIN Window;
    ULONG Changed = 0, Wrong = 0;

    for (UINT i = 0; i < ARRAYSIZE(Screen); i++)
        Screen[i] = OUTLINE_BACKGROUND;
    ZeroMemory(&Window, sizeof(Window));
    Window.x = 110;
    Window.y = 108;
    Window.cx = 30;
    Window.cy = 20;
    DwmFrameBlendOutline(Screen, OUTLINE_SCREEN_WIDTH, OUTLINE_SCREEN_HEIGHT, &Clip, 100, 100, &Window, OUTLINE_COLOR);
    for (LONG Y = 0; Y < OUTLINE_SCREEN_HEIGHT; Y++)
    {
        for (LONG X = 0; X < OUTLINE_SCREEN_WIDTH; X++)
        {
            BOOL Ring = (X >= 9 && X <= 40 && (Y == 7 || Y == 28)) || (Y >= 7 && Y <= 28 && (X == 9 || X == 40));
            ULONG Pixel = Screen[Y * OUTLINE_SCREEN_WIDTH + X];

            Changed += Pixel != OUTLINE_BACKGROUND;
            Wrong += Ring ? Pixel != (0xFF000000u | OUTLINE_COLOR) : Pixel != OUTLINE_BACKGROUND;
        }
    }
    ok(Changed == 2 * 32 + 2 * 20, "The outline changed %lu pixels instead of the 104 around the window\n", Changed);
    ok(Wrong == 0, "%lu pixels differ from a one pixel outline around the window\n", Wrong);

    for (UINT i = 0; i < ARRAYSIZE(Screen); i++)
        Screen[i] = OUTLINE_BACKGROUND;
    SetRect(&Clip, 0, 0, 20, OUTLINE_SCREEN_HEIGHT);
    DwmFrameBlendOutline(Screen, OUTLINE_SCREEN_WIDTH, OUTLINE_SCREEN_HEIGHT, &Clip, 100, 100, &Window, OUTLINE_COLOR);
    Changed = 0;
    for (LONG Y = 0; Y < OUTLINE_SCREEN_HEIGHT; Y++)
    {
        for (LONG X = 20; X < OUTLINE_SCREEN_WIDTH; X++)
            Changed += Screen[Y * OUTLINE_SCREEN_WIDTH + X] != OUTLINE_BACKGROUND;
    }
    ok(Changed == 0, "The outline drew %lu pixels outside the damage clip\n", Changed);
}

static VOID
ThemeSelectionChanged(VOID)
{
    HWND Window = CreateWindowExW(0, L"STATIC", L"Theme change", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                                  GetModuleHandleW(NULL), NULL);

    if (Window)
    {
        SendMessageW(Window, WM_THEMECHANGED, 0, 0);
        DestroyWindow(Window);
    }
}

static VOID
TestColor(VOID)
{
    static const PCWSTR Names[2] = { LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_WIDGETS };
    WCHAR Saved[2][MAX_PATH];
    DWM_WIN Window;
    BOOL Had[2];
    DWORD Size;
    ULONG Rgb;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) !=
        ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    for (UINT i = 0; i < 2; i++)
    {
        Size = sizeof(Saved[i]);
        Had[i] = RegQueryValueExW(Key, Names[i], NULL, NULL, (LPBYTE)Saved[i], &Size) == ERROR_SUCCESS;
        RegDeleteValueW(Key, Names[i]);
    }
    ThemeSelectionChanged();
    ZeroMemory(&Window, sizeof(Window));
    Window.cx = 30;
    Window.cy = 20;
    Window.LayerFlags = DWM_WINDOW_NC_SHADOW | DWM_WINDOW_ACTIVE;
    ok(!DwmFrameOutlineColor(&Window, &Rgb), "The default theme has a window outline\n");
    RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETSTYLE, 0, REG_SZ, (const BYTE *)L"Breeze", sizeof(L"Breeze"));
    ThemeSelectionChanged();
    ok(DwmFrameOutlineColor(&Window, &Rgb), "Breeze windows have no outline\n");
    Window.LayerFlags = DWM_WINDOW_ACTIVE;
    ok(!DwmFrameOutlineColor(&Window, &Rgb), "A window without a frame has an outline\n");
    for (UINT i = 0; i < 2; i++)
    {
        if (Had[i])
            RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Saved[i], (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
        else
            RegDeleteValueW(Key, Names[i]);
    }
    ThemeSelectionChanged();
    RegCloseKey(Key);
}

#define SPAN_LIMIT 4096

typedef struct _SPAN_GRID
{
    LONG Left, Top, Width, Height;
    ULONG Cover[96 * 96];
    ULONG Hits[96 * 96];
    ULONG Count;
    BOOL Straight[4];
    LONG Cx, Cy, Radius;
} SPAN_GRID;

static VOID
CollectSpan(LONG Left, LONG Top, LONG Right, LONG Bottom, ULONG Cover, PVOID Context)
{
    SPAN_GRID *Grid = (SPAN_GRID *)Context;

    Grid->Count++;
    if (Left == Grid->Left - 1 && Right == Grid->Left && Top == Grid->Top + Grid->Radius &&
        Bottom == Grid->Top + Grid->Cy - Grid->Radius)
        Grid->Straight[0] = TRUE;
    if (Left == Grid->Left + Grid->Cx && Right == Grid->Left + Grid->Cx + 1 && Top == Grid->Top + Grid->Radius &&
        Bottom == Grid->Top + Grid->Cy - Grid->Radius)
        Grid->Straight[1] = TRUE;
    if (Top == Grid->Top - 1 && Bottom == Grid->Top && Left <= Grid->Left + Grid->Radius &&
        Right >= Grid->Left + Grid->Cx - Grid->Radius)
        Grid->Straight[2] = TRUE;
    if (Top == Grid->Top + Grid->Cy && Bottom == Grid->Top + Grid->Cy + 1 && Left <= Grid->Left + Grid->Radius &&
        Right >= Grid->Left + Grid->Cx - Grid->Radius)
        Grid->Straight[3] = TRUE;
    for (LONG Y = Top; Y < Bottom; Y++)
    {
        for (LONG X = Left; X < Right; X++)
        {
            if (X < 0 || Y < 0 || X >= Grid->Width || Y >= Grid->Height)
                continue;
            Grid->Cover[Y * Grid->Width + X] = Cover;
            Grid->Hits[Y * Grid->Width + X]++;
        }
    }
}

static VOID
TestSpans(LONG Cx, LONG Cy, ULONG Radius, ULONG Alpha)
{
    static SPAN_GRID Grid;
    DWM_WIN Window;
    LONG Clamped = (LONG)min(Radius, (ULONG)min(Cx / 2, Cy / 2));
    ULONG Mismatch = 0, Twice = 0;

    ZeroMemory(&Grid, sizeof(Grid));
    ZeroMemory(&Window, sizeof(Window));
    Grid.Width = Grid.Height = 96;
    Grid.Left = 20;
    Grid.Top = 10;
    Grid.Cx = Cx;
    Grid.Cy = Cy;
    Grid.Radius = Clamped;
    Window.x = 120;
    Window.y = 110;
    Window.cx = Cx;
    Window.cy = Cy;
    Window.CornerRadius = Radius;
    if (Alpha != 255)
    {
        Window.LayerFlags = DWM_LWA_ALPHA;
        Window.Alpha = (BYTE)Alpha;
    }
    DwmFrameOutlineSpans(&Window, 100, 100, CollectSpan, &Grid);
    for (LONG Y = -1; Y <= Cy; Y++)
    {
        for (LONG X = -1; X <= Cx; X++)
        {
            ULONG Expected = DwmFrameOutlineCoverage(X, Y, Cx, Cy, Clamped);
            SIZE_T Index = (SIZE_T)(Grid.Top + Y) * Grid.Width + Grid.Left + X;

            if (Expected != 0 && Alpha != 255)
                Expected = (Expected * Alpha + 127) / 255;
            Mismatch += Grid.Cover[Index] != Expected;
            Twice += Grid.Hits[Index] > 1;
        }
    }
    ok(Mismatch == 0, "%ldx%ld radius %lu alpha %lu: %lu outline pixels differ from the per-pixel coverage\n", Cx, Cy,
       Radius, Alpha, Mismatch);
    ok(Twice == 0, "%ldx%ld radius %lu: %lu outline pixels are drawn more than once\n", Cx, Cy, Radius, Twice);
    ok((Cy <= 2 * Clamped || (Grid.Straight[0] && Grid.Straight[1])) &&
           (Cx <= 2 * Clamped || (Grid.Straight[2] && Grid.Straight[3])),
       "%ldx%ld radius %lu: a straight edge is not one span (%d %d %d %d)\n", Cx, Cy, Radius, Grid.Straight[0],
       Grid.Straight[1], Grid.Straight[2], Grid.Straight[3]);
    ok(Grid.Count <= 4 + 4 * (ULONG)(Clamped + 1) * 3, "%ldx%ld radius %lu: the outline takes %lu spans\n", Cx, Cy,
       Radius, Grid.Count);
}

START_TEST(frame_outline)
{
    TestSpans(60, 40, 0, 255);
    TestSpans(60, 40, 8, 255);
    TestSpans(60, 40, 12, 128);
    TestSpans(10, 10, 8, 255);
    TestCoverage();
    TestBlend();
    TestColor();
}
