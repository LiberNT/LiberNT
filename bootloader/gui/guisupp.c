/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     State and services the graphical boot menu depends on
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <bl.h>
#include <gui.h>
#include <drivers/acpi/acpi.h>

#define GUI_MESSAGE_CHARS     512
#define GUI_BMP_SIGNATURE     0x4D42
#define GUI_BMP_RGB           0
#define GUI_BGRT_ORIENTATION  0x06

#pragma pack(push, 1)
/* BITMAPFILEHEADER and BITMAPINFOHEADER as they follow each other in a file. */
typedef struct _GUI_BITMAP
{
    USHORT Magic;
    ULONG FileBytes;
    ULONG Unused;
    ULONG PixelsAt;
    ULONG InfoBytes;
    LONG Columns;
    LONG Rows;
    USHORT Planes;
    USHORT PixelBits;
    ULONG Encoding;
    ULONG Ignored[5];
} GUI_BITMAP, *PGUI_BITMAP;
#pragma pack(pop)

#define GUI_BITMAP_FILE_PART FIELD_OFFSET(GUI_BITMAP, InfoBytes)

C_ASSERT(GUI_BITMAP_FILE_PART == 14);
C_ASSERT(sizeof(GUI_BITMAP) == 14 + 40);

BOOLEAN GuiKeepFirmwareScreen;

ULONG
GuiClockSecond(VOID)
{
    static ULONG Second;
    TIME_FIELDS Now;

    if (FwGetTime(&Now))
        Second = Now.Second;

    return Second;
}

VOID
UiMessageBox(
    _In_ PCSTR Format,
    ...)
{
    CHAR Text[GUI_MESSAGE_CHARS];
    va_list Arguments;

    va_start(Arguments, Format);
    RtlStringCbVPrintfA(Text, sizeof(Text), Format, Arguments);
    va_end(Arguments);

    GuiShowMessage(Text);
}

static
PVOID
GuiAcpiAddress(
    _In_ ULONGLONG Address)
{
    return (Address != 0 && Address == (ULONG_PTR)Address) ? (PVOID)(ULONG_PTR)Address : NULL;
}

static
PBGRT_TABLE
GuiFindBgrt(VOID)
{
    PRSDP Rsdp = FwGetAcpiRootPointer();
    PDESCRIPTION_HEADER Root, Table;
    ULONGLONG Address;
    ULONG Entry, Count, i;

    if (!Rsdp)
        return NULL;

    if (Rsdp->Revision >= 2 && Rsdp->XsdtAddress.QuadPart != 0)
    {
        Root = GuiAcpiAddress(Rsdp->XsdtAddress.QuadPart);
        Entry = sizeof(ULONGLONG);
    }
    else
    {
        Root = GuiAcpiAddress(Rsdp->RsdtAddress);
        Entry = sizeof(ULONG);
    }

    if (!Root || Root->Length < sizeof(*Root))
        return NULL;

    Count = (Root->Length - sizeof(*Root)) / Entry;
    for (i = 0; i < Count; i++)
    {
        if (Entry == sizeof(ULONGLONG))
            Address = ((PXSDT)Root)->Tables[i].QuadPart;
        else
            Address = ((PRSDT)Root)->Tables[i];

        Table = GuiAcpiAddress(Address);
        if (Table && Table->Signature == BGRT_SIGNATURE && Table->Length >= sizeof(BGRT_TABLE))
            return (PBGRT_TABLE)Table;
    }

    return NULL;
}

static
VOID
GuiDrawBgrt(
    _Inout_ PULONG Pixels,
    _In_ ULONG ScreenWidth,
    _In_ ULONG ScreenHeight)
{
    PBGRT_TABLE Bgrt = GuiFindBgrt();
    PGUI_BITMAP Image;
    PUCHAR Row;
    ULONG Width, Height, Bytes, Stride, Room, X, Y;
    BOOLEAN TopDown;

    if (!Bgrt || Bgrt->ImageType != BgrtImageTypeBitmap || (Bgrt->Status & GUI_BGRT_ORIENTATION))
        return;

    Image = GuiAcpiAddress(Bgrt->LogoAddress);
    if (!Image || Image->Magic != GUI_BMP_SIGNATURE || Image->FileBytes < sizeof(*Image))
        return;

    Room = Image->FileBytes - GUI_BITMAP_FILE_PART;
    if (Image->InfoBytes < sizeof(*Image) - GUI_BITMAP_FILE_PART || Image->InfoBytes > Room)
        return;

    if (Image->Planes != 1 || Image->Encoding != GUI_BMP_RGB || (Image->PixelBits != 24 && Image->PixelBits != 32))
        return;

    TopDown = Image->Rows < 0;
    Width = (ULONG)Image->Columns;
    Height = TopDown ? 0UL - (ULONG)Image->Rows : (ULONG)Image->Rows;
    if (Image->Columns <= 0 || Width > ScreenWidth || Height == 0 || Height > ScreenHeight ||
        Bgrt->OffsetX > ScreenWidth - Width || Bgrt->OffsetY > ScreenHeight - Height)
    {
        return;
    }

    Bytes = Image->PixelBits / 8;
    Stride = (Width * Bytes + 3) & ~3UL;
    if (Image->PixelsAt < GUI_BITMAP_FILE_PART + Image->InfoBytes || Image->PixelsAt > Image->FileBytes ||
        (ULONGLONG)Stride * Height > Image->FileBytes - Image->PixelsAt)
    {
        return;
    }

    Pixels += (SIZE_T)Bgrt->OffsetY * ScreenWidth + Bgrt->OffsetX;
    for (Y = 0; Y < Height; Y++, Pixels += ScreenWidth)
    {
        Row = (PUCHAR)Image + Image->PixelsAt + (SIZE_T)(TopDown ? Y : Height - 1 - Y) * Stride;
        for (X = 0; X < Width; X++, Row += Bytes)
            Pixels[X] = ((ULONG)Row[2] << 16) | ((ULONG)Row[1] << 8) | Row[0];
    }
}

VOID
GuiShowFirmwareLogo(VOID)
{
    ULONG Width, Height, Depth;
    PULONG Pixels;
    SIZE_T Size;

    VidFbGetDisplaySize(&Width, &Height, &Depth);
    if (Depth != 32 || Width == 0 || Height == 0 || Width > MAXULONG / sizeof(ULONG) / Height)
        return;

    Size = (SIZE_T)Width * Height * sizeof(ULONG);
    Pixels = FwAllocatePages(Size);
    if (!Pixels)
        return;

    RtlZeroMemory(Pixels, Size);
    GuiDrawBgrt(Pixels, Width, Height);
    VidFbPresent(Pixels, 0, 0, Width, Height);
    FwFreePages(Pixels, Size);
}
