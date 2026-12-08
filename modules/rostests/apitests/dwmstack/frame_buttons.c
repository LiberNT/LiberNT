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

typedef BOOL(WINAPI *PFN_DRAW_CAPTION_BUTTON)(HDC, const RECT *, UINT, ULONG, BOOL, BOOL);

static BOOL
DrawButtonPass(PFN_DRAW_CAPTION_BUTTON pDraw, ULONG Fill, ULONG *Pixels)
{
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
            Bits[i] = Fill;
        Previous = SelectObject(Dc, Bitmap);
        Drawn = pDraw(Dc, &Rect, DWM_CAPTION_BUTTON_CLOSE, 0, TRUE, FALSE);
        GdiFlush();
        CopyMemory(Pixels, Bits, FRAME_BUTTON_PIXELS * sizeof(ULONG));
        SelectObject(Dc, Previous);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Drawn;
}

static BOOL
DrawExpectedButton(ULONG *Pixels)
{
    static ULONG Black[FRAME_BUTTON_PIXELS], White[FRAME_BUTTON_PIXELS];
    PFN_DRAW_CAPTION_BUTTON pDraw =
        (PFN_DRAW_CAPTION_BUTTON)GetProcAddress(LoadLibraryW(L"uxtheme.dll"), "ThemeDwmDrawCaptionButton");

    if (!DrawButtonPass(pDraw, 0, Black) || !DrawButtonPass(pDraw, 0x00FFFFFFu, White))
        return FALSE;
    for (UINT i = 0; i < FRAME_BUTTON_PIXELS; i++)
    {
        LONG Br = (Black[i] >> 16) & 0xFF, Bg = (Black[i] >> 8) & 0xFF, Bb = Black[i] & 0xFF;
        LONG Wr = (White[i] >> 16) & 0xFF, Wg = (White[i] >> 8) & 0xFF, Wb = White[i] & 0xFF;
        LONG Alpha = 255 - ((Wr - Br) + (Wg - Bg) + (Wb - Bb) + 1) / 3;

        if (Alpha <= 0)
        {
            Pixels[i] = 0;
            continue;
        }
        Alpha = min(Alpha, 255);
        Pixels[i] = ((ULONG)Alpha << 24) | ((ULONG)max(0, min(Alpha, Br)) << 16) |
                    ((ULONG)max(0, min(Alpha, Bg)) << 8) | (ULONG)max(0, min(Alpha, Bb));
    }
    return TRUE;
}

START_TEST(frame_buttons)
{
    static const PCWSTR Names[2] = { LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_WIDGETS };
    static ULONG Before[FRAME_BUTTON_PIXELS], Expected[FRAME_BUTTON_PIXELS];
    WCHAR Saved[2][MAX_PATH];
    DWM_WIN Window;
    const ULONG *Image;
    ULONG Signature;
    BOOL Had[2];
    DWORD Size;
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

    ZeroMemory(&Window, sizeof(Window));
    Window.CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].right = FRAME_BUTTON_WIDTH;
    Window.CaptionButtons[DWM_CAPTION_BUTTON_CLOSE].bottom = FRAME_BUTTON_HEIGHT;
    Window.CaptionState = DWM_CAPTION_STATE_VALID;
    Window.LayerFlags = DWM_WINDOW_ACTIVE;

    Image = DwmFrameButtonImage(&Window, DWM_CAPTION_BUTTON_CLOSE);
    ok(Image != NULL, "No close button image before the change\n");
    if (Image)
        CopyMemory(Before, Image, sizeof(Before));
    Signature = DwmFrameButtonSignature(&Window);

    RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETSTYLE, 0, REG_SZ, (const BYTE *)L"Breeze", sizeof(L"Breeze"));
    ok(DrawExpectedButton(Expected), "uxtheme drew no Breeze close button\n");
    ok(memcmp(Before, Expected, sizeof(Before)) != 0, "The Breeze close button looks like the default one\n");

    Image = DwmFrameButtonImage(&Window, DWM_CAPTION_BUTTON_CLOSE);
    ok(Image != NULL, "No close button image after the change\n");
    if (Image)
    {
        ULONG Mismatch = 0;

        for (UINT i = 0; i < FRAME_BUTTON_PIXELS; i++)
            Mismatch += Image[i] != Expected[i];
        ok(Mismatch == 0, "The compositor kept %lu pixels of the old close button after Breeze was selected\n",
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
    RegCloseKey(Key);
}
