/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test compositor caption button images across a theme selection change
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include <libernt/lnttheme.h>
#include "../../../../base/system/dwm/framebuttons.h"

#define FRAME_BUTTON_WIDTH 46
#define FRAME_BUTTON_HEIGHT 30
#define FRAME_BUTTON_PIXELS (FRAME_BUTTON_WIDTH * FRAME_BUTTON_HEIGHT)
#define FRAME_BUTTON_BACKGROUND 0x00F0F0F0u

typedef BOOL(WINAPI *PFN_DRAW_CAPTION_BUTTON)(HDC, const RECT *, UINT, ULONG, BOOL, BOOL);

static BOOL
DrawExpectedButton(ULONG *Pixels)
{
    PFN_DRAW_CAPTION_BUTTON pDraw =
        (PFN_DRAW_CAPTION_BUTTON)GetProcAddress(LoadLibraryW(L"uxtheme.dll"), "ThemeDwmDrawCaptionButton");
    RECT Rect = { 0, 0, FRAME_BUTTON_WIDTH, FRAME_BUTTON_HEIGHT };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER) } };
    ULONG *Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    HGDIOBJ Previous;
    BOOL Drawn = FALSE;

    Info.bmiHeader.biWidth = FRAME_BUTTON_WIDTH;
    Info.bmiHeader.biHeight = -FRAME_BUTTON_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (pDraw && Bitmap && Bits)
    {
        for (UINT i = 0; i < FRAME_BUTTON_PIXELS; i++)
            Bits[i] = FRAME_BUTTON_BACKGROUND;
        Previous = SelectObject(Dc, Bitmap);
        Drawn = pDraw(Dc, &Rect, DWM_CAPTION_BUTTON_CLOSE, 0, TRUE, FALSE);
        GdiFlush();
        for (UINT i = 0; i < FRAME_BUTTON_PIXELS; i++)
            Pixels[i] = Bits[i] & 0x00FFFFFFu;
        SelectObject(Dc, Previous);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Drawn;
}

static VOID
BlendButton(ULONG *Pixels, const ULONG *Image)
{
    for (UINT i = 0; i < FRAME_BUTTON_PIXELS; i++)
    {
        ULONG Under = 255 - (Image[i] >> 24);

        Pixels[i] = 0;
        for (UINT Shift = 0; Shift < 24; Shift += 8)
        {
            ULONG Channel = ((Image[i] >> Shift) & 0xFF) +
                            (((FRAME_BUTTON_BACKGROUND >> Shift) & 0xFF) * Under + 127) / 255;

            Pixels[i] |= min(Channel, 255) << Shift;
        }
    }
}

/* The image keeps one alpha for three channels, so a blended channel may round one step away */
static BOOL
SamePixel(ULONG First, ULONG Second)
{
    for (UINT Shift = 0; Shift < 24; Shift += 8)
    {
        if (abs((INT)((First >> Shift) & 0xFF) - (INT)((Second >> Shift) & 0xFF)) > 1)
            return FALSE;
    }
    return TRUE;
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

START_TEST(frame_buttons)
{
    static const PCWSTR Names[2] = { LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_WIDGETS };
    static ULONG Before[FRAME_BUTTON_PIXELS], Expected[FRAME_BUTTON_PIXELS], Blended[FRAME_BUTTON_PIXELS];
    WCHAR Saved[2][MAX_PATH];
    DWM_WIN Window;
    const ULONG *Image;
    ULONG Signature;
    BOOL Had[2];
    DWORD Size;
    HKEY Key;
    HMODULE Theme = LoadLibraryW(L"uxtheme.dll");
    BOOL (WINAPI *Active)(void) = Theme ? (void *)GetProcAddress(Theme, "IsThemeActive") : NULL;
    BOOL Classic = Active && !Active();

    if (Theme)
        FreeLibrary(Theme);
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
    Window.CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].right = FRAME_BUTTON_WIDTH;
    Window.CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].bottom = FRAME_BUTTON_HEIGHT;
    Window.CaptionState = DWM_CAPTION_STATE_VALID;
    Window.LayerFlags = DWM_WINDOW_ACTIVE;
    if (Classic)
        Window.ChromeFlags = DWM_CHROME_CLASSIC;

    Image = DwmFrameButtonImage(&Window, DWM_CAPTION_BUTTON_CLOSE);
    ok(Image != NULL, "No close button image before the change\n");
    if (Image)
        BlendButton(Before, Image);
    Signature = DwmFrameButtonSignature(&Window);

    RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETSTYLE, 0, REG_SZ, (const BYTE *)L"Breeze", sizeof(L"Breeze"));
    ThemeSelectionChanged();
    if (Classic)
    {
        CopyMemory(Expected, Before, sizeof(Expected));
        ok(Before[0] != Before[FRAME_BUTTON_PIXELS - 1], "Missing Classic bevel\n");
    }
    else
    {
        ok(DrawExpectedButton(Expected), "uxtheme drew no Breeze close button\n");
        ok(memcmp(Before, Expected, sizeof(Before)) != 0, "The Breeze close button looks like the default one\n");
    }

    Image = DwmFrameButtonImage(&Window, DWM_CAPTION_BUTTON_CLOSE);
    ok(Image != NULL, "No close button image after the change\n");
    if (Image)
    {
        ULONG Mismatch = 0;

        BlendButton(Blended, Image);
        for (UINT i = 0; i < FRAME_BUTTON_PIXELS; i++)
            Mismatch += !SamePixel(Blended[i], Expected[i]);
        ok(Mismatch == 0, "The compositor drew %lu unexpected close button pixels after Breeze was selected\n",
           Mismatch);
    }
    ok(DwmFrameButtonSignature(&Window) != Signature,
       "The caption button atlas signature did not change with the theme selection\n");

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
