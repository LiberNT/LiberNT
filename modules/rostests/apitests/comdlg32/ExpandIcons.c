/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the expand and collapse chevron icons that comdlg32 carries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <windows.h>

typedef struct _GLYPH_SHAPE
{
    ULONG Pixels;
    ULONG Luma;
    LONG TopSpan;
    LONG BottomSpan;
} GLYPH_SHAPE;

static BOOL
MeasureIcon(HICON Icon, INT Size, GLYPH_SHAPE *Shape)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    DWORD *Bits = NULL;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HDC Dc;
    LONG Top = -1, Bottom = -1, Left, Right, x, y;
    ULONGLONG LumaSum = 0;
    BOOL Ret;

    ZeroMemory(Shape, sizeof(*Shape));
    Info.bmiHeader.biWidth = Size;
    Info.bmiHeader.biHeight = -Size;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    if (!Dc || !Bitmap)
    {
        DeleteObject(Bitmap);
        DeleteDC(Dc);
        return FALSE;
    }
    Old = SelectObject(Dc, Bitmap);
    ZeroMemory(Bits, Size * Size * sizeof(DWORD));
    Ret = DrawIconEx(Dc, 0, 0, Icon, Size, Size, 0, NULL, DI_NORMAL);
    GdiFlush();

    for (y = 0; Ret && y < Size; y++)
    {
        for (x = 0; x < Size; x++)
        {
            DWORD Pixel = Bits[y * Size + x];
            BYTE Alpha = (BYTE)(Pixel >> 24);

            if (Alpha < 0x60)
                continue;
            Shape->Pixels++;
            LumaSum += (((Pixel >> 16) & 0xFF) * 299 + ((Pixel >> 8) & 0xFF) * 587 + (Pixel & 0xFF) * 114) * 255 /
                       (1000 * Alpha);
            if (Top < 0)
                Top = y;
            Bottom = y;
        }
    }
    if (Shape->Pixels)
        Shape->Luma = (ULONG)(LumaSum / Shape->Pixels);

    for (y = 0; Ret && Top >= 0 && y < 2; y++)
    {
        LONG Row = y ? Bottom : Top;

        Left = Size;
        Right = -1;
        for (x = 0; x < Size; x++)
        {
            if ((BYTE)(Bits[Row * Size + x] >> 24) < 0x60)
                continue;
            Left = min(Left, x);
            Right = max(Right, x);
        }
        if (y)
            Shape->BottomSpan = Right - Left + 1;
        else
            Shape->TopSpan = Right - Left + 1;
    }

    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Ret;
}

START_TEST(ExpandIcons)
{
    static const struct
    {
        WORD Id;
        BOOL Down;
        BOOL Light;
    } Icons[] =
    {
        { 577, TRUE, FALSE },
        { 578, FALSE, FALSE },
        { 579, TRUE, TRUE },
        { 580, FALSE, TRUE },
    };
    static const INT Sizes[] = { 16, 20, 24, 32, 40, 48, 64 };
    HMODULE Module;
    GLYPH_SHAPE Shape;
    ICONINFO IconInfo;
    BITMAP Mask;
    HICON Icon;
    BOOL Ret;
    UINT i, j;

    Module = LoadLibraryW(L"comdlg32.dll");
    ok(Module != NULL, "comdlg32.dll did not load, error %lu\n", GetLastError());
    if (!Module)
        return;

    for (i = 0; i < ARRAYSIZE(Icons); i++)
    {
        for (j = 0; j < ARRAYSIZE(Sizes); j++)
        {
            Icon = LoadImageW(Module, MAKEINTRESOURCEW(Icons[i].Id), IMAGE_ICON, Sizes[j], Sizes[j], LR_DEFAULTCOLOR);
            ok(Icon != NULL, "Icon %u at %d: not loaded, error %lu\n", Icons[i].Id, Sizes[j], GetLastError());
            if (!Icon)
                continue;

            Ret = GetIconInfo(Icon, &IconInfo);
            ok(Ret, "Icon %u at %d: GetIconInfo failed, error %lu\n", Icons[i].Id, Sizes[j], GetLastError());
            if (!Ret)
            {
                DestroyIcon(Icon);
                continue;
            }
            ZeroMemory(&Mask, sizeof(Mask));
            ok(GetObjectW(IconInfo.hbmMask, sizeof(Mask), &Mask) == sizeof(Mask), "Icon %u at %d: no mask bitmap\n",
               Icons[i].Id, Sizes[j]);
            ok(Mask.bmWidth == Sizes[j], "Icon %u at %d: width %ld\n", Icons[i].Id, Sizes[j], Mask.bmWidth);
            DeleteObject(IconInfo.hbmMask);
            DeleteObject(IconInfo.hbmColor);

            ok(MeasureIcon(Icon, Sizes[j], &Shape), "Icon %u at %d: not drawn\n", Icons[i].Id, Sizes[j]);
            ok(Shape.Pixels > 0, "Icon %u at %d: no glyph\n", Icons[i].Id, Sizes[j]);
            if (Icons[i].Light)
                ok(Shape.Luma > 192, "Icon %u at %d: glyph luma %lu, expected a light glyph\n", Icons[i].Id, Sizes[j],
                   Shape.Luma);
            else
                ok(Shape.Luma < 64, "Icon %u at %d: glyph luma %lu, expected a dark glyph\n", Icons[i].Id, Sizes[j],
                   Shape.Luma);
            if (Icons[i].Down)
                ok(Shape.TopSpan > Shape.BottomSpan, "Icon %u at %d: spans %ld top, %ld bottom, expected a down chevron\n",
                   Icons[i].Id, Sizes[j], Shape.TopSpan, Shape.BottomSpan);
            else
                ok(Shape.TopSpan < Shape.BottomSpan, "Icon %u at %d: spans %ld top, %ld bottom, expected an up chevron\n",
                   Icons[i].Id, Sizes[j], Shape.TopSpan, Shape.BottomSpan);
            DestroyIcon(Icon);
        }
    }
    FreeLibrary(Module);
}
