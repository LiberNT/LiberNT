/*
 * GDI device-independent bitmaps
 *
 * Copyright 1993,1994  Alexandre Julliard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "dibinfo.h"

static const RGBQUAD W32kColorTable1[2] =
{
    { 0x00, 0x00, 0x00 }, { 0xff, 0xff, 0xff }
};
static const RGBQUAD W32kColorTable4[16] =
{
    { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x80 }, { 0x00, 0x80, 0x00 }, { 0x00, 0x80, 0x80 },
    { 0x80, 0x00, 0x00 }, { 0x80, 0x00, 0x80 }, { 0x80, 0x80, 0x00 }, { 0x80, 0x80, 0x80 },
    { 0xc0, 0xc0, 0xc0 }, { 0x00, 0x00, 0xff }, { 0x00, 0xff, 0x00 }, { 0x00, 0xff, 0xff },
    { 0xff, 0x00, 0x00 }, { 0xff, 0x00, 0xff }, { 0xff, 0xff, 0x00 }, { 0xff, 0xff, 0xff },
};
static const RGBQUAD W32kColorTable8[256] =
{
    /* first and last 10 entries are the default system palette entries */
    { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x80 }, { 0x00, 0x80, 0x00 }, { 0x00, 0x80, 0x80 },
    { 0x80, 0x00, 0x00 }, { 0x80, 0x00, 0x80 }, { 0x80, 0x80, 0x00 }, { 0xc0, 0xc0, 0xc0 },
    { 0xc0, 0xdc, 0xc0 }, { 0xf0, 0xca, 0xa6 }, { 0x00, 0x20, 0x40 }, { 0x00, 0x20, 0x60 },
    { 0x00, 0x20, 0x80 }, { 0x00, 0x20, 0xa0 }, { 0x00, 0x20, 0xc0 }, { 0x00, 0x20, 0xe0 },
    { 0x00, 0x40, 0x00 }, { 0x00, 0x40, 0x20 }, { 0x00, 0x40, 0x40 }, { 0x00, 0x40, 0x60 },
    { 0x00, 0x40, 0x80 }, { 0x00, 0x40, 0xa0 }, { 0x00, 0x40, 0xc0 }, { 0x00, 0x40, 0xe0 },
    { 0x00, 0x60, 0x00 }, { 0x00, 0x60, 0x20 }, { 0x00, 0x60, 0x40 }, { 0x00, 0x60, 0x60 },
    { 0x00, 0x60, 0x80 }, { 0x00, 0x60, 0xa0 }, { 0x00, 0x60, 0xc0 }, { 0x00, 0x60, 0xe0 },
    { 0x00, 0x80, 0x00 }, { 0x00, 0x80, 0x20 }, { 0x00, 0x80, 0x40 }, { 0x00, 0x80, 0x60 },
    { 0x00, 0x80, 0x80 }, { 0x00, 0x80, 0xa0 }, { 0x00, 0x80, 0xc0 }, { 0x00, 0x80, 0xe0 },
    { 0x00, 0xa0, 0x00 }, { 0x00, 0xa0, 0x20 }, { 0x00, 0xa0, 0x40 }, { 0x00, 0xa0, 0x60 },
    { 0x00, 0xa0, 0x80 }, { 0x00, 0xa0, 0xa0 }, { 0x00, 0xa0, 0xc0 }, { 0x00, 0xa0, 0xe0 },
    { 0x00, 0xc0, 0x00 }, { 0x00, 0xc0, 0x20 }, { 0x00, 0xc0, 0x40 }, { 0x00, 0xc0, 0x60 },
    { 0x00, 0xc0, 0x80 }, { 0x00, 0xc0, 0xa0 }, { 0x00, 0xc0, 0xc0 }, { 0x00, 0xc0, 0xe0 },
    { 0x00, 0xe0, 0x00 }, { 0x00, 0xe0, 0x20 }, { 0x00, 0xe0, 0x40 }, { 0x00, 0xe0, 0x60 },
    { 0x00, 0xe0, 0x80 }, { 0x00, 0xe0, 0xa0 }, { 0x00, 0xe0, 0xc0 }, { 0x00, 0xe0, 0xe0 },
    { 0x40, 0x00, 0x00 }, { 0x40, 0x00, 0x20 }, { 0x40, 0x00, 0x40 }, { 0x40, 0x00, 0x60 },
    { 0x40, 0x00, 0x80 }, { 0x40, 0x00, 0xa0 }, { 0x40, 0x00, 0xc0 }, { 0x40, 0x00, 0xe0 },
    { 0x40, 0x20, 0x00 }, { 0x40, 0x20, 0x20 }, { 0x40, 0x20, 0x40 }, { 0x40, 0x20, 0x60 },
    { 0x40, 0x20, 0x80 }, { 0x40, 0x20, 0xa0 }, { 0x40, 0x20, 0xc0 }, { 0x40, 0x20, 0xe0 },
    { 0x40, 0x40, 0x00 }, { 0x40, 0x40, 0x20 }, { 0x40, 0x40, 0x40 }, { 0x40, 0x40, 0x60 },
    { 0x40, 0x40, 0x80 }, { 0x40, 0x40, 0xa0 }, { 0x40, 0x40, 0xc0 }, { 0x40, 0x40, 0xe0 },
    { 0x40, 0x60, 0x00 }, { 0x40, 0x60, 0x20 }, { 0x40, 0x60, 0x40 }, { 0x40, 0x60, 0x60 },
    { 0x40, 0x60, 0x80 }, { 0x40, 0x60, 0xa0 }, { 0x40, 0x60, 0xc0 }, { 0x40, 0x60, 0xe0 },
    { 0x40, 0x80, 0x00 }, { 0x40, 0x80, 0x20 }, { 0x40, 0x80, 0x40 }, { 0x40, 0x80, 0x60 },
    { 0x40, 0x80, 0x80 }, { 0x40, 0x80, 0xa0 }, { 0x40, 0x80, 0xc0 }, { 0x40, 0x80, 0xe0 },
    { 0x40, 0xa0, 0x00 }, { 0x40, 0xa0, 0x20 }, { 0x40, 0xa0, 0x40 }, { 0x40, 0xa0, 0x60 },
    { 0x40, 0xa0, 0x80 }, { 0x40, 0xa0, 0xa0 }, { 0x40, 0xa0, 0xc0 }, { 0x40, 0xa0, 0xe0 },
    { 0x40, 0xc0, 0x00 }, { 0x40, 0xc0, 0x20 }, { 0x40, 0xc0, 0x40 }, { 0x40, 0xc0, 0x60 },
    { 0x40, 0xc0, 0x80 }, { 0x40, 0xc0, 0xa0 }, { 0x40, 0xc0, 0xc0 }, { 0x40, 0xc0, 0xe0 },
    { 0x40, 0xe0, 0x00 }, { 0x40, 0xe0, 0x20 }, { 0x40, 0xe0, 0x40 }, { 0x40, 0xe0, 0x60 },
    { 0x40, 0xe0, 0x80 }, { 0x40, 0xe0, 0xa0 }, { 0x40, 0xe0, 0xc0 }, { 0x40, 0xe0, 0xe0 },
    { 0x80, 0x00, 0x00 }, { 0x80, 0x00, 0x20 }, { 0x80, 0x00, 0x40 }, { 0x80, 0x00, 0x60 },
    { 0x80, 0x00, 0x80 }, { 0x80, 0x00, 0xa0 }, { 0x80, 0x00, 0xc0 }, { 0x80, 0x00, 0xe0 },
    { 0x80, 0x20, 0x00 }, { 0x80, 0x20, 0x20 }, { 0x80, 0x20, 0x40 }, { 0x80, 0x20, 0x60 },
    { 0x80, 0x20, 0x80 }, { 0x80, 0x20, 0xa0 }, { 0x80, 0x20, 0xc0 }, { 0x80, 0x20, 0xe0 },
    { 0x80, 0x40, 0x00 }, { 0x80, 0x40, 0x20 }, { 0x80, 0x40, 0x40 }, { 0x80, 0x40, 0x60 },
    { 0x80, 0x40, 0x80 }, { 0x80, 0x40, 0xa0 }, { 0x80, 0x40, 0xc0 }, { 0x80, 0x40, 0xe0 },
    { 0x80, 0x60, 0x00 }, { 0x80, 0x60, 0x20 }, { 0x80, 0x60, 0x40 }, { 0x80, 0x60, 0x60 },
    { 0x80, 0x60, 0x80 }, { 0x80, 0x60, 0xa0 }, { 0x80, 0x60, 0xc0 }, { 0x80, 0x60, 0xe0 },
    { 0x80, 0x80, 0x00 }, { 0x80, 0x80, 0x20 }, { 0x80, 0x80, 0x40 }, { 0x80, 0x80, 0x60 },
    { 0x80, 0x80, 0x80 }, { 0x80, 0x80, 0xa0 }, { 0x80, 0x80, 0xc0 }, { 0x80, 0x80, 0xe0 },
    { 0x80, 0xa0, 0x00 }, { 0x80, 0xa0, 0x20 }, { 0x80, 0xa0, 0x40 }, { 0x80, 0xa0, 0x60 },
    { 0x80, 0xa0, 0x80 }, { 0x80, 0xa0, 0xa0 }, { 0x80, 0xa0, 0xc0 }, { 0x80, 0xa0, 0xe0 },
    { 0x80, 0xc0, 0x00 }, { 0x80, 0xc0, 0x20 }, { 0x80, 0xc0, 0x40 }, { 0x80, 0xc0, 0x60 },
    { 0x80, 0xc0, 0x80 }, { 0x80, 0xc0, 0xa0 }, { 0x80, 0xc0, 0xc0 }, { 0x80, 0xc0, 0xe0 },
    { 0x80, 0xe0, 0x00 }, { 0x80, 0xe0, 0x20 }, { 0x80, 0xe0, 0x40 }, { 0x80, 0xe0, 0x60 },
    { 0x80, 0xe0, 0x80 }, { 0x80, 0xe0, 0xa0 }, { 0x80, 0xe0, 0xc0 }, { 0x80, 0xe0, 0xe0 },
    { 0xc0, 0x00, 0x00 }, { 0xc0, 0x00, 0x20 }, { 0xc0, 0x00, 0x40 }, { 0xc0, 0x00, 0x60 },
    { 0xc0, 0x00, 0x80 }, { 0xc0, 0x00, 0xa0 }, { 0xc0, 0x00, 0xc0 }, { 0xc0, 0x00, 0xe0 },
    { 0xc0, 0x20, 0x00 }, { 0xc0, 0x20, 0x20 }, { 0xc0, 0x20, 0x40 }, { 0xc0, 0x20, 0x60 },
    { 0xc0, 0x20, 0x80 }, { 0xc0, 0x20, 0xa0 }, { 0xc0, 0x20, 0xc0 }, { 0xc0, 0x20, 0xe0 },
    { 0xc0, 0x40, 0x00 }, { 0xc0, 0x40, 0x20 }, { 0xc0, 0x40, 0x40 }, { 0xc0, 0x40, 0x60 },
    { 0xc0, 0x40, 0x80 }, { 0xc0, 0x40, 0xa0 }, { 0xc0, 0x40, 0xc0 }, { 0xc0, 0x40, 0xe0 },
    { 0xc0, 0x60, 0x00 }, { 0xc0, 0x60, 0x20 }, { 0xc0, 0x60, 0x40 }, { 0xc0, 0x60, 0x60 },
    { 0xc0, 0x60, 0x80 }, { 0xc0, 0x60, 0xa0 }, { 0xc0, 0x60, 0xc0 }, { 0xc0, 0x60, 0xe0 },
    { 0xc0, 0x80, 0x00 }, { 0xc0, 0x80, 0x20 }, { 0xc0, 0x80, 0x40 }, { 0xc0, 0x80, 0x60 },
    { 0xc0, 0x80, 0x80 }, { 0xc0, 0x80, 0xa0 }, { 0xc0, 0x80, 0xc0 }, { 0xc0, 0x80, 0xe0 },
    { 0xc0, 0xa0, 0x00 }, { 0xc0, 0xa0, 0x20 }, { 0xc0, 0xa0, 0x40 }, { 0xc0, 0xa0, 0x60 },
    { 0xc0, 0xa0, 0x80 }, { 0xc0, 0xa0, 0xa0 }, { 0xc0, 0xa0, 0xc0 }, { 0xc0, 0xa0, 0xe0 },
    { 0xc0, 0xc0, 0x00 }, { 0xc0, 0xc0, 0x20 }, { 0xc0, 0xc0, 0x40 }, { 0xc0, 0xc0, 0x60 },
    { 0xc0, 0xc0, 0x80 }, { 0xc0, 0xc0, 0xa0 }, { 0xf0, 0xfb, 0xff }, { 0xa4, 0xa0, 0xa0 },
    { 0x80, 0x80, 0x80 }, { 0x00, 0x00, 0xff }, { 0x00, 0xff, 0x00 }, { 0x00, 0xff, 0xff },
    { 0xff, 0x00, 0x00 }, { 0xff, 0x00, 0xff }, { 0xff, 0xff, 0x00 }, { 0xff, 0xff, 0xff },
};

static const DWORD W32kBitfields555[3] = { 0x7C00, 0x03E0, 0x001F };
static const DWORD W32kBitfields888[3] = { 0xFF0000, 0x00FF00, 0x0000FF };

const RGBQUAD *
W32kDefaultColorTable(
    _In_ UINT BitCount)
{
    switch (BitCount)
    {
        case 1:
            return W32kColorTable1;
        case 4:
            return W32kColorTable4;
        case 8:
            return W32kColorTable8;
        default:
            ASSERT(FALSE);
            return W32kColorTable1;
    }
}

static
BOOLEAN
W32kIntersectRect(
    _Out_ PRECT Result,
    _In_ const RECT *First,
    _In_ const RECT *Second)
{
    RECT Rect;

    Rect.left = max(First->left, Second->left);
    Rect.top = max(First->top, Second->top);
    Rect.right = min(First->right, Second->right);
    Rect.bottom = min(First->bottom, Second->bottom);
    if (Rect.left >= Rect.right || Rect.top >= Rect.bottom)
    {
        RtlZeroMemory(Result, sizeof(*Result));
        return FALSE;
    }
    *Result = Rect;
    return TRUE;
}

static
VOID
W32kFillDefaultColorTable(
    _Inout_ PBITMAPINFO Info)
{
    ASSERT(Info->bmiHeader.biBitCount <= 8);
    Info->bmiHeader.biClrUsed = 1UL << Info->bmiHeader.biBitCount;
    RtlCopyMemory(Info->bmiColors, W32kDefaultColorTable(Info->bmiHeader.biBitCount),
                  Info->bmiHeader.biClrUsed * sizeof(RGBQUAD));
}

static
BOOL
W32kFillColorTableFromPalette(
    _Inout_ PBITMAPINFO Info,
    _In_ PW32K_PALETTE Palette)
{
    ULONG Entries[256];
    ULONG Index, Colors = 1UL << Info->bmiHeader.biBitCount;

    ASSERT(Colors <= RTL_NUMBER_OF(Entries));
    Info->bmiHeader.biClrUsed = Colors;
    RtlZeroMemory(Entries, sizeof(Entries));
    if (W32kCopyLogicalPalette(Palette, 0, Colors, Entries) == 0)
        return FALSE;
    for (Index = 0; Index < Colors; Index++)
    {
        Info->bmiColors[Index].rgbRed = GetRValue(Entries[Index]);
        Info->bmiColors[Index].rgbGreen = GetGValue(Entries[Index]);
        Info->bmiColors[Index].rgbBlue = GetBValue(Entries[Index]);
        Info->bmiColors[Index].rgbReserved = 0;
    }
    return TRUE;
}

static
VOID
W32kBitmapDibInfo(
    _In_ PW32K_BITMAP Bitmap,
    _In_ PW32K_PALETTE SurfacePalette,
    _Out_ PBITMAPINFO Info)
{
    ULONG Index, Entry, Count;

    RtlZeroMemory(&Info->bmiHeader, sizeof(Info->bmiHeader));
    Info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info->bmiHeader.biWidth = Bitmap->Info.bmWidth;
    Info->bmiHeader.biHeight = -Bitmap->Info.bmHeight;
    Info->bmiHeader.biPlanes = 1;
    Info->bmiHeader.biBitCount = Bitmap->Info.bmBitsPixel;
    Info->bmiHeader.biCompression = BI_RGB;
    if (Bitmap->Dib.Present)
        Info->bmiHeader.biCompression = Bitmap->Dib.Header.biCompression;
    if (SurfacePalette->Mode == PAL_BITFIELDS)
    {
        Info->bmiHeader.biCompression = BI_BITFIELDS;
        ((PDWORD)Info->bmiColors)[0] = SurfacePalette->Red;
        ((PDWORD)Info->bmiColors)[1] = SurfacePalette->Green;
        ((PDWORD)Info->bmiColors)[2] = SurfacePalette->Blue;
    }
    else if (SurfacePalette->Mode == PAL_INDEXED && Info->bmiHeader.biBitCount <= 8)
    {
        Count = min(SurfacePalette->Count, 1UL << Info->bmiHeader.biBitCount);
        W32kAcquirePaletteLock(FALSE);
        for (Index = 0; Index < Count; Index++)
        {
            Entry = SurfacePalette->Entries[Index];
            Info->bmiColors[Index].rgbRed = GetRValue(Entry);
            Info->bmiColors[Index].rgbGreen = GetGValue(Entry);
            Info->bmiColors[Index].rgbBlue = GetBValue(Entry);
            Info->bmiColors[Index].rgbReserved = 0;
        }
        W32kReleasePaletteLock(FALSE);
        Info->bmiHeader.biClrUsed = Count;
    }
    Info->bmiHeader.biSizeImage = W32kDibImageSize(&Info->bmiHeader);
}

static
BOOL
W32kCaptureUserHeader(
    _In_ const BITMAPINFO *User,
    _Out_ PBITMAPINFOHEADER Header,
    _Out_ PULONG UserSize)
{
    UCHAR Raw[sizeof(BITMAPINFOHEADER)];
    ULONG Size = 0;
    BOOL Copied = TRUE;

    *UserSize = 0;
    RtlZeroMemory(Raw, sizeof(Raw));
    if (User == NULL)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(ULONG), 1);
        Size = *(volatile const ULONG *)&User->bmiHeader.biSize;
        if (Size == sizeof(BITMAPCOREHEADER) || Size >= sizeof(BITMAPINFOHEADER))
        {
            ProbeForRead(User, min(Size, (ULONG)sizeof(Raw)), 1);
            RtlCopyMemory(Raw, User, min(Size, (ULONG)sizeof(Raw)));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Copied = FALSE;
    }
    _SEH2_END;
    if (!Copied)
        return FALSE;
    ((PBITMAPINFOHEADER)Raw)->biSize = Size;
    if (!W32kDibHeaderFromUser(Header, (const BITMAPINFOHEADER *)Raw))
        return FALSE;
    *UserSize = Size;
    return TRUE;
}

static
BOOL
W32kWriteUser(
    _Out_writes_bytes_(Size) PVOID User,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ SIZE_T Size)
{
    BOOL Written = TRUE;

    if (Size == 0)
        return TRUE;
    _SEH2_TRY
    {
        ProbeForWrite(User, Size, 1);
        RtlCopyMemory(User, Data, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Written = FALSE;
    }
    _SEH2_END;
    return Written;
}

static
BOOL
W32kZeroUser(
    _Out_writes_bytes_(Size) PVOID User,
    _In_ SIZE_T Size)
{
    BOOL Written = TRUE;

    if (Size == 0)
        return TRUE;
    _SEH2_TRY
    {
        ProbeForWrite(User, Size, 1);
        RtlZeroMemory(User, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Written = FALSE;
    }
    _SEH2_END;
    return Written;
}

static
BOOL
W32kWriteQueryInfo(
    _Out_ PBITMAPINFO User,
    _In_ ULONG UserSize,
    _In_ PW32K_BITMAP Bitmap,
    _In_ PW32K_PALETTE SurfacePalette)
{
    BITMAPINFOHEADER Header;
    BITMAPCOREHEADER Core;

    RtlZeroMemory(&Header, sizeof(Header));
    Header.biSize = UserSize;
    Header.biWidth = Bitmap->Info.bmWidth;
    Header.biHeight = Bitmap->Info.bmHeight;
    Header.biPlanes = 1;
    Header.biBitCount = Bitmap->Info.bmBitsPixel;
    Header.biCompression = (Header.biBitCount == 16 || Header.biBitCount == 32) ? BI_BITFIELDS : BI_RGB;
    UNREFERENCED_PARAMETER(SurfacePalette);
    Header.biSizeImage = W32kDibImageSize(&Header);
    if (Header.biBitCount <= 8)
    {
        Header.biClrUsed = 1UL << Header.biBitCount;
        Header.biClrImportant = Header.biClrUsed;
    }
    if (UserSize == sizeof(BITMAPCOREHEADER))
    {
        Core.bcSize = sizeof(BITMAPCOREHEADER);
        Core.bcWidth = (WORD)Header.biWidth;
        Core.bcHeight = (WORD)Header.biHeight;
        Core.bcPlanes = 1;
        Core.bcBitCount = Header.biBitCount;
        return W32kWriteUser(User, &Core, sizeof(Core));
    }
    return W32kWriteUser(User, &Header, sizeof(Header));
}

static
BOOL
W32kWriteColorInfo(
    _Out_ PBITMAPINFO User,
    _In_ ULONG UserSize,
    _In_ const BITMAPINFO *Source,
    _In_ UINT ColorUse)
{
    RGBTRIPLE Triples[256];
    ULONG Index, Colors = Source->bmiHeader.biClrUsed;

    ASSERT(Colors <= RTL_NUMBER_OF(Triples));
    if (UserSize == sizeof(BITMAPCOREHEADER))
    {
        if (ColorUse == DIB_PAL_COLORS)
            return W32kWriteUser((PUCHAR)User + UserSize, Source->bmiColors, Colors * sizeof(WORD));
        for (Index = 0; Index < Colors; Index++)
        {
            Triples[Index].rgbtRed = Source->bmiColors[Index].rgbRed;
            Triples[Index].rgbtGreen = Source->bmiColors[Index].rgbGreen;
            Triples[Index].rgbtBlue = Source->bmiColors[Index].rgbBlue;
        }
        return W32kWriteUser((PUCHAR)User + UserSize, Triples, Colors * sizeof(RGBTRIPLE));
    }
    if (Source->bmiHeader.biCompression == BI_BITFIELDS)
        return W32kWriteUser(User->bmiColors, Source->bmiColors, 3 * sizeof(DWORD));
    if (Colors == 0)
        return TRUE;
    return W32kWriteUser((PUCHAR)User + UserSize, Source->bmiColors,
                         Colors * (ColorUse == DIB_PAL_COLORS ? sizeof(WORD) : sizeof(RGBQUAD)));
}

static
BOOL
W32kConvertBitmapRows(
    _In_ PW32K_DRAW Source,
    _In_ const RECT *SourceRect,
    _In_ const BITMAPINFO *Target,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ SIZE_T Size)
{
    DWORD Bitfields[3];
    HPALETTE PaletteHandle;
    PW32K_PALETTE Palette;
    W32K_XLATE Xlate;
    HSURF Handle;
    SURFOBJ *Surface;
    SIZEL Extent;
    RECTL TargetRect;
    POINTL SourcePoint;
    ULONG Format = W32kDibFormat(Target->bmiHeader.biBitCount);
    BOOL Result = FALSE;

    ASSERT(Format != 0);
    ASSERT(Size == W32kDibImageSize(&Target->bmiHeader));
    RtlZeroMemory(Buffer, Size);
    W32kDibBitfields(Target, Bitfields);
    PaletteHandle = W32kCreateDibPalette(Target, Bitfields);
    Palette = W32kEngReferencePalette(PaletteHandle);
    Extent.cx = Target->bmiHeader.biWidth;
    Extent.cy = abs(Target->bmiHeader.biHeight);
    Handle = (HSURF)EngCreateBitmap(Extent, (LONG)W32kDibStride(Extent.cx, Target->bmiHeader.biBitCount), Format,
                                    Target->bmiHeader.biHeight < 0 ? BMF_TOPDOWN : 0, Buffer);
    Surface = Handle != NULL ? EngLockSurface(Handle) : NULL;
    if (Palette != NULL && Surface != NULL)
    {
        W32kEngInitXlate(&Xlate, Source->Palette, Palette);
        TargetRect.left = 0;
        TargetRect.top = 0;
        TargetRect.right = SourceRect->right - SourceRect->left;
        TargetRect.bottom = SourceRect->bottom - SourceRect->top;
        SourcePoint.x = SourceRect->left;
        SourcePoint.y = SourceRect->top;
        Result = W32kEngSurfaceBitBlt(Surface, Source->Surface, NULL, NULL, &Xlate.XlateObj, &TargetRect,
                                      &SourcePoint, NULL, NULL, NULL, 0xCCCC);
    }
    if (Surface != NULL)
        EngUnlockSurface(Surface);
    if (Handle != NULL)
        EngDeleteSurface(Handle);
    if (Palette != NULL)
        W32kDereferenceGdiObject(Palette);
    if (PaletteHandle != NULL)
        EngDeletePalette(PaletteHandle);
    return Result;
}

static
BOOL
W32kValidGetFormat(
    _In_ const BITMAPINFOHEADER *Header,
    _In_ UINT Lines,
    _In_ BOOL HaveBits)
{
    if (Header->biWidth <= 0 || Header->biHeight == 0)
        return FALSE;
    switch (Header->biCompression)
    {
        case BI_RLE4:
            return Header->biBitCount == 4 && Header->biHeight > 0 && !HaveBits;
        case BI_RLE8:
            return Header->biBitCount == 8 && Header->biHeight > 0 && !HaveBits;
        case BI_BITFIELDS:
            if (Header->biBitCount != 16 && Header->biBitCount != 32)
                return FALSE;
            break;
        case BI_RGB:
            break;
        default:
            return FALSE;
    }
    if (Lines != 0 && Header->biPlanes == 0)
        return FALSE;
    switch (Header->biBitCount)
    {
        case 1:
        case 4:
        case 8:
        case 16:
        case 24:
        case 32:
            return TRUE;
        default:
            return FALSE;
    }
}

static
INT
W32kGetDIBits(
    _In_ PW32K_BITMAP Bitmap,
    _In_ PW32K_PALETTE DcPalette,
    _In_ UINT StartScan,
    _In_ UINT Lines,
    _Out_opt_ LPBYTE Bits,
    _Inout_ PBITMAPINFO User,
    _In_ ULONG UserSize,
    _In_ const BITMAPINFOHEADER *UserHeader,
    _In_ UINT ColorUse,
    _In_ ULONG DisplayBitsPixel)
{
    W32K_DIB_INFO Dst, Src;
    W32K_DRAW Draw;
    BITMAPINFOHEADER Written;
    RECT SrcVis, DstVis;
    INT Offset, Result = 0;
    UINT Stride, PadLines;
    SIZE_T Size;
    PVOID Buffer;
    BOOL EmptyRect = FALSE;
    ULONG Index;

    RtlZeroMemory(&Dst, sizeof(Dst));
    Dst.Info.bmiHeader = *UserHeader;
    Dst.Info.bmiHeader.biClrUsed = 0;
    Dst.Info.bmiHeader.biClrImportant = 0;
    W32kDrawBeginBitmap(Bitmap, &Draw);

    SrcVis.left = 0;
    SrcVis.top = 0;
    SrcVis.right = Bitmap->Info.bmWidth;
    SrcVis.bottom = Bitmap->Info.bmHeight;
    DstVis.left = 0;
    DstVis.top = 0;
    DstVis.right = Dst.Info.bmiHeader.biWidth;
    DstVis.bottom = abs(Dst.Info.bmiHeader.biHeight);
    if (Lines == 0 || StartScan >= (UINT)DstVis.bottom)
        Bits = NULL;

    if (Bits == NULL && Dst.Info.bmiHeader.biBitCount == 0)
    {
        Result = W32kWriteQueryInfo(User, UserSize, Bitmap, Draw.Palette) ? 1 : 0;
        W32kDrawEnd(&Draw);
        return Result;
    }
    if (!W32kValidGetFormat(&Dst.Info.bmiHeader, Lines, Bits != NULL))
    {
        W32kDrawEnd(&Draw);
        return 0;
    }
    /* Through a raster display DC only 1 and 32 bpp DDBs are read, and 8 bpp ones in an 8 bpp mode */
    if (!Bitmap->Dib.Present && DisplayBitsPixel != 0 && Bitmap->Info.bmBitsPixel != 1 &&
        Bitmap->Info.bmBitsPixel != 32 && !(Bitmap->Info.bmBitsPixel == 8 && DisplayBitsPixel == 8))
    {
        W32kDrawEnd(&Draw);
        return 0;
    }

    if (Bits != NULL)
    {
        if (Dst.Info.bmiHeader.biHeight > 0)
        {
            Offset = -(INT)StartScan;
            Lines = min(Lines, (UINT)DstVis.bottom - StartScan);
            if (Lines < (UINT)DstVis.bottom)
                DstVis.top = DstVis.bottom - (INT)Lines;
        }
        else
        {
            Offset = DstVis.bottom - (INT)Lines - (INT)StartScan;
            if (Offset < 0)
            {
                Offset = 0;
                Lines = DstVis.bottom - StartScan;
            }
            if (Lines < (UINT)DstVis.bottom)
                DstVis.bottom = (INT)Lines;
        }
        W32kOffsetRect(&DstVis, 0, Offset);
        EmptyRect = !W32kIntersectRect(&SrcVis, &SrcVis, &DstVis);
        DstVis = SrcVis;
        W32kOffsetRect(&DstVis, 0, -Offset);

        Stride = W32kDibStride(Dst.Info.bmiHeader.biWidth, Dst.Info.bmiHeader.biBitCount);
        if (Dst.Info.bmiHeader.biHeight > 0)
        {
            if (DstVis.bottom < Dst.Info.bmiHeader.biHeight)
            {
                PadLines = min((UINT)(Dst.Info.bmiHeader.biHeight - DstVis.bottom), Lines);
                if (!W32kZeroUser(Bits, (SIZE_T)PadLines * Stride))
                {
                    W32kDrawEnd(&Draw);
                    return 0;
                }
                Bits += (SIZE_T)PadLines * Stride;
            }
        }
        else if ((UINT)DstVis.bottom < Lines)
        {
            if (!W32kZeroUser(Bits + (SIZE_T)DstVis.bottom * Stride, (SIZE_T)(Lines - DstVis.bottom) * Stride))
            {
                W32kDrawEnd(&Draw);
                return 0;
            }
        }
        if (EmptyRect)
            Bits = NULL;
        Lines = SrcVis.bottom - SrcVis.top;
    }

    RtlZeroMemory(&Src, sizeof(Src));
    W32kBitmapDibInfo(Bitmap, Draw.Palette, &Src.Info);
    if (Src.Info.bmiHeader.biBitCount <= 8 && Src.Info.bmiHeader.biClrUsed == 0)
        W32kFillDefaultColorTable(&Src.Info);

    if (Dst.Info.bmiHeader.biBitCount == Src.Info.bmiHeader.biBitCount && ColorUse == DIB_RGB_COLORS)
    {
        if (Src.Info.bmiHeader.biBitCount == 16 && Src.Info.bmiHeader.biCompression == BI_RGB)
        {
            Src.Info.bmiHeader.biCompression = BI_BITFIELDS;
            RtlCopyMemory(Src.Info.bmiColors, W32kBitfields555, sizeof(W32kBitfields555));
        }
        else if (Src.Info.bmiHeader.biBitCount == 32 && Src.Info.bmiHeader.biCompression == BI_RGB)
        {
            Src.Info.bmiHeader.biCompression = BI_BITFIELDS;
            RtlCopyMemory(Src.Info.bmiColors, W32kBitfields888, sizeof(W32kBitfields888));
        }
        ASSERT(Src.Info.bmiHeader.biClrUsed <= 256);
        Dst.Info.bmiHeader.biClrUsed = Src.Info.bmiHeader.biClrUsed;
        if (Src.Info.bmiHeader.biCompression == BI_BITFIELDS)
            RtlCopyMemory(Dst.Info.bmiColors, Src.Info.bmiColors, 3 * sizeof(DWORD));
        else
            RtlCopyMemory(Dst.Info.bmiColors, Src.Info.bmiColors, Src.Info.bmiHeader.biClrUsed * sizeof(RGBQUAD));
    }
    else if (Dst.Info.bmiHeader.biBitCount <= 8)
    {
        if (ColorUse == DIB_PAL_COLORS)
        {
            if (!W32kFillColorTableFromPalette(&Dst.Info, DcPalette))
            {
                W32kDrawEnd(&Draw);
                return 0;
            }
        }
        else
        {
            W32kFillDefaultColorTable(&Dst.Info);
        }
    }
    else if (Dst.Info.bmiHeader.biCompression == BI_BITFIELDS)
    {
        /* TODO: read the caller's masks for a BI_BITFIELDS target of another depth; 5-5-5 and 8-8-8 are used */
        RtlCopyMemory(Dst.Info.bmiColors, Dst.Info.bmiHeader.biBitCount == 16 ? W32kBitfields555 : W32kBitfields888,
                      sizeof(W32kBitfields555));
    }

    if (Bits != NULL)
    {
        Dst.Info.bmiHeader.biHeight = Dst.Info.bmiHeader.biHeight > 0 ? (INT)Lines : -(INT)Lines;
        Dst.Info.bmiHeader.biSizeImage = W32kDibImageSize(&Dst.Info.bmiHeader);
        Size = Dst.Info.bmiHeader.biSizeImage;
        Buffer = ExAllocatePoolWithTag(PagedPool, Size, W32K_TAG_GDIFULL);
        if (Buffer == NULL)
        {
            W32kDrawEnd(&Draw);
            return 0;
        }
        Result = W32kConvertBitmapRows(&Draw, &SrcVis, &Dst.Info, Buffer, Size) && W32kWriteUser(Bits, Buffer, Size)
                     ? (INT)Lines
                     : 0;
        ExFreePoolWithTag(Buffer, W32K_TAG_GDIFULL);
        if (Result == 0)
        {
            W32kDrawEnd(&Draw);
            return 0;
        }
    }
    else
    {
        Result = !EmptyRect;
    }
    W32kDrawEnd(&Draw);

    if (ColorUse == DIB_PAL_COLORS)
    {
        for (Index = 0; Index < Dst.Info.bmiHeader.biClrUsed; Index++)
            ((PWORD)Dst.Info.bmiColors)[Index] = (WORD)Index;
    }
    if (!W32kWriteColorInfo(User, UserSize, &Dst.Info, ColorUse))
        return 0;
    if (UserSize != sizeof(BITMAPCOREHEADER))
    {
        Written = *UserHeader;
        Written.biSize = UserSize;
        Written.biPlanes = 1;
        Written.biClrUsed = 0;
        Written.biSizeImage = W32kDibImageSize(&Written);
        if (!W32kWriteUser(&User->bmiHeader.biPlanes, &Written.biPlanes, sizeof(Written.biPlanes)) ||
            !W32kWriteUser(&User->bmiHeader.biSizeImage, &Written.biSizeImage, sizeof(Written.biSizeImage)) ||
            !W32kWriteUser(&User->bmiHeader.biClrUsed, &Written.biClrUsed, sizeof(Written.biClrUsed)))
        {
            return 0;
        }
    }
    return Result;
}

INT
APIENTRY
NtGdiGetDIBitsInternal(
    _In_ HDC hdc,
    _In_ HBITMAP hbm,
    _In_ UINT iStartScan,
    _In_ UINT cScans,
    _Out_writes_bytes_opt_(cjMaxBits) LPBYTE pBits,
    _Inout_ LPBITMAPINFO pbmi,
    _In_ UINT iUsage,
    _In_ UINT cjMaxBits,
    _In_ UINT cjMaxInfo)
{
    BITMAPINFOHEADER Header;
    PW32K_PALETTE Palette;
    PW32K_BITMAP Bitmap;
    ULONG DisplayBitsPixel;
    ULONG UserSize;
    INT Result;
    PW32K_DC Dc;

    UNREFERENCED_PARAMETER(cjMaxBits);
    UNREFERENCED_PARAMETER(cjMaxInfo);
    DisplayBitsPixel = 0;
    Dc = W32kLockDcQuiet(hdc);
    if (Dc != NULL)
    {
        Palette = Dc->Palette;
        ASSERT(Palette != NULL);
        InterlockedIncrement(&Palette->Header.References);
        if (W32kDcGetDeviceCaps(Dc, TECHNOLOGY) == DT_RASDISPLAY)
            DisplayBitsPixel = (ULONG)W32kDcGetDeviceCaps(Dc, BITSPIXEL);
        W32kUnlockDc(Dc);
    }
    else
    {
        if (iUsage != DIB_RGB_COLORS)
            return 0;
        Palette = W32kReferenceStock(DEFAULT_PALETTE);
        if (Palette == NULL)
            return 0;
    }

    Result = 0;
    if (W32kCaptureUserHeader(pbmi, &Header, &UserSize) && iUsage <= DIB_PAL_COLORS &&
        !(pBits != NULL && (Header.biCompression == BI_JPEG || Header.biCompression == BI_PNG)))
    {
        Bitmap = W32kReferenceBitmapBits(hbm);
        if (Bitmap != NULL)
        {
            Result = W32kGetDIBits(Bitmap, Palette, iStartScan, cScans, pBits, pbmi, UserSize, &Header, iUsage,
                                   DisplayBitsPixel);
            W32kDereferenceGdiObject(Bitmap);
        }
    }
    W32kDereferenceGdiObject(Palette);
    return Result;
}

static
BOOLEAN
W32kAddRleRun(
    _Inout_ PW32K_RGN Runs,
    _In_ LONG Left,
    _In_ LONG Right,
    _In_ LONG Y)
{
    RECT Run;

    if (Left == Right)
        return TRUE;
    ASSERT(Left < Right);
    Run.left = Left;
    Run.top = Y;
    Run.right = Right;
    Run.bottom = Y + 1;
    return W32kRgnCombineRect(Runs, Runs, &Run, RGN_OR);
}

static
PUCHAR
W32kRlePixel(
    _In_ PUCHAR Output,
    _In_ ULONG Stride,
    _In_ LONG Height,
    _In_ ULONG BitCount,
    _In_ LONG X,
    _In_ LONG Y)
{
    ASSERT(X >= 0);
    ASSERT(Y >= 0 && Y < Height);
    return Output + (SIZE_T)(ULONG)(Height - 1 - Y) * Stride + ((SIZE_T)(ULONG)X * BitCount) / 8;
}

BOOLEAN
W32kDecodeRle(
    _In_ const BITMAPINFOHEADER *Header,
    _In_reads_bytes_(InputSize) const UCHAR *Input,
    _In_ ULONG InputSize,
    _Out_writes_bytes_(OutputSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _Inout_ PW32K_RGN Runs)
{
    ULONG BitCount = Header->biBitCount;
    LONG Width = Header->biWidth;
    LONG Height = Header->biHeight;
    ULONG Stride = W32kDibStride(Width, BitCount);
    ULONG Index = 0, Skip;
    LONG X = 0, Y = Height - 1, Left = 0, Right = 0;
    UCHAR Count, Data, Value;
    const UCHAR *Source;
    PUCHAR Target;

    ASSERT(BitCount == 4 || BitCount == 8);
    ASSERT(Width > 0 && Height > 0);
    ASSERT((ULONGLONG)Stride * (ULONG)Height <= OutputSize);
    if ((ULONGLONG)Stride * (ULONG)Height > OutputSize)
        return FALSE;
    RtlZeroMemory(Output, OutputSize);
    if (InputSize < 2)
        return TRUE;

    while (Index < InputSize - 1)
    {
        Count = Input[Index];
        Data = Input[Index + 1];
        Index += 2;
        if (Count != 0)
        {
            if (Count > Width - X)
                Count = (UCHAR)(Width - X);
            if (Count != 0)
            {
                Value = Data;
                Target = W32kRlePixel(Output, Stride, Height, BitCount, X, Y);
                if (BitCount == 8)
                {
                    RtlFillMemory(Target, Count, Value);
                }
                else
                {
                    if (X & 1)
                    {
                        Value = (UCHAR)(((Value >> 4) & 0x0F) | ((Value << 4) & 0xF0));
                        *Target = (UCHAR)((*Target & 0xF0) | (Value & 0x0F));
                        Target++;
                        X++;
                        Count--;
                    }
                    if (Count != 0)
                        RtlFillMemory(Target, (Count + 1) / 2, Value);
                }
            }
            X += Count;
            Right = X;
            continue;
        }
        if (Data < 3)
        {
            if (!W32kAddRleRun(Runs, Left, Right, Y))
                return FALSE;
            if (Data == 1)
                return TRUE;
            if (Data == 0)
            {
                Left = Right = X = 0;
                if (--Y < 0)
                    return TRUE;
                continue;
            }
            if (Index >= InputSize - 1)
                return TRUE;
            X += min(Input[Index], Width - X);
            Left = Right = X;
            Y -= Input[Index + 1];
            if (Y < 0)
                return TRUE;
            Index += 2;
            continue;
        }
        Count = Data;
        Skip = ((ULONG)Count * BitCount + 7) / 8;
        if (Skip > InputSize - Index)
            return TRUE;
        Source = Input + Index;
        Skip = (Skip + 1) & ~1UL;
        if (Count > Width - X)
            Count = (UCHAR)(Width - X);
        if (Count != 0)
        {
            Target = W32kRlePixel(Output, Stride, Height, BitCount, X, Y);
            if (BitCount == 8)
            {
                RtlCopyMemory(Target, Source, Count);
            }
            else if (X & 1)
            {
                for (; Count != 0; Count--, X++)
                {
                    if (X & 1)
                    {
                        *Target = (UCHAR)((*Target & 0xF0) | ((*Source >> 4) & 0x0F));
                        Target++;
                    }
                    else
                    {
                        *Target = (UCHAR)((*Source++ << 4) & 0xF0);
                    }
                }
            }
            else
            {
                RtlCopyMemory(Target, Source, (Count + 1) / 2);
            }
        }
        X += Count;
        Right = X;
        Index += Skip;
    }
    return TRUE;
}

static
VOID
W32kMonoSourceXlate(
    _In_ const BITMAPINFO *Info,
    _Inout_ PW32K_XLATE Xlate)
{
    const RGBQUAD *Colors = Info->bmiColors;
    ULONG First = Colors[0].rgbRed + Colors[0].rgbGreen + Colors[0].rgbBlue;
    ULONG Second = Colors[1].rgbRed + Colors[1].rgbGreen + Colors[1].rgbBlue;

    ASSERT(Info->bmiHeader.biBitCount == 1);
    Xlate->Table[0] = First >= Second ? 1 : 0;
    Xlate->Table[1] = First >= Second ? 0 : 1;
    Xlate->XlateObj.flXlate = XO_TABLE;
    Xlate->XlateObj.iSrcType = PAL_INDEXED;
    Xlate->XlateObj.cEntries = 2;
    Xlate->XlateObj.pulXlate = Xlate->Table;
}

BOOL
W32kBltRuns(
    _Inout_ PW32K_DRAW Draw,
    _In_ PW32K_DIB_SOURCE Dib,
    _In_ const RECT *DstVis,
    _In_ const RECT *SrcVis,
    _In_ UINT First,
    _In_opt_ XLATEOBJ *Xlate)
{
    const RECT *Runs = W32kRgnRects(&Dib->Runs);
    LONG Dx = DstVis->left - SrcVis->left;
    LONG Dy = DstVis->top - SrcVis->top;
    RECT Run;
    RECTL TargetRect;
    POINTL SourcePoint;
    ULONG Index;

    ASSERT(Dib->Clipped);
    for (Index = 0; Index < Dib->Runs.Count; Index++)
    {
        Run = Runs[Index];
        W32kOffsetRect(&Run, Dx, Dy);
        if (!W32kIntersectRect(&Run, &Run, DstVis))
            continue;
        TargetRect.left = Run.left;
        TargetRect.top = Run.top;
        TargetRect.right = Run.right;
        TargetRect.bottom = Run.bottom;
        SourcePoint.x = Run.left - Dx;
        SourcePoint.y = Run.top - Dy - (LONG)First;
        ASSERT(SourcePoint.x >= 0);
        ASSERT(SourcePoint.y >= 0);
        if (!W32kDrawBlt(Draw, &TargetRect, Dib->Surface, &SourcePoint, Xlate, NULL, 0xCCCC))
            return FALSE;
    }
    return TRUE;
}

INT
W32kSetDIBitsToBitmap(
    _In_opt_ HDC Handle,
    _In_ PW32K_BITMAP Bitmap,
    _In_ UINT StartScan,
    _In_ UINT Lines,
    _In_ const VOID *Bits,
    _In_ const BITMAPINFO *Info,
    _In_ UINT ColorUse,
    _In_ ULONG Flags)
{
    W32K_DIB_SOURCE Dib;
    const BITMAPINFOHEADER *Header = &Dib.Info.Info.bmiHeader;
    PW32K_PALETTE Palette = NULL;
    W32K_DRAW Draw;
    W32K_XLATE Xlate;
    XLATEOBJ *XlateObj;
    RECT SrcVis, DstVis;
    RECTL TargetRect;
    POINTL SourcePoint;
    UINT Height, Rows, First;
    INT Offset, Result;
    BOOL Opened;

    PAGED_CODE();
    if (!W32kCaptureDibInfo(&Dib.Info, Info, ColorUse, 0,
                            W32K_DIB_ALLOW_COMPRESSION | (Flags & (W32K_DIB_ANY_RLE_SIZE | W32K_DIB_INDEX_TABLE))))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (Header->biCompression == BI_BITFIELDS &&
        (((const DWORD *)Dib.Info.Info.bmiColors)[0] == 0 || ((const DWORD *)Dib.Info.Info.bmiColors)[1] == 0 ||
         ((const DWORD *)Dib.Info.Info.bmiColors)[2] == 0))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (Handle != NULL)
    {
        Palette = W32kReferenceDcPalette(Handle);
        if (Palette == NULL)
            return 0;
    }
    else if (Flags & W32K_DIB_DEFAULT_PALETTE)
    {
        /* FIXME: the colours DIB_PAL_COLORS takes without a DC are not measured; the default palette is used */
        Palette = W32kReferenceStock(DEFAULT_PALETTE);
    }
    if (ColorUse == DIB_PAL_INDICES && Bitmap->Info.bmBitsPixel != 1)
    {
        if (Palette != NULL)
            W32kDereferenceGdiObject(Palette);
        return 0;
    }
    if (Header->biCompression == BI_RLE4 || Header->biCompression == BI_RLE8)
    {
        if (Lines == 0)
        {
            if (Palette != NULL)
                W32kDereferenceGdiObject(Palette);
            return 0;
        }
        Lines = (UINT)Header->biHeight;
        StartScan = 0;
    }

    Height = Header->biHeight < 0 ? (UINT)(-(LONGLONG)Header->biHeight) : (UINT)Header->biHeight;
    DstVis.left = 0;
    DstVis.top = 0;
    DstVis.right = Bitmap->Info.bmWidth;
    DstVis.bottom = Bitmap->Info.bmHeight;
    SrcVis.left = 0;
    SrcVis.top = 0;
    SrcVis.right = Header->biWidth;
    SrcVis.bottom = (INT)Height;
    if (Header->biHeight > 0)
    {
        Offset = -(INT)StartScan;
        Lines = min(Lines, Height - StartScan);
        if (Lines < Height)
            SrcVis.top = (INT)(Height - Lines);
        Rows = Lines;
        First = Height - Lines;
    }
    else
    {
        Offset = (INT)(Height - Lines - StartScan);
        if (Lines < Height)
            SrcVis.bottom = (INT)Lines;
        Rows = min(Lines, Height);
        First = 0;
    }
    Result = (INT)Lines;

    W32kOffsetRect(&SrcVis, 0, Offset);
    if (Rows == 0 || !W32kIntersectRect(&DstVis, &SrcVis, &DstVis))
    {
        if (Palette != NULL)
            W32kDereferenceGdiObject(Palette);
        return Result;
    }
    SrcVis = DstVis;
    W32kOffsetRect(&SrcVis, 0, -Offset);

    Opened = W32kOpenCapturedDibSource(&Dib, ColorUse, Palette, Bits, 0, Rows);
    if (Palette != NULL)
        W32kDereferenceGdiObject(Palette);
    if (!Opened)
        return 0;

    W32kDrawBeginBitmap(Bitmap, &Draw);
    W32kDrawInitDibXlate(&Draw, Dib.Palette, &Xlate);
    if (W32kDrawIsMonoDdb(&Draw) && Header->biBitCount == 1)
        W32kMonoSourceXlate(&Dib.Info.Info, &Xlate);
    TargetRect.left = DstVis.left;
    TargetRect.top = DstVis.top;
    TargetRect.right = DstVis.right;
    TargetRect.bottom = DstVis.bottom;
    SourcePoint.x = SrcVis.left;
    SourcePoint.y = SrcVis.top - (INT)First;
    ASSERT(SourcePoint.y >= 0);
    XlateObj = (Flags & W32K_DIB_SAME_FORMAT) ? NULL : &Xlate.XlateObj;
    if (!Dib.Clipped)
    {
        if (!W32kDrawBlt(&Draw, &TargetRect, Dib.Surface, &SourcePoint, XlateObj, NULL, 0xCCCC))
            Result = 0;
    }
    else if (!W32kBltRuns(&Draw, &Dib, &DstVis, &SrcVis, First, XlateObj))
    {
        Result = 0;
    }
    W32kDrawEnd(&Draw);
    W32kCloseDibSource(&Dib);
    return Result;
}

static
BOOL
W32kInitCreatedBitmap(
    _In_ HBITMAP Handle,
    _In_opt_ HDC Dc,
    _In_ INT Height,
    _In_ const VOID *Bits,
    _In_ const BITMAPINFO *Info,
    _In_ UINT ColorUse,
    _In_ ULONG Flags)
{
    PW32K_BITMAP Bitmap = W32kReferenceBitmap(Handle);
    INT Lines;

    ASSERT(Bitmap != NULL);
    if (Bitmap == NULL)
        return FALSE;
    Lines = W32kSetDIBitsToBitmap(Dc, Bitmap, 0, (UINT)Height, Bits, Info, ColorUse, Flags);
    W32kDereferenceGdiObject(Bitmap);
    return Lines != 0;
}

static
HBITMAP
W32kCreateDibFormatBitmap(
    _In_opt_ HDC Dc,
    _In_ INT Width,
    _In_ INT Height,
    _In_ DWORD Init,
    _In_opt_ const VOID *Bits,
    _In_ const BITMAPINFO *User,
    _In_ UINT ColorUse,
    _In_ UINT MaxInfo,
    _In_ ULONG Flags)
{
    W32K_DIB_INFO Info;
    PW32K_PALETTE DcPalette;
    PW32K_BITMAP Bitmap;
    HPALETTE Palette;
    HBITMAP Handle;
    DWORD Bitfields[3];
    BOOL Converted;

    PAGED_CODE();
    if (ColorUse == DIB_PAL_INDICES || Width <= 0 || Height <= 0 || User == NULL)
        return NULL;
    if ((Init & CBM_INIT) && Bits == NULL)
        return NULL;
    if (!W32kCaptureDibInfo(&Info, User, ColorUse, MaxInfo, Flags & (W32K_DIB_INDEX_TABLE | W32K_DIB_ANY_PLANES)))
        return NULL;
    if (ColorUse == DIB_PAL_COLORS && Info.Info.bmiHeader.biBitCount <= 8)
    {
        if (Dc != NULL)
            DcPalette = W32kReferenceDcPalette(Dc);
        else
            DcPalette = (Flags & W32K_DIB_DEFAULT_PALETTE) ? W32kReferenceStock(DEFAULT_PALETTE) : NULL;
        if (DcPalette == NULL)
            return NULL;
        Converted = W32kDibColorsFromPalColors(&Info.Info, DcPalette);
        W32kDereferenceGdiObject(DcPalette);
        if (!Converted)
            return NULL;
    }
    W32kDibBitfields(&Info.Info, Bitfields);
    if (Info.Info.bmiHeader.biCompression == BI_BITFIELDS &&
        (Bitfields[0] == 0 || Bitfields[1] == 0 || Bitfields[2] == 0))
        return NULL;
    Palette = W32kCreateDibPalette(&Info.Info, Bitfields);
    if (Palette == NULL)
        return NULL;
    Bitmap = W32kCreateBitmapObject(Width, Height, Info.Info.bmiHeader.biBitCount, 0, &Handle);
    if (Bitmap == NULL)
    {
        EngDeletePalette(Palette);
        return NULL;
    }
    ASSERT(Bitmap->Palette == NULL);
    Bitmap->Palette = Palette;
    W32kDereferenceGdiObject(Bitmap);
    if ((Init & CBM_INIT) && !W32kInitCreatedBitmap(Handle, ColorUse == DIB_RGB_COLORS ? NULL : Dc, Height, Bits, User,
                                                    ColorUse,
                                                    W32K_DIB_SAME_FORMAT |
                                                    (Flags & (W32K_DIB_DEFAULT_PALETTE | W32K_DIB_INDEX_TABLE))))
    {
        W32kDeleteGdiHandle(Handle, W32kGdiTypeBitmap);
        return NULL;
    }
    return Handle;
}

HBITMAP
W32kCreatePackedDibBitmap(
    _In_ const BITMAPINFO *User,
    _In_ UINT ColorUse,
    _Outptr_opt_result_maybenull_ PUSHORT *Indices,
    _Out_opt_ PULONG IndexCount)
{
    BITMAPINFOHEADER Header;
    ULONG HeaderSize, Colors, Masks, InfoSize;
    LONG Width, Height;
    UINT BitCount;
    PUSHORT Table = NULL;
    BOOLEAN Captured = TRUE;
    HBITMAP Bitmap;

    PAGED_CODE();
    if (Indices != NULL)
        *Indices = NULL;
    if (IndexCount != NULL)
        *IndexCount = 0;
    if (ColorUse > DIB_PAL_INDICES)
        return NULL;
    RtlZeroMemory(&Header, sizeof(Header));
    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(BITMAPCOREHEADER), 1);
        HeaderSize = *(volatile const ULONG *)&User->bmiHeader.biSize;
        if (HeaderSize == sizeof(BITMAPCOREHEADER))
        {
            const BITMAPCOREHEADER *Core = (const BITMAPCOREHEADER *)User;

            Width = Core->bcWidth;
            Height = Core->bcHeight;
            BitCount = Core->bcBitCount;
        }
        else if (HeaderSize >= sizeof(BITMAPINFOHEADER))
        {
            ProbeForRead(User, sizeof(BITMAPINFOHEADER), 1);
            RtlCopyMemory(&Header, User, sizeof(Header));
            Width = Header.biWidth;
            Height = Header.biHeight;
            BitCount = Header.biBitCount;
        }
        else
        {
            _SEH2_YIELD(return NULL);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return NULL);
    }
    _SEH2_END;

    if (HeaderSize == sizeof(BITMAPCOREHEADER))
    {
        Colors = BitCount <= 8 ? 1UL << BitCount : 0;
        if (ColorUse != DIB_PAL_INDICES)
            InfoSize = HeaderSize + Colors * (ColorUse == DIB_RGB_COLORS ? sizeof(RGBTRIPLE) : sizeof(WORD));
        else
            InfoSize = HeaderSize;
    }
    else
    {
        if (Header.biClrUsed != 0)
            Colors = min(Header.biClrUsed, 256UL);
        else
            Colors = BitCount <= 8 ? 1UL << BitCount : 0;
        Masks = Header.biCompression == BI_BITFIELDS ? 3 : 0;
        InfoSize = max(HeaderSize, (ULONG)(sizeof(BITMAPINFOHEADER) + Masks * sizeof(DWORD)));
        if (InfoSize > sizeof(BITMAPV5HEADER) + 3 * sizeof(DWORD))
            return NULL;
        if (ColorUse != DIB_PAL_INDICES)
            InfoSize += Colors * (ColorUse == DIB_RGB_COLORS ? sizeof(RGBQUAD) : sizeof(WORD));
    }
    if (Width <= 0 || Height == 0 || Height == MINLONG)
        return NULL;
    if (ColorUse == DIB_PAL_INDICES)
        return W32kCreateDibFormatBitmap(NULL, Width, Height < 0 ? -Height : Height, CBM_INIT,
                                         (const UCHAR *)User + InfoSize, User, DIB_PAL_COLORS, InfoSize,
                                         W32K_DIB_DEFAULT_PALETTE | W32K_DIB_INDEX_TABLE);
    if (ColorUse == DIB_PAL_COLORS && BitCount <= 8 && Colors != 0 && Indices != NULL && IndexCount != NULL)
    {
        ASSERT(Colors <= 256);
        ASSERT(InfoSize >= Colors * sizeof(WORD));
        Table = ExAllocatePoolUninitialized(PagedPool, Colors * sizeof(USHORT), W32K_TAG_GDIFULL);
        if (Table == NULL)
            return NULL;
        _SEH2_TRY
        {
            ProbeForRead((const UCHAR *)User + InfoSize - Colors * sizeof(WORD), Colors * sizeof(WORD), 1);
            RtlCopyMemory(Table, (const UCHAR *)User + InfoSize - Colors * sizeof(WORD), Colors * sizeof(WORD));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Captured = FALSE;
        }
        _SEH2_END;
        if (!Captured)
        {
            ExFreePoolWithTag(Table, W32K_TAG_GDIFULL);
            return NULL;
        }
    }
    Bitmap = W32kCreateDibFormatBitmap(NULL, Width, Height < 0 ? -Height : Height, CBM_INIT,
                                       (const UCHAR *)User + InfoSize, User, ColorUse, InfoSize,
                                       ColorUse == DIB_PAL_COLORS ? W32K_DIB_DEFAULT_PALETTE : 0);
    if (Bitmap == NULL)
    {
        if (Table != NULL)
            ExFreePoolWithTag(Table, W32K_TAG_GDIFULL);
        return NULL;
    }
    if (Table != NULL)
    {
        ASSERT(Indices != NULL);
        ASSERT(IndexCount != NULL);
        *Indices = Table;
        *IndexCount = Colors;
    }
    return Bitmap;
}

HBITMAP
APIENTRY
NtGdiCreateDIBitmapInternal(
    _In_ HDC hdc,
    _In_ INT cx,
    _In_ INT cy,
    _In_ DWORD fInit,
    _In_reads_bytes_opt_(cjMaxBits) LPBYTE pjInit,
    _In_reads_bytes_opt_(cjMaxInitInfo) LPBITMAPINFO pbmi,
    _In_ DWORD iUsage,
    _In_ UINT cjMaxInitInfo,
    _In_ UINT cjMaxBits,
    _In_ FLONG fl,
    _In_ HANDLE hcmXform)
{
    PW32K_DC Dc;
    HBITMAP Handle;

    UNREFERENCED_PARAMETER(cjMaxBits);
    UNREFERENCED_PARAMETER(fl);
    UNREFERENCED_PARAMETER(hcmXform);
    /* TODO: the color transform (hcmXform) and the creation flags (fl) */
    if (iUsage > DIB_PAL_INDICES || cx < 0)
        return NULL;
    cy = cy < 0 ? -cy : cy;
    if (fInit & CBM_CREATDIB)
        return W32kCreateDibFormatBitmap(hdc, cx, cy, fInit, pjInit, pbmi, iUsage, cjMaxInitInfo, W32K_DIB_ANY_PLANES);
    if (hdc == NULL)
    {
        Handle = NtGdiCreateBitmap(cx, cy, 1, 1, NULL);
    }
    else
    {
        Dc = W32kLockDcQuiet(hdc);
        if (Dc == NULL)
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
        }
        W32kUnlockDc(Dc);
        Handle = NtGdiCreateCompatibleBitmap(hdc, cx, cy);
        if (Handle == NULL)
            W32kSetLastError(ERROR_INVALID_PARAMETER);
    }
    if (Handle == NULL || !(fInit & CBM_INIT) || pjInit == NULL)
        return Handle;
    if (pbmi == NULL ||
        !W32kInitCreatedBitmap(Handle, hdc, cy, pjInit, pbmi, iUsage,
                               W32K_DIB_ANY_RLE_SIZE | (hdc == NULL ? W32K_DIB_DEFAULT_PALETTE : 0)))
    {
        W32kDeleteGdiHandle(Handle, W32kGdiTypeBitmap);
        return NULL;
    }
    return Handle;
}

BOOL
APIENTRY
NtGdiSetBitmapDimension(
    _In_ HBITMAP hbm,
    _In_ INT cx,
    _In_ INT cy,
    _Out_opt_ LPSIZE psizOut)
{
    PW32K_BITMAP Bitmap = W32kReferenceBitmapInfo(hbm);
    SIZE Previous;
    BOOL Result = TRUE;

    if (Bitmap == NULL)
        return FALSE;
    Previous.cx = InterlockedExchange(&Bitmap->Dimension.cx, cx);
    Previous.cy = InterlockedExchange(&Bitmap->Dimension.cy, cy);
    W32kDereferenceGdiObject(Bitmap);
    if (psizOut != NULL)
        Result = W32kWriteUser(psizOut, &Previous, sizeof(Previous));
    return Result;
}

BOOL
APIENTRY
NtGdiGetBitmapDimension(
    _In_ HBITMAP hbm,
    _Out_ LPSIZE psize)
{
    PW32K_BITMAP Bitmap = W32kReferenceBitmapInfo(hbm);
    SIZE Dimension;

    if (Bitmap == NULL)
        return FALSE;
    Dimension.cx = ReadNoFence(&Bitmap->Dimension.cx);
    Dimension.cy = ReadNoFence(&Bitmap->Dimension.cy);
    W32kDereferenceGdiObject(Bitmap);
    return psize != NULL && W32kWriteUser(psize, &Dimension, sizeof(Dimension));
}

#define W32K_ICM_QUERY_BRUSH 0

BOOL
APIENTRY
NtGdiIcmBrushInfo(
    _In_ HDC hdc,
    _In_ HBRUSH hbrush,
    _Inout_updates_bytes_(sizeof(BITMAPINFO) + ((256 - 1) * sizeof(RGBQUAD))) PBITMAPINFO pbmiDIB,
    _Inout_updates_bytes_(*pulBits) PVOID pvBits,
    _Inout_ ULONG *pulBits,
    _Out_opt_ DWORD *piUsage,
    _Out_opt_ BOOL *pbAlreadyTran,
    _In_ ULONG Command)
{
    W32K_DIB_INFO Info;
    W32K_DRAW Draw;
    PW32K_GDI_BRUSH Brush;
    PW32K_BITMAP Pattern;
    SURFOBJ *Surface;
    ULONG InfoSize, Stride, Image, Row, Rows, Length;
    DWORD Usage = DIB_RGB_COLORS;
    BOOL Result = TRUE;

    UNREFERENCED_PARAMETER(hdc);
    if (Command != W32K_ICM_QUERY_BRUSH)
    {
        /* TODO: IcmSetBrush, the color-translated bits of a brush */
        return FALSE;
    }
    Brush = W32kReferenceBrush(hbrush);
    if (Brush == NULL)
        return FALSE;
    Pattern = Brush->Pattern;
    if (Pattern == NULL)
    {
        W32kDereferenceGdiObject(Brush);
        return FALSE;
    }

    RtlZeroMemory(&Info, sizeof(Info));
    W32kDrawBeginBitmap(Pattern, &Draw);
    W32kBitmapDibInfo(Pattern, Draw.Palette, &Info.Info);
    W32kDrawEnd(&Draw);
    /* A brush is described from its last scan line on, and by its palette indices when it was made of those */
    Info.Info.bmiHeader.biHeight = Pattern->Info.bmHeight;
    InfoSize = sizeof(BITMAPINFOHEADER);
    if (Info.Info.bmiHeader.biCompression == BI_BITFIELDS)
    {
        InfoSize += 3 * sizeof(DWORD);
    }
    else if (Brush->Flags & W32K_BRUSH_PAL_INDICES)
    {
        Usage = DIB_PAL_INDICES;
    }
    else if (Brush->PaletteIndices != NULL)
    {
        ASSERT(Brush->PaletteIndexCount <= 256);
        Usage = DIB_PAL_COLORS;
        Info.Info.bmiHeader.biClrUsed = Brush->PaletteIndexCount;
        RtlCopyMemory(Info.Info.bmiColors, Brush->PaletteIndices, Brush->PaletteIndexCount * sizeof(USHORT));
        InfoSize += Brush->PaletteIndexCount * sizeof(USHORT);
    }
    else if (Info.Info.bmiHeader.biBitCount <= 8)
        InfoSize += Info.Info.bmiHeader.biClrUsed * sizeof(RGBQUAD);
    ASSERT(InfoSize <= sizeof(Info));
    Image = Info.Info.bmiHeader.biSizeImage;
    Stride = W32kDibStride(Pattern->Info.bmWidth, Pattern->Info.bmBitsPixel);
    Rows = (ULONG)Pattern->Info.bmHeight;
    ASSERT((ULONGLONG)Stride * Rows == Image);
    Surface = &Pattern->Surface.SurfObj;

    _SEH2_TRY
    {
        if (pulBits != NULL)
        {
            ProbeForWrite(pulBits, sizeof(*pulBits), sizeof(ULONG));
            if (pvBits != NULL && *pulBits < Image)
                Result = FALSE;
            else
                *pulBits = Image;
        }
        if (Result && pbmiDIB != NULL)
        {
            /* The header of a metafile record starts at any word */
            ProbeForWrite(pbmiDIB, InfoSize, sizeof(USHORT));
            RtlCopyMemory(pbmiDIB, &Info.Info, InfoSize);
        }
        if (Result && pvBits != NULL && Image != 0)
        {
            ProbeForWrite(pvBits, Image, 1);
            Length = min(Stride, (ULONG)abs(Surface->lDelta));
            for (Row = 0; Row < Rows; Row++)
            {
                RtlCopyMemory((PUCHAR)pvBits + (SIZE_T)(Rows - 1 - Row) * Stride,
                              (const UCHAR *)Surface->pvScan0 + (LONG_PTR)Row * Surface->lDelta, Length);
            }
        }
        if (Result && piUsage != NULL)
        {
            ProbeForWrite(piUsage, sizeof(*piUsage), sizeof(DWORD));
            *piUsage = Usage;
        }
        if (Result && pbAlreadyTran != NULL)
        {
            ProbeForWrite(pbAlreadyTran, sizeof(*pbAlreadyTran), sizeof(BOOL));
            *pbAlreadyTran = FALSE;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = FALSE;
    }
    _SEH2_END;
    W32kDereferenceGdiObject(Brush);
    return Result;
}
