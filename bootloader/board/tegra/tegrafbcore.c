/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tegra display controller window decoding and the software Blt on its scanout buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "tegrafb.h"

#define ACPI_HEADER_LENGTH      36
#define ACPI_RSDP_XSDT_LENGTH   32
#define CSRT_GROUP_HEADER       20

static
const UCHAR*
TegraFbPhysical(
    _In_ ULONGLONG Address)
{
    if (Address == 0 || Address > MAXULONG_PTR)
        return NULL;

    return (const UCHAR*)(ULONG_PTR)Address;
}

static
const UCHAR*
TegraFbFindTable(
    _In_ const UCHAR* Rsdp,
    _In_reads_bytes_(4) const CHAR* Signature)
{
    const UCHAR* Xsdt;
    const UCHAR* Table;
    ULONG Length, Offset;

    if (!RtlEqualMemory(Rsdp, "RSD PTR ", 8) ||
        Rsdp[15] < 2 ||
        LeUlong(Rsdp + 20) < ACPI_RSDP_XSDT_LENGTH)
    {
        return NULL;
    }

    Xsdt = TegraFbPhysical(LeUlonglong(Rsdp + 24));
    if (!Xsdt || !RtlEqualMemory(Xsdt, "XSDT", 4))
        return NULL;

    Length = LeUlong(Xsdt + 4);
    if (Length < ACPI_HEADER_LENGTH)
        return NULL;

    for (Offset = ACPI_HEADER_LENGTH; Length - Offset >= sizeof(ULONGLONG); Offset += sizeof(ULONGLONG))
    {
        Table = TegraFbPhysical(LeUlonglong(Xsdt + Offset));
        if (Table && RtlEqualMemory(Table, Signature, 4) && LeUlong(Table + 4) >= ACPI_HEADER_LENGTH)
            return Table;
    }

    return NULL;
}

BOOLEAN
TegraFbHasNvidiaResources(
    _In_ const VOID* Rsdp)
{
    const UCHAR* Csrt;
    ULONG Length, Offset, GroupLength;

    ASSERT(Rsdp != NULL);

    Csrt = TegraFbFindTable(Rsdp, "CSRT");
    if (!Csrt)
        return FALSE;

    Length = LeUlong(Csrt + 4);
    for (Offset = ACPI_HEADER_LENGTH; Length - Offset >= CSRT_GROUP_HEADER; Offset += GroupLength)
    {
        GroupLength = LeUlong(Csrt + Offset);
        if (GroupLength < CSRT_GROUP_HEADER || GroupLength > Length - Offset)
            return FALSE;
        if (RtlEqualMemory(Csrt + Offset + 4, "NVDA", 4))
            return TRUE;
    }

    return FALSE;
}

BOOLEAN
TegraFbDecodeWindow(
    _In_ const TEGRA_DC_WINDOW* Window,
    _Out_ PTEGRA_FB Fb)
{
    ULONG Width = Window->Size & TEGRA_DC_SIZE_MASK;
    ULONG Height = (Window->Size >> 16) & TEGRA_DC_SIZE_MASK;
    ULONG Stride = Window->LineStride & TEGRA_DC_LINE_STRIDE_MASK;
    ULONGLONG Size = (ULONGLONG)Stride * Height;

    RtlZeroMemory(Fb, sizeof(*Fb));

    if (!(Window->Options & TEGRA_DC_WIN_ENABLE) ||
        Window->ColorDepth != TEGRA_DC_COLOR_DEPTH_B8G8R8A8 ||
        Window->ByteSwap != 0 ||
        Window->Position != 0 ||
        Window->HorizontalOffset != 0 ||
        Window->VerticalOffset != 0 ||
        Window->DdaIncrement != ((TEGRA_DC_DDA_UNITY << 16) | TEGRA_DC_DDA_UNITY) ||
        Width == 0 ||
        Height == 0 ||
        Window->Size != Window->DisplayActive ||
        (Window->PrescaledSize & TEGRA_DC_PRESCALED_WIDTH_MASK) != Width * sizeof(ULONG) ||
        ((Window->PrescaledSize >> 16) & TEGRA_DC_SIZE_MASK) != Height ||
        Stride < Width * sizeof(ULONG) ||
        (Stride % sizeof(ULONG)) != 0 ||
        Window->StartAddress == 0 ||
        (Window->StartAddress % sizeof(ULONG)) != 0 ||
        Size > (ULONGLONG)MAXULONG - Window->StartAddress + 1)
    {
        return FALSE;
    }

    Fb->Info.Version = 0;
    Fb->Info.HorizontalResolution = Width;
    Fb->Info.VerticalResolution = Height;
    Fb->Info.PixelFormat = PixelBlueGreenRedReserved8BitPerColor;
    Fb->Info.PixelsPerScanLine = Stride / sizeof(ULONG);
    Fb->Base = Window->StartAddress;
    Fb->Size = (ULONG)Size;
    Fb->Stride = Stride;
    return TRUE;
}

static
BOOLEAN
TegraFbFits(
    _In_ UINTN Position,
    _In_ UINTN Length,
    _In_ UINTN Limit)
{
    return Length <= Limit && Position <= Limit - Length;
}

static
volatile ULONG*
TegraFbPixel(
    _In_ PTEGRA_FB Fb,
    _In_ UINTN X,
    _In_ UINTN Y)
{
    ASSERT(X < Fb->Info.HorizontalResolution);
    ASSERT(Y < Fb->Info.VerticalResolution);
    return Fb->Pixels + Y * Fb->Info.PixelsPerScanLine + X;
}

static
ULONG
TegraFbEncode(
    _In_ const EFI_GRAPHICS_OUTPUT_BLT_PIXEL* Pixel)
{
    return Pixel->Blue | (Pixel->Green << 8) | (Pixel->Red << 16) | ((ULONG)Pixel->Reserved << 24);
}

static
VOID
TegraFbDecode(
    _In_ ULONG Value,
    _Out_ EFI_GRAPHICS_OUTPUT_BLT_PIXEL* Pixel)
{
    Pixel->Blue = (UINT8)Value;
    Pixel->Green = (UINT8)(Value >> 8);
    Pixel->Red = (UINT8)(Value >> 16);
    Pixel->Reserved = (UINT8)(Value >> 24);
}

EFI_STATUS
TegraFbBlt(
    _In_ PTEGRA_FB Fb,
    _Inout_opt_ EFI_GRAPHICS_OUTPUT_BLT_PIXEL* BltBuffer,
    _In_ EFI_GRAPHICS_OUTPUT_BLT_OPERATION Operation,
    _In_ UINTN SourceX,
    _In_ UINTN SourceY,
    _In_ UINTN DestinationX,
    _In_ UINTN DestinationY,
    _In_ UINTN Width,
    _In_ UINTN Height,
    _In_ UINTN Delta)
{
    UINTN ScreenWidth = Fb->Info.HorizontalResolution;
    UINTN ScreenHeight = Fb->Info.VerticalResolution;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL* Row;
    UINTN X, Y, RowY, ColumnX;
    ULONG Value;
    BOOLEAN Backward;

    ASSERT(Fb->Pixels != NULL);
    ASSERT(Fb->Info.PixelsPerScanLine >= Fb->Info.HorizontalResolution);

    if (Width == 0 || Height == 0 || (UINTN)Operation >= EfiGraphicsOutputBltOperationMax)
        return EFI_INVALID_PARAMETER;
    if (Operation != EfiBltVideoToVideo && !BltBuffer)
        return EFI_INVALID_PARAMETER;
    if (Delta == 0)
    {
        if (Width > MAXULONG_PTR / sizeof(*BltBuffer))
            return EFI_INVALID_PARAMETER;
        Delta = Width * sizeof(*BltBuffer);
    }

    if (Operation == EfiBltVideoToBltBuffer || Operation == EfiBltVideoToVideo)
    {
        if (!TegraFbFits(SourceX, Width, ScreenWidth) || !TegraFbFits(SourceY, Height, ScreenHeight))
            return EFI_INVALID_PARAMETER;
    }
    if (Operation != EfiBltVideoToBltBuffer)
    {
        if (!TegraFbFits(DestinationX, Width, ScreenWidth) || !TegraFbFits(DestinationY, Height, ScreenHeight))
            return EFI_INVALID_PARAMETER;
    }

    switch (Operation)
    {
        case EfiBltVideoFill:
            Value = TegraFbEncode(BltBuffer);
            for (Y = 0; Y < Height; Y++)
            {
                for (X = 0; X < Width; X++)
                    *TegraFbPixel(Fb, DestinationX + X, DestinationY + Y) = Value;
            }
            break;

        case EfiBltVideoToBltBuffer:
            for (Y = 0; Y < Height; Y++)
            {
                Row = (EFI_GRAPHICS_OUTPUT_BLT_PIXEL*)((PUCHAR)BltBuffer + (DestinationY + Y) * Delta);
                for (X = 0; X < Width; X++)
                    TegraFbDecode(*TegraFbPixel(Fb, SourceX + X, SourceY + Y), &Row[DestinationX + X]);
            }
            break;

        case EfiBltBufferToVideo:
            for (Y = 0; Y < Height; Y++)
            {
                Row = (EFI_GRAPHICS_OUTPUT_BLT_PIXEL*)((PUCHAR)BltBuffer + (SourceY + Y) * Delta);
                for (X = 0; X < Width; X++)
                    *TegraFbPixel(Fb, DestinationX + X, DestinationY + Y) = TegraFbEncode(&Row[SourceX + X]);
            }
            break;

        case EfiBltVideoToVideo:
            Backward = DestinationY > SourceY || (DestinationY == SourceY && DestinationX > SourceX);
            for (Y = 0; Y < Height; Y++)
            {
                RowY = Backward ? Height - 1 - Y : Y;
                for (X = 0; X < Width; X++)
                {
                    ColumnX = Backward ? Width - 1 - X : X;
                    Value = *TegraFbPixel(Fb, SourceX + ColumnX, SourceY + RowY);
                    *TegraFbPixel(Fb, DestinationX + ColumnX, DestinationY + RowY) = Value;
                }
            }
            break;

        default:
            return EFI_INVALID_PARAMETER;
    }

    return EFI_SUCCESS;
}
