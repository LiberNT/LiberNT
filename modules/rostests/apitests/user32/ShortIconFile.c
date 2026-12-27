/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Icon and cursor files whose directory or image is not whole
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>

#pragma pack(push, 1)
typedef struct
{
    WORD Reserved, Type, Count;
    BYTE Width, Height, Colors, Zero;
    WORD HotSpotX, HotSpotY;
    DWORD Size, Offset;
    BITMAPINFOHEADER Header;
    DWORD Pixels[16 * 16];
    BYTE Mask[16 * 4];
} ICON_FILE;
#pragma pack(pop)

static WCHAR Path[MAX_PATH];

static COLORREF
Draw(HICON Icon)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 16, 16, 1, 32, BI_RGB } };
    HDC Context = CreateCompatibleDC(NULL);
    COLORREF Color = CLR_INVALID;
    HBITMAP Bitmap;
    PVOID Bits;

    Bitmap = CreateDIBSection(Context, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    if (Bitmap)
    {
        HGDIOBJ Old = SelectObject(Context, Bitmap);

        FillMemory(Bits, 16 * 16 * 4, 0x11);
        DrawIconEx(Context, 0, 0, Icon, 16, 16, 0, NULL, DI_NORMAL);
        Color = GetPixel(Context, 8, 15);
        SelectObject(Context, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Context);
    return Color;
}

static void
Check(PCSTR Name, WORD Type, WORD Bits, DWORD FileSize, DWORD Offset, DWORD ImageSize, LONG Width, BOOL Loads, COLORREF Expected)
{
    ICON_FILE File;
    HANDLE Handle, Image;
    HICON Icon = NULL;
    DWORD Written;
    UINT Count, i;

    ZeroMemory(&File, sizeof(File));
    File.Type = Type;
    File.Count = 1;
    File.Width = File.Height = 16;
    File.HotSpotX = Type == 1 ? 1 : 3;
    File.HotSpotY = Type == 1 ? 32 : 5;
    File.Size = ImageSize;
    File.Offset = Offset;
    File.Header.biSize = sizeof(File.Header);
    File.Header.biWidth = Width;
    File.Header.biHeight = 32;
    File.Header.biPlanes = 1;
    File.Header.biBitCount = Bits;
    for (i = 0; i < _countof(File.Pixels); i++)
        File.Pixels[i] = Bits == 32 ? 0x00404040 : 0x40404040;
    FillMemory((PBYTE)File.Pixels + 16 * 16 * Bits / 8, 16 * 4, 0xff);

    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s: CreateFileW failed: %lu\n", Name, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    WriteFile(Handle, &File, FileSize, &Written, NULL);
    CloseHandle(Handle);

    Image = LoadImageW(NULL, Path, Type == 1 ? IMAGE_ICON : IMAGE_CURSOR, 16, 16, LR_LOADFROMFILE);
    ok(!Image == !Loads, "%s %s, %u bits: LoadImageW returned %p\n", Type == 1 ? "icon" : "cursor", Name, Bits, Image);
    if (Image)
    {
        COLORREF Color = Draw(Image);

        ok(Color == Expected, "%s %s, %u bits: drawn as %06lx instead of %06lx\n", Type == 1 ? "icon" : "cursor", Name, Bits, Color, Expected);
        Type == 1 ? DestroyIcon(Image) : DestroyCursor(Image);
    }

    Count = PrivateExtractIconsW(Path, 0, 16, 16, &Icon, NULL, 1, 0);
    ok(!Icon == !Loads, "%s %s, %u bits: PrivateExtractIconsW returned %u and %p\n", Type == 1 ? "icon" : "cursor", Name, Bits, Count, Icon);
    if (Icon)
        DestroyIcon(Icon);
    DeleteFileW(Path);
}

START_TEST(ShortIconFile)
{
    const DWORD Start = FIELD_OFFSET(ICON_FILE, Header), Head = sizeof(BITMAPINFOHEADER), Mask = 16 * 4;
    WCHAR Folder[MAX_PATH];
    WORD Type, Bits;

    GetTempPathW(_countof(Folder), Folder);
    GetTempFileNameW(Folder, L"ico", 0, Path);

    for (Type = 1; Type <= 2; Type++)
    {
        for (Bits = 24; Bits <= 32; Bits += 8)
        {
            const DWORD Pixels = 16 * 16 * Bits / 8, Image = Head + Pixels + Mask, Whole = Start + Image;

            Check("whole", Type, Bits, Whole, Start, Image, 16, TRUE, RGB(0x51, 0x51, 0x51));
            Check("with its image behind the end", Type, Bits, Whole, Whole + 100, Image, 16, FALSE, 0);
            Check("cut off in the pixels", Type, Bits, Start + Head + Pixels / 2, Start, Image, 16, FALSE, 0);
            Check("with half of the pixels", Type, Bits, Start + Head + Pixels / 2, Start, Head + Pixels / 2, 16, FALSE, 0);
            Check("without one row of pixels", Type, Bits, Start + Head + Pixels - 16 * Bits / 8, Start, Head + Pixels - 16 * Bits / 8, 16, FALSE, 0);
            Check("without a mask", Type, Bits, Start + Head + Pixels, Start, Head + Pixels, 16, TRUE, RGB(0x40, 0x40, 0x40));
            Check("with half of the mask", Type, Bits, Whole - Mask / 2, Start, Image - Mask / 2, 16, TRUE, RGB(0x40, 0x40, 0x40));
            Check("without pixels", Type, Bits, Start + Head, Start, Head, 16, FALSE, 0);
            Check("that is only a directory", Type, Bits, Start, Start, Image, 16, FALSE, 0);
            Check("without a width", Type, Bits, Whole, Start, Image, 0, FALSE, 0);
        }
    }
}
