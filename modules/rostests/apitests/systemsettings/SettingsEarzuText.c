/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Earzu draws the Settings navigation and search field with the weight and tones of its spec
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include "backdrop.h"

static DWORD
ChooseEarzuTextTheme(PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 128];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = (DWORD)-1;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization Theme \"%s\"", Path, Option);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

/* Coverage of each pixel between its row's background and the ink */
static VOID
CountLabelCoverage(const BYTE *Pixels, LONG Stride, LONG Width, LONG Height, BYTE Ink, PLONG Inked, PLONG Middle,
                   PLONG Strong)
{
    LONG x, y;

    *Inked = *Middle = *Strong = 0;
    for (y = 0; y < Height; y++)
    {
        const BYTE *Row = Pixels + (SIZE_T)y * Stride * 4;
        BYTE Back = 0;

        for (x = 0; x < Width; x++)
            Back = max(Back, Row[x * 4 + 1]);
        if (Back <= Ink + 32)
            continue;
        for (x = 0; x < Width; x++)
        {
            LONG Coverage = (Back - Row[x * 4 + 1]) * 255 / (Back - Ink);

            *Inked += Coverage >= 0x20;
            *Middle += Coverage >= 0x40 && Coverage < 0xC0;
            *Strong += Coverage >= 0xE0;
        }
    }
}

static BYTE
DarkestGreen(const BYTE *Pixels, LONG Width, LONG Left, LONG Right, LONG Height)
{
    BYTE Darkest = 255;
    LONG x, y;

    for (y = 0; y < Height; y++)
    {
        for (x = Left; x < Right; x++)
            Darkest = min(Darkest, Pixels[((SIZE_T)y * Width + x) * 4 + 1]);
    }
    return Darkest;
}

/* The search field is composed onto the glass: a darker hairline and a translucent fill, as the spec draws it */
static VOID
CheckSearchOnGlass(HWND Window, HWND Tree)
{
    HWND Search = FindWindowExW(Window, NULL, L"Edit", NULL);
    DWORD Thread = GetWindowThreadProcessId(Window, NULL);
    RECT Edit;
    LONG X, Top, Edge, Y, Dpi = GetDpiForWindow(Window);
    BYTE Glass, Inside, Ring = 255;
    HDC Screen;

    ok(Search != NULL, "The Settings search field is missing\n");
    if (!Search)
        return;
    if (AttachThreadInput(GetCurrentThreadId(), Thread, TRUE))
    {
        SetFocus(Tree);
        AttachThreadInput(GetCurrentThreadId(), Thread, FALSE);
    }
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    DwmFlush();
    GetWindowRect(Search, &Edit);
    X = Edit.right - MulDiv(4, Dpi, 96);
    Top = Edit.top - MulDiv(12, Dpi, 96);
    Edge = Top + 1;
    Screen = GetDC(NULL);
    for (Y = Top + 1; Y < Edit.top; Y++)
    {
        BYTE Line = GetGValue(GetPixel(Screen, X, Y));

        if (Line < Ring)
        {
            Ring = Line;
            Edge = Y;
        }
    }
    /* What lies behind the glass differs from line to line, so take both colours next to the hairline */
    Glass = GetGValue(GetPixel(Screen, X, Edge - 1));
    Inside = GetGValue(GetPixel(Screen, X, Edge + MulDiv(2, Dpi, 96)));
    ReleaseDC(NULL, Screen);
    ok(Glass < 250 && Ring < Glass,
       "Under Earzu the search field's edge reaches %u over glass %u: the spec's hairline darkens the glass\n", Ring,
       Glass);
    ok(Glass < 250 && (Inside - Glass) * 100 <= (255 - Glass) * 85,
       "Under Earzu the unfocused search field shows %u over glass %u: the spec's fill lets the glass through\n", Inside,
       Glass);
}

/* How much lighter than the glass beside it a pixel of the icon gets: anti-aliased edges never exceed the glass */
static LONG
IconHalo(const BYTE *Pixels, LONG Width, LONG Left, LONG Right, LONG Beside, LONG Height)
{
    LONG Worst = -255, x, y;

    for (y = 0; y < Height; y++)
    {
        const BYTE *Row = Pixels + (SIZE_T)y * Width * 4;

        for (x = Left; x < Right; x++)
            Worst = max(Worst, (LONG)Row[x * 4 + 1] - (LONG)Row[Beside * 4 + 1]);
    }
    return Worst;
}

START_TEST(SettingsEarzuText)
{
    ANIMATIONINFO Saved = { sizeof(Saved) }, Still = { sizeof(Still), 0 };
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HWND Window, Tree, Backdrop = NULL;
    UINT Dpi;

    ok(ChooseEarzuTextTheme(L"Earzu") == 0, "The Earzu theme could not be chosen\n");
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
        ChooseEarzuTextTheme(L"LiberNT");
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    Tree = Window ? FindWindowExW(Window, NULL, L"SysTreeView32", NULL) : NULL;
    ok(Tree != NULL, "The Settings navigation list is missing\n");
    if (Tree)
    {
        BITMAPINFO Bits = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
        LONG Width, Height, Inked = 0, Middle = 0, Strong = 0, LabelLeft, IconLeft, IconRight;
        BYTE IconDarkest = 0, LabelDarkest = 0;
        LONG Halo = 0;
        COLORREF Ink = (COLORREF)SendMessageW(Tree, TVM_GETTEXTCOLOR, 0, 0);
        LONG ItemHeight = (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0);
        BYTE *Pixels = NULL;
        HDC Screen, Memory;
        HBITMAP Bitmap;
        RECT Line;
        POINT Origin;

        Dpi = GetDpiForWindow(Window);
        GetClientRect(Tree, &Line);
        ok(ItemHeight > 0, "The navigation rows have no height\n");
        Line.top = ItemHeight;
        Line.bottom = 2 * ItemHeight;
        LabelLeft = MulDiv(48, Dpi, 96);
        IconLeft = MulDiv(8, Dpi, 96);
        IconRight = MulDiv(40, Dpi, 96);
        Line.right -= MulDiv(8, Dpi, 96);
        Origin.x = Line.left;
        Origin.y = Line.top;
        ClientToScreen(Tree, &Origin);
        Width = Line.right - Line.left;
        Height = Line.bottom - Line.top;
        Bits.bmiHeader.biWidth = Width;
        Bits.bmiHeader.biHeight = -Height;
        SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Backdrop = PlaceBackdrop(Window, MulDiv(100, Dpi, 96));
        if (!Backdrop)
            goto Done;
        RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        if (!WaitForFrames())
            goto Done;
        Screen = GetDC(NULL);
        Memory = CreateCompatibleDC(Screen);
        Bitmap = Width > 0 && Height > 0 ? CreateDIBSection(Memory, &Bits, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0) : NULL;
        if (Bitmap && Pixels)
        {
            HGDIOBJ Old = SelectObject(Memory, Bitmap);

            BitBlt(Memory, 0, 0, Width, Height, Screen, Origin.x, Origin.y, SRCCOPY);
            GdiFlush();
            CountLabelCoverage(Pixels + LabelLeft * 4, Width, Width - LabelLeft, Height, GetGValue(Ink), &Inked, &Middle,
                               &Strong);
            IconDarkest = DarkestGreen(Pixels, Width, IconLeft, IconRight, Height);
            LabelDarkest = DarkestGreen(Pixels, Width, LabelLeft, Width, Height);
            Halo = IconHalo(Pixels, Width, IconLeft, IconRight, MulDiv(42, Dpi, 96), Height);
            SelectObject(Memory, Old);
        }
        if (Bitmap)
            DeleteObject(Bitmap);
        DeleteDC(Memory);
        ReleaseDC(NULL, Screen);
        ok(Inked > 0 && Strong * 100 / Inked <= 30,
           "Under Earzu %ld of the second navigation label's %ld inked pixels are near full ink: the spec's label "
           "has about a fifth, its strokes are boosted heavier\n", Strong, Inked);
        ok(Inked > 0 && Middle * 100 / Inked <= 60,
           "Under Earzu %ld of the second navigation label's %ld inked pixels are half tones: the spec's label has "
           "about half, its strokes are washed out lighter\n", Middle, Inked);
        ok(IconDarkest >= LabelDarkest + 32,
           "Under Earzu the second navigation icon reaches %u where its label reaches %u: the spec draws the icons in "
           "the secondary text tone\n", IconDarkest, LabelDarkest);
        ok(Halo <= 8, "Under Earzu the second navigation icon has pixels %ld levels lighter than the glass beside it\n",
           Halo);
        CheckSearchOnGlass(Window, Tree);
    }
Done:
    if (Backdrop)
        DestroyWindow(Backdrop);
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
    ok(ChooseEarzuTextTheme(L"LiberNT") == 0, "The LiberNT theme could not be chosen back\n");
}
