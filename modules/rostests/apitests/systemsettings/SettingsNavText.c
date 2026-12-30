/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that dark navigation labels on light glass keep the stroke weight of anti-aliased text
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include "backdrop.h"

#define PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"

static DWORD
ChooseNavTextOption(PCWSTR Row, PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 128];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = (DWORD)-1;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization \"%s\" \"%s\"", Path, Row, Option);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

/* Coverage of each pixel between its row's glass and the ink */
static VOID
CountNavCoverage(const BYTE *Pixels, LONG Stride, LONG Width, LONG Height, BYTE Ink, PLONG Inked, PLONG Middle,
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

static VOID
MeasureSecondLabel(HWND Window, HWND Tree, PLONG Inked, PLONG Middle, PLONG Strong)
{
    BITMAPINFO Bits = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    COLORREF Ink = (COLORREF)SendMessageW(Tree, TVM_GETTEXTCOLOR, 0, 0);
    LONG ItemHeight = (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0);
    LONG Width, Height, LabelLeft, Dpi = GetDpiForWindow(Window);
    BYTE *Pixels = NULL;
    HWND Backdrop;
    HDC Screen, Memory;
    HBITMAP Bitmap;
    RECT Line;
    POINT Origin;

    *Inked = *Middle = *Strong = 0;
    ok(ItemHeight > 0, "The navigation rows have no height\n");
    ok(GetGValue(Ink) < 0x80, "The light mode draws the navigation labels in %06lx, not in dark ink\n", Ink);
    GetClientRect(Tree, &Line);
    Line.top = ItemHeight;
    Line.bottom = 2 * ItemHeight;
    Line.right -= MulDiv(8, Dpi, 96);
    LabelLeft = MulDiv(48, Dpi, 96);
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
        return;
    RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    if (WaitForFrames())
    {
        Screen = GetDC(NULL);
        Memory = CreateCompatibleDC(Screen);
        Bitmap = Width > LabelLeft && Height > 0 ?
                     CreateDIBSection(Memory, &Bits, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0) : NULL;
        if (Bitmap && Pixels)
        {
            HGDIOBJ Old = SelectObject(Memory, Bitmap);

            BitBlt(Memory, 0, 0, Width, Height, Screen, Origin.x, Origin.y, SRCCOPY);
            GdiFlush();
            CountNavCoverage(Pixels + LabelLeft * 4, Width, Width - LabelLeft, Height, GetGValue(Ink), Inked, Middle,
                             Strong);
            SelectObject(Memory, Old);
        }
        if (Bitmap)
            DeleteObject(Bitmap);
        DeleteDC(Memory);
        ReleaseDC(NULL, Screen);
    }
    DestroyWindow(Backdrop);
}

START_TEST(SettingsNavText)
{
    ANIMATIONINFO Saved = { sizeof(Saved) }, Still = { sizeof(Still), 0 };
    DWORD Light = 1, Size = sizeof(Light);
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WCHAR Path[MAX_PATH];
    LONG Inked, Middle, Strong;
    HWND Window, Tree;

    RegGetValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &Light, &Size);
    ok(ChooseNavTextOption(L"Theme", L"LiberNT") == 0, "The LiberNT theme could not be chosen\n");
    ok(ChooseNavTextOption(L"Theme mode", L"Light") == 0, "The light mode could not be chosen\n");
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        goto Restore;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    Tree = Window ? FindWindowExW(Window, NULL, L"SysTreeView32", NULL) : NULL;
    ok(Tree != NULL, "The Settings navigation list is missing\n");
    if (Tree)
    {
        MeasureSecondLabel(Window, Tree, &Inked, &Middle, &Strong);
        trace("Light mode navigation label: %ld inked, %ld near full ink, %ld half tones\n", Inked, Strong, Middle);
        ok(Inked > 0 && Strong * 100 / Inked <= 30,
           "In the light mode %ld of the second navigation label's %ld inked pixels are near full ink: anti-aliased "
           "dark text on light glass has about a fifth, its edges are boosted to solid ink\n", Strong, Inked);
        ok(Inked > 0 && Middle * 100 / Inked <= 60,
           "In the light mode %ld of the second navigation label's %ld inked pixels are half tones: anti-aliased dark "
           "text on light glass has about half, its strokes are washed out\n", Middle, Inked);
    }
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
Restore:
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
    if (!Light)
        ok(ChooseNavTextOption(L"Theme mode", L"Dark") == 0, "The dark mode could not be chosen back\n");
}
