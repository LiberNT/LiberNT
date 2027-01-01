/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Device-independent bitmaps, DIB sections and compatible bitmaps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dibinfo.h"

#define W32K_DIB_RAW_SIZE (sizeof(BITMAPV5HEADER) + 256 * sizeof(RGBQUAD))

BOOL
W32kCaptureDibInfo(
    _Out_ PW32K_DIB_INFO Info,
    _In_ const BITMAPINFO *User,
    _In_ UINT ColorUse,
    _In_ UINT MaxInfo,
    _In_ ULONG Flags)
{
    UCHAR Raw[W32K_DIB_RAW_SIZE];
    PBITMAPINFOHEADER Header = (PBITMAPINFOHEADER)Raw;
    const BITMAPCOREHEADER *Core = (const BITMAPCOREHEADER *)Raw;
    ULONG HeaderSize = 0, Captured = 0, Extra = 0, Indices = 0, Colors, Entry, BitCount;
    WORD Index;
    BOOLEAN Valid = TRUE;

    ASSERT(!(Flags & W32K_DIB_INDEX_TABLE) || ColorUse == DIB_PAL_COLORS);
    RtlZeroMemory(Raw, sizeof(Raw));
    if (User == NULL)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(ULONG), 1);
        HeaderSize = *(volatile const ULONG *)&User->bmiHeader.biSize;
        Captured = min(HeaderSize, (ULONG)sizeof(BITMAPV5HEADER));
        if (HeaderSize < sizeof(BITMAPCOREHEADER) || (MaxInfo != 0 && Captured > MaxInfo))
        {
            Valid = FALSE;
        }
        else
        {
            ProbeForRead(User, Captured, 1);
            RtlCopyMemory(Raw, User, Captured);
            Header->biSize = Captured;
            if (HeaderSize == sizeof(BITMAPCOREHEADER))
            {
                BitCount = Core->bcBitCount;
                Colors = BitCount <= 8 ? 1UL << BitCount : 0;
                Entry = ColorUse == DIB_PAL_COLORS ? sizeof(WORD) : sizeof(RGBTRIPLE);
            }
            else if (Header->biCompression == BI_BITFIELDS)
            {
                Colors = 0;
                Entry = 0;
                if (Captured < sizeof(BITMAPINFOHEADER) + 3 * sizeof(DWORD))
                    Extra = sizeof(BITMAPINFOHEADER) + 3 * sizeof(DWORD) - Captured;
            }
            else
            {
                BitCount = Header->biBitCount;
                Colors = BitCount <= 8 ? 1UL << BitCount : 0;
                if (Colors != 0 && Header->biClrUsed != 0)
                    Colors = min(Colors, Header->biClrUsed);
                Entry = ColorUse == DIB_PAL_COLORS ? sizeof(WORD) : sizeof(RGBQUAD);
            }
            if (ColorUse == DIB_PAL_INDICES)
                Colors = 0;
            if (Flags & W32K_DIB_INDEX_TABLE)
            {
                Indices = Colors;
                Colors = 0;
            }
            if (Extra == 0)
                Extra = Colors * Entry;
            ASSERT(Captured + Extra <= sizeof(Raw));
            if (Extra != 0)
            {
                if (MaxInfo != 0 && HeaderSize + Extra > MaxInfo)
                {
                    Valid = FALSE;
                }
                else
                {
                    ProbeForRead((const UCHAR *)User + HeaderSize, Extra, 1);
                    RtlCopyMemory(Raw + Captured, (const UCHAR *)User + HeaderSize, Extra);
                }
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (!Valid)
        return FALSE;
    ASSERT(Indices <= 256);
    ASSERT(Captured + Indices * sizeof(WORD) <= sizeof(Raw));
    for (Entry = 0; Entry < Indices; Entry++)
    {
        Index = (WORD)Entry;
        RtlCopyMemory(Raw + Captured + Entry * sizeof(WORD), &Index, sizeof(WORD));
    }
    return W32kDibInfoFromUser(&Info->Info, (const BITMAPINFO *)Raw, ColorUse, Flags);
}

BOOL
W32kDibColorsFromPalColors(
    _Inout_ PBITMAPINFO Info,
    _In_ PW32K_PALETTE Palette)
{
    const WORD *Index = (const WORD *)Info->bmiColors;
    RGBQUAD Table[256];
    ULONG Count, Colors = Info->bmiHeader.biClrUsed, Color, Entry;

    ASSERT(Palette != NULL);
    ASSERT(Palette->Flags & W32K_PALETTE_LOGICAL);
    ASSERT(Colors <= RTL_NUMBER_OF(Table));
    if (Colors == 0)
        return TRUE;
    W32kAcquirePaletteLock(FALSE);
    Count = Palette->Count;
    for (Entry = 0; Entry < Colors && Count != 0; Entry++)
    {
        Color = Palette->Entries[Index[Entry] % Count];
        Table[Entry].rgbRed = GetRValue(Color);
        Table[Entry].rgbGreen = GetGValue(Color);
        Table[Entry].rgbBlue = GetBValue(Color);
        Table[Entry].rgbReserved = 0;
    }
    W32kReleasePaletteLock(FALSE);
    if (Count == 0)
        return FALSE;
    Info->bmiHeader.biClrUsed = 1UL << Info->bmiHeader.biBitCount;
    RtlCopyMemory(Info->bmiColors, Table, Colors * sizeof(RGBQUAD));
    RtlZeroMemory(Info->bmiColors + Colors, (Info->bmiHeader.biClrUsed - Colors) * sizeof(RGBQUAD));
    return TRUE;
}

HPALETTE
W32kCreateDibPalette(
    _In_ const BITMAPINFO *Info,
    _In_reads_opt_(3) const DWORD *Bitfields)
{
    ULONG Colors[256];
    ULONG Index;

    if (Info->bmiHeader.biBitCount <= 8)
    {
        ASSERT(Info->bmiHeader.biClrUsed != 0);
        ASSERT(Info->bmiHeader.biClrUsed <= RTL_NUMBER_OF(Colors));
        for (Index = 0; Index < Info->bmiHeader.biClrUsed; Index++)
        {
            Colors[Index] = RGB(Info->bmiColors[Index].rgbRed, Info->bmiColors[Index].rgbGreen,
                                Info->bmiColors[Index].rgbBlue);
        }
        return EngCreatePalette(PAL_INDEXED, Info->bmiHeader.biClrUsed, Colors, 0, 0, 0);
    }
    if (Bitfields != NULL && Bitfields[0] != 0)
        return EngCreatePalette(PAL_BITFIELDS, 0, NULL, Bitfields[0], Bitfields[1], Bitfields[2]);
    return EngCreatePalette(PAL_BGR, 0, NULL, 0, 0, 0);
}

ULONG
W32kDibFormat(
    _In_ UINT BitCount)
{
    switch (BitCount)
    {
        case 1:
            return BMF_1BPP;
        case 4:
            return BMF_4BPP;
        case 8:
            return BMF_8BPP;
        case 16:
            return BMF_16BPP;
        case 24:
            return BMF_24BPP;
        case 32:
            return BMF_32BPP;
        default:
            return 0;
    }
}

VOID
W32kFreeDibBits(
    _Inout_ PW32K_BITMAP Bitmap)
{
    PW32K_BITMAP_DIB Dib = &Bitmap->Dib;
    KAPC_STATE ApcState;
    BOOLEAN Attached = FALSE;
    SIZE_T Size = 0;
    PVOID Base;

    PAGED_CODE();
    ASSERT(Dib->Present);
    if (Dib->Process == NULL)
        return;
    if (PsGetCurrentProcess() != Dib->Process)
    {
        KeStackAttachProcess((PRKPROCESS)Dib->Process, &ApcState);
        Attached = TRUE;
    }
    if (Dib->Secure != NULL)
        MmUnsecureVirtualMemory(Dib->Secure);
    if (Dib->External)
    {
        NOTHING;
    }
    else if (Dib->View != NULL)
    {
        ZwUnmapViewOfSection(NtCurrentProcess(), Dib->View);
    }
    else if (Dib->Bits != NULL)
    {
        Base = Dib->Bits;
        ZwFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
    }
    if (Attached)
        KeUnstackDetachProcess(&ApcState);
    ObDereferenceObject(Dib->Process);
    Dib->Process = NULL;
    Dib->Secure = NULL;
    Dib->View = NULL;
    Dib->Bits = NULL;
}

static
NTSTATUS
W32kAllocateDibBits(
    _Inout_ PW32K_BITMAP_DIB Dib,
    _In_opt_ HANDLE Section,
    _In_ ULONG Offset,
    _In_ SIZE_T Size)
{
    LARGE_INTEGER MapOffset;
    SIZE_T MapSize;
    PVOID Base = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    if (Section != NULL)
    {
        MapOffset.QuadPart = Offset - (Offset % (64 * 1024));
        MapSize = Size + (Offset - (ULONG)MapOffset.QuadPart);
        Status = ZwMapViewOfSection(Section, NtCurrentProcess(), &Base, 0, 0, &MapOffset, &MapSize, ViewShare, 0,
                                    PAGE_READWRITE);
        if (!NT_SUCCESS(Status))
            return Status;
        Dib->View = Base;
        Dib->Bits = (PUCHAR)Base + (Offset - (ULONG)MapOffset.QuadPart);
    }
    else
    {
        MapSize = Size;
        Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &MapSize, MEM_RESERVE | MEM_COMMIT,
                                         PAGE_READWRITE);
        if (!NT_SUCCESS(Status))
            return Status;
        Dib->Bits = Base;
    }
    Dib->Size = Size;
    Dib->Secure = MmSecureVirtualMemory(Dib->Bits, Size, PAGE_READWRITE);
    if (Dib->Secure == NULL)
    {
        if (Dib->View != NULL)
        {
            ZwUnmapViewOfSection(NtCurrentProcess(), Dib->View);
        }
        else
        {
            MapSize = 0;
            ZwFreeVirtualMemory(NtCurrentProcess(), &Base, &MapSize, MEM_RELEASE);
        }
        Dib->View = NULL;
        Dib->Bits = NULL;
        return STATUS_NO_MEMORY;
    }
    Dib->Process = PsGetCurrentProcess();
    ObReferenceObject(Dib->Process);
    return STATUS_SUCCESS;
}

VOID
W32kDibBitfields(
    _In_ const BITMAPINFO *Info,
    _Out_writes_(3) DWORD *Bitfields)
{
    Bitfields[0] = Bitfields[1] = Bitfields[2] = 0;
    if (Info->bmiHeader.biBitCount == 16 && Info->bmiHeader.biCompression == BI_RGB)
    {
        Bitfields[0] = 0x7C00;
        Bitfields[1] = 0x03E0;
        Bitfields[2] = 0x001F;
    }
    else if (Info->bmiHeader.biCompression == BI_BITFIELDS)
    {
        RtlCopyMemory(Bitfields, Info->bmiColors, 3 * sizeof(DWORD));
    }
}

VOID
W32kCloseDibSource(
    _Inout_ PW32K_DIB_SOURCE Source)
{
    PAGED_CODE();

    if (Source->Surface != NULL)
        EngUnlockSurface(Source->Surface);
    if (Source->Handle != NULL)
        EngDeleteSurface(Source->Handle);
    if (Source->Palette != NULL)
        W32kDereferenceGdiObject(Source->Palette);
    if (Source->PaletteHandle != NULL)
        EngDeletePalette(Source->PaletteHandle);
    if (Source->Bits != NULL)
        ExFreePoolWithTag(Source->Bits, W32K_TAG_GDIFULL);
    if (Source->Clipped)
        W32kRgnFree(&Source->Runs);
    Source->Clipped = FALSE;
    Source->Surface = NULL;
    Source->Handle = NULL;
    Source->Palette = NULL;
    Source->PaletteHandle = NULL;
    Source->Bits = NULL;
}

BOOL
W32kOpenDibSource(
    _Out_ PW32K_DIB_SOURCE Source,
    _In_ const BITMAPINFO *User,
    _In_ UINT ColorUse,
    _In_ UINT MaxInfo,
    _In_opt_ PW32K_PALETTE DcPalette,
    _In_ const VOID *Bits,
    _In_ UINT MaxBits,
    _In_ ULONG Rows)
{
    if (ColorUse > DIB_PAL_INDICES || !W32kCaptureDibInfo(&Source->Info, User, ColorUse, MaxInfo, 0))
    {
        RtlZeroMemory(Source, sizeof(*Source));
        return FALSE;
    }
    return W32kOpenCapturedDibSource(Source, ColorUse, DcPalette, Bits, MaxBits, Rows);
}

BOOL
W32kOpenCapturedDibSource(
    _Inout_ PW32K_DIB_SOURCE Source,
    _In_ UINT ColorUse,
    _In_opt_ PW32K_PALETTE DcPalette,
    _In_ const VOID *Bits,
    _In_ UINT MaxBits,
    _In_ ULONG Rows)
{
    BITMAPINFOHEADER *Header = &Source->Info.Info.bmiHeader;
    DWORD Bitfields[3];
    SIZEL Size;
    ULONG Format;
    UINT ImageSize, InputSize = 0;
    PUCHAR Input = NULL;
    BOOL Copied = TRUE, Compressed;

    PAGED_CODE();
    Source->Bits = NULL;
    Source->Handle = NULL;
    Source->Surface = NULL;
    Source->PaletteHandle = NULL;
    Source->Palette = NULL;
    Source->Clipped = FALSE;
    Compressed = Header->biCompression == BI_RLE4 || Header->biCompression == BI_RLE8;
    if (ColorUse == DIB_PAL_COLORS && Header->biBitCount <= 8)
    {
        if (DcPalette == NULL || !W32kDibColorsFromPalColors(&Source->Info.Info, DcPalette))
            return FALSE;
    }
    if (Rows != 0)
    {
        if (Rows > (ULONG)MAXLONG)
            return FALSE;
        Header->biHeight = Header->biHeight < 0 ? -(LONG)Rows : (LONG)Rows;
    }
    Format = W32kDibFormat(Header->biBitCount);
    ImageSize = W32kDibImageSize(Header);
    if (Compressed)
    {
        if (Header->biHeight <= 0)
            return FALSE;
        InputSize = MaxBits != 0 ? min(Header->biSizeImage, MaxBits) : Header->biSizeImage;
    }
    else if (MaxBits != 0 && ImageSize > MaxBits)
    {
        return FALSE;
    }
    if (Format == 0 || ImageSize == 0)
        return FALSE;
    W32kDibBitfields(&Source->Info.Info, Bitfields);

    Source->Bits = ExAllocatePoolWithTag(PagedPool, ImageSize, W32K_TAG_GDIFULL);
    if (Source->Bits == NULL)
        return FALSE;
    if (Compressed && InputSize != 0)
    {
        Input = ExAllocatePoolWithTag(PagedPool, InputSize, W32K_TAG_GDIFULL);
        if (Input == NULL)
        {
            W32kCloseDibSource(Source);
            return FALSE;
        }
    }
    _SEH2_TRY
    {
        if (!Compressed)
        {
            ProbeForRead(Bits, ImageSize, 1);
            RtlCopyMemory(Source->Bits, Bits, ImageSize);
        }
        else if (Input != NULL)
        {
            ProbeForRead(Bits, InputSize, 1);
            RtlCopyMemory(Input, Bits, InputSize);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Copied = FALSE;
    }
    _SEH2_END;
    if (Copied && Compressed)
    {
        W32kRgnInitialize(&Source->Runs);
        Source->Clipped = TRUE;
        Copied = W32kDecodeRle(Header, Input, InputSize, Source->Bits, ImageSize, &Source->Runs);
        Header->biCompression = BI_RGB;
        Header->biSizeImage = ImageSize;
    }
    if (Input != NULL)
        ExFreePoolWithTag(Input, W32K_TAG_GDIFULL);
    if (!Copied)
    {
        W32kCloseDibSource(Source);
        return FALSE;
    }

    Source->PaletteHandle = W32kCreateDibPalette(&Source->Info.Info, Bitfields);
    Source->Palette = W32kEngReferencePalette(Source->PaletteHandle);
    Size.cx = Header->biWidth;
    Size.cy = abs(Header->biHeight);
    Source->Handle = (HSURF)EngCreateBitmap(Size, (LONG)W32kDibStride(Header->biWidth, Header->biBitCount), Format,
                                            Header->biHeight < 0 ? BMF_TOPDOWN : 0, Source->Bits);
    Source->Surface = Source->Handle != NULL ? EngLockSurface(Source->Handle) : NULL;
    if (Source->Palette == NULL || Source->Surface == NULL)
    {
        W32kCloseDibSource(Source);
        return FALSE;
    }
    ASSERT(Source->Surface->sizlBitmap.cy == Size.cy);
    return TRUE;
}

HBITMAP
W32kCreateDibSection(
    _In_opt_ HANDLE Section,
    _In_ ULONG Offset,
    _In_ const BITMAPINFO *Info,
    _Outptr_opt_result_maybenull_ PVOID *Bits)
{
    const BITMAPINFOHEADER *Header = &Info->bmiHeader;
    PW32K_BITMAP Bitmap;
    HPALETTE Palette;
    HANDLE Handle;
    ULONG Format = W32kDibFormat(Header->biBitCount);
    UINT Stride = W32kDibStride(Header->biWidth, Header->biBitCount);
    LONG Height = abs(Header->biHeight);
    DWORD Bitfields[3];
    NTSTATUS Status;

    PAGED_CODE();
    if (Bits != NULL)
        *Bits = NULL;
    if (Format == 0 || Header->biSizeImage == 0)
        return NULL;
    W32kDibBitfields(Info, Bitfields);
    if (Header->biCompression == BI_BITFIELDS && (Bitfields[0] == 0 || Bitfields[1] == 0 || Bitfields[2] == 0))
        return NULL;

    Palette = W32kCreateDibPalette(Info, Bitfields);
    if (Palette == NULL)
        return NULL;
    Bitmap = W32kCreateGdiObject(W32kGdiTypeBitmap, sizeof(W32K_BITMAP), 0, &Handle);
    if (Bitmap == NULL)
    {
        EngDeletePalette(Palette);
        return NULL;
    }
    Bitmap->Surface.BitmapCleanup = W32kCleanupBitmap;
    Bitmap->Palette = Palette;
    Bitmap->Dib.Present = TRUE;
    Bitmap->Dib.Section = Section;
    Bitmap->Dib.Offset = Section != NULL ? Offset : 0;
    Bitmap->Dib.Header = *Header;
    Bitmap->Dib.Header.biXPelsPerMeter = 0;
    Bitmap->Dib.Header.biYPelsPerMeter = 0;
    Bitmap->Dib.Header.biClrImportant = 0;
    if (Header->biBitCount == 16 && Header->biCompression == BI_RGB)
        Bitmap->Dib.Header.biCompression = BI_BITFIELDS;
    RtlCopyMemory(Bitmap->Dib.Bitfields, Bitfields, sizeof(Bitfields));
    Status = W32kAllocateDibBits(&Bitmap->Dib, Section, Offset, Header->biSizeImage);
    if (!NT_SUCCESS(Status))
    {
        Bitmap->Dib.Present = FALSE;
        W32kDeleteGdiHandle(Handle, W32kGdiTypeBitmap);
        W32kDereferenceGdiObject(Bitmap);
        return NULL;
    }

    Bitmap->Surface.SurfObj.hsurf = (HSURF)Handle;
    Bitmap->Surface.SurfObj.sizlBitmap.cx = Header->biWidth;
    Bitmap->Surface.SurfObj.sizlBitmap.cy = Height;
    Bitmap->Surface.SurfObj.iUniq = 1;
    Bitmap->Surface.SurfObj.iBitmapFormat = Format;
    Bitmap->Surface.SurfObj.iType = STYPE_BITMAP;
    Bitmap->Surface.SurfObj.pvBits = Bitmap->Dib.Bits;
    Bitmap->Surface.SurfObj.cjBits = Header->biSizeImage;
    if (Header->biHeight > 0)
    {
        Bitmap->Surface.SurfObj.fjBitmap = 0;
        Bitmap->Surface.SurfObj.pvScan0 = (PUCHAR)Bitmap->Dib.Bits + (SIZE_T)(Height - 1) * Stride;
        Bitmap->Surface.SurfObj.lDelta = -(LONG)Stride;
    }
    else
    {
        Bitmap->Surface.SurfObj.fjBitmap = BMF_TOPDOWN;
        Bitmap->Surface.SurfObj.pvScan0 = Bitmap->Dib.Bits;
        Bitmap->Surface.SurfObj.lDelta = (LONG)Stride;
    }
    Bitmap->Info.bmType = 0;
    Bitmap->Info.bmWidth = Header->biWidth;
    Bitmap->Info.bmHeight = Height;
    Bitmap->Info.bmWidthBytes = (LONG)Stride;
    Bitmap->Info.bmPlanes = Header->biPlanes;
    Bitmap->Info.bmBitsPixel = Header->biBitCount;
    Bitmap->Info.bmBits = Bitmap->Dib.Bits;

    if (Bits != NULL)
        *Bits = Bitmap->Dib.Bits;
    W32kDereferenceGdiObject(Bitmap);
    return (HBITMAP)Handle;
}

HBITMAP
W32kCreateDibOverMemory(
    _In_ const BITMAPINFO *Info,
    _In_ PVOID Memory,
    _In_ UINT Pitch)
{
    const BITMAPINFOHEADER *Header = &Info->bmiHeader;
    PW32K_BITMAP Bitmap;
    HPALETTE Palette;
    HANDLE Handle;
    ULONG Format = W32kDibFormat(Header->biBitCount);
    LONG Height = abs(Header->biHeight);
    DWORD Bitfields[3];
    SIZE_T Size;
    HANDLE Secure = NULL;

    PAGED_CODE();
    ASSERT(Header->biHeight < 0);
    if (Format == 0 || Height == 0 || Pitch < W32kDibStride(Header->biWidth, Header->biBitCount))
        return NULL;
    Size = (SIZE_T)Pitch * (SIZE_T)Height;
    _SEH2_TRY
    {
        ProbeForWrite(Memory, Size, 1);
        Secure = MmSecureVirtualMemory(Memory, Size, PAGE_READWRITE);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Secure = NULL;
    }
    _SEH2_END;
    if (Secure == NULL)
        return NULL;
    W32kDibBitfields(Info, Bitfields);
    Palette = W32kCreateDibPalette(Info, Bitfields);
    if (Palette == NULL)
    {
        MmUnsecureVirtualMemory(Secure);
        return NULL;
    }
    Bitmap = W32kCreateGdiObject(W32kGdiTypeBitmap, sizeof(W32K_BITMAP), 0, &Handle);
    if (Bitmap == NULL)
    {
        EngDeletePalette(Palette);
        MmUnsecureVirtualMemory(Secure);
        return NULL;
    }
    Bitmap->Surface.BitmapCleanup = W32kCleanupBitmap;
    Bitmap->Palette = Palette;
    Bitmap->Dib.Present = TRUE;
    Bitmap->Dib.External = TRUE;
    Bitmap->Dib.Header = *Header;
    Bitmap->Dib.Header.biXPelsPerMeter = 0;
    Bitmap->Dib.Header.biYPelsPerMeter = 0;
    Bitmap->Dib.Header.biClrImportant = 0;
    Bitmap->Dib.Header.biSizeImage = (DWORD)Size;
    RtlCopyMemory(Bitmap->Dib.Bitfields, Bitfields, sizeof(Bitfields));
    Bitmap->Dib.Bits = Memory;
    Bitmap->Dib.Size = Size;
    Bitmap->Dib.Secure = Secure;
    Bitmap->Dib.Process = PsGetCurrentProcess();
    ObReferenceObject(Bitmap->Dib.Process);

    Bitmap->Surface.SurfObj.hsurf = (HSURF)Handle;
    Bitmap->Surface.SurfObj.sizlBitmap.cx = Header->biWidth;
    Bitmap->Surface.SurfObj.sizlBitmap.cy = Height;
    Bitmap->Surface.SurfObj.iUniq = 1;
    Bitmap->Surface.SurfObj.iBitmapFormat = Format;
    Bitmap->Surface.SurfObj.iType = STYPE_BITMAP;
    Bitmap->Surface.SurfObj.pvBits = Memory;
    Bitmap->Surface.SurfObj.cjBits = (ULONG)Size;
    Bitmap->Surface.SurfObj.fjBitmap = BMF_TOPDOWN;
    Bitmap->Surface.SurfObj.pvScan0 = Memory;
    Bitmap->Surface.SurfObj.lDelta = (LONG)Pitch;
    Bitmap->Info.bmType = 0;
    Bitmap->Info.bmWidth = Header->biWidth;
    Bitmap->Info.bmHeight = Height;
    Bitmap->Info.bmWidthBytes = (LONG)Pitch;
    Bitmap->Info.bmPlanes = 1;
    Bitmap->Info.bmBitsPixel = Header->biBitCount;
    Bitmap->Info.bmBits = Memory;
    W32kDereferenceGdiObject(Bitmap);
    return (HBITMAP)Handle;
}

/* The bytes of a BITMAPINFO with its color table, which the caller has to name exactly */
static
NTSTATUS
W32kDibInfoBytes(
    _In_ const BITMAPINFO *User,
    _In_ UINT Usage,
    _Out_ PULONG Bytes)
{
    BITMAPINFOHEADER Header = { 0 };
    const BITMAPCOREHEADER *Core = (const BITMAPCOREHEADER *)&Header;
    ULONG Size = 0, Entry, Colors, BitCount;

    *Bytes = 0;
    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(ULONG), 1);
        Size = *(UNALIGNED const volatile ULONG *)&User->bmiHeader.biSize;
        ProbeForRead(User, min(Size, (ULONG)sizeof(Header)), 1);
        RtlCopyMemory(&Header, User, min(Size, (ULONG)sizeof(Header)));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Usage == DIB_PAL_COLORS)
        Entry = sizeof(WORD);
    else
        Entry = Size == sizeof(BITMAPCOREHEADER) ? sizeof(RGBTRIPLE) : sizeof(RGBQUAD);
    if (Size == sizeof(BITMAPCOREHEADER))
    {
        BitCount = Core->bcBitCount;
        Colors = BitCount <= 8 ? 1UL << BitCount : 0;
    }
    else if (Header.biCompression == BI_BITFIELDS)
    {
        *Bytes = max(Size, (ULONG)(sizeof(Header) + 3 * sizeof(DWORD)));
        return STATUS_SUCCESS;
    }
    else
    {
        BitCount = Header.biBitCount;
        Colors = BitCount <= 8 ? 1UL << BitCount : 0;
        if (Colors != 0 && Header.biClrUsed != 0)
            Colors = min(Colors, Header.biClrUsed);
    }
    if (Usage == DIB_PAL_INDICES)
        Colors = 0;
    *Bytes = Size > MAXLONG ? 0 : Size + Colors * Entry;
    return STATUS_SUCCESS;
}

static
HBITMAP
W32kCreateDibSectionService(
    _In_ HDC Handle,
    _In_opt_ HANDLE Section,
    _In_ DWORD Offset,
    _In_reads_bytes_opt_(HeaderSize) const BITMAPINFO *Info,
    _In_ UINT Usage,
    _In_ UINT HeaderSize,
    _In_ FLONG Flags,
    _In_ ULONG_PTR ColorSpace,
    _Outptr_opt_ PVOID *Bits,
    _In_ BOOLEAN Unmapped)
{
    W32K_DIB_INFO Captured;
    PVOID Address = NULL;
    PW32K_PALETTE Palette;
    ULONG InfoBytes, HeaderBytes = 0;
    BOOL Converted;
    HBITMAP Bitmap;

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(ColorSpace);
    /* TODO: the color space of the DIB (ColorSpace) and the creation flags */
    if (Info == NULL)
        return NULL;
    if (!NT_SUCCESS(W32kDibInfoBytes(Info, Usage, &InfoBytes)))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (InfoBytes != HeaderSize)
        return NULL;
    if ((Bits == NULL && !Unmapped) || Usage > DIB_PAL_INDICES)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    _SEH2_TRY
    {
        if (Bits != NULL)
            ProbeForWrite(Bits, sizeof(*Bits), sizeof(ULONG_PTR));
        ProbeForRead(Info, sizeof(HeaderBytes), sizeof(UCHAR));
        HeaderBytes = Info->bmiHeader.biSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        _SEH2_YIELD(return NULL);
    }
    _SEH2_END;
    if (HeaderBytes % sizeof(ULONG) != 0 && HeaderBytes != sizeof(BITMAPCOREHEADER))
        return NULL;
    if (Usage > DIB_PAL_COLORS || !W32kCaptureDibInfo(&Captured, Info, Usage, HeaderSize, 0))
        return NULL;
    if (Captured.Info.bmiHeader.biPlanes != 1)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (Captured.Info.bmiHeader.biBitCount <= 8 && Usage == DIB_PAL_COLORS)
    {
        Palette = W32kReferenceDcPalette(Handle);
        Converted = Palette != NULL && W32kDibColorsFromPalColors(&Captured.Info, Palette);
        if (Palette != NULL)
            W32kDereferenceGdiObject(Palette);
        if (!Converted)
            return NULL;
    }
    if (Captured.Info.bmiHeader.biCompression == BI_BITFIELDS && Usage == DIB_PAL_COLORS)
        return NULL;

    Bitmap = W32kCreateDibSection(Section, Offset, &Captured.Info, &Address);
    if (Bitmap == NULL)
        return NULL;
    _SEH2_TRY
    {
        if (Bits != NULL)
            *Bits = Address;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
    return Bitmap;
}

HBITMAP
APIENTRY
NtGdiCreateDIBSection(
    _In_ HDC Handle,
    _In_opt_ HANDLE Section,
    _In_ DWORD Offset,
    _In_reads_bytes_opt_(HeaderSize) const BITMAPINFO *Info,
    _In_ UINT Usage,
    _In_ UINT HeaderSize,
    _In_ FLONG Flags,
    _In_ ULONG_PTR ColorSpace,
    _Outptr_opt_ PVOID *Bits)
{
    return W32kCreateDibSectionService(Handle, Section, Offset, Info, Usage, HeaderSize, Flags, ColorSpace, Bits, FALSE);
}

static
HBITMAP
W32kCreateCompatible(
    _In_ INT Width,
    _In_ INT Height,
    _In_ ULONG Planes,
    _In_ ULONG BitCount)
{
    ULONGLONG Row = ((ULONGLONG)(ULONG)Width * Planes * BitCount + 31) / 32 * sizeof(ULONG);

    if (Row * (ULONG)Height > MAXLONG)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return NtGdiCreateBitmap(Width, Height, Planes, BitCount, NULL);
}

HBITMAP
APIENTRY
NtGdiCreateCompatibleBitmap(
    _In_ HDC Handle,
    _In_ INT Width,
    _In_ INT Height)
{
    W32K_DIB_INFO Info;
    PW32K_BITMAP Selected;
    PW32K_PALETTE Palette;
    PW32K_DC Dc;
    W32K_DC_KIND Kind;
    ULONG Planes, BitCount, Index;
    ULONG DisplayBits = 0;
    BOOLEAN DefaultBitmap;
    BOOLEAN Dib = FALSE;

    if (Width <= 0 || Height <= 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (Handle == NULL)
        return W32kCreateCompatible(Width, Height, 1, 1);
    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
        return NULL;
    Kind = Dc->Kind;
    Planes = (ULONG)W32kDcGetDeviceCaps(Dc, PLANES);
    BitCount = (ULONG)W32kDcGetDeviceCaps(Dc, BITSPIXEL);
    if (!Planes || !BitCount)
    {
        Planes = 1;
        BitCount = 32;
    }
    if (W32kDcGetDeviceCaps(Dc, TECHNOLOGY) == DT_RASDISPLAY)
        DisplayBits = (ULONG)W32kDcGetDeviceCaps(Dc, BITSPIXEL);
    Selected = Dc->Bitmap;
    DefaultBitmap = (Kind == W32kDcMemory && Selected != NULL &&
                     W32K_GDI_HANDLE_INDEX(Selected->Surface.Header.Handle) ==
                     W32K_GDI_FIRST_STOCK_HANDLE + W32K_DEFAULT_BITMAP);
    if (Kind == W32kDcMemory && Selected != NULL)
    {
        Planes = Selected->Info.bmPlanes;
        BitCount = Selected->Info.bmBitsPixel;
        if (Selected->Dib.Present)
        {
            Dib = TRUE;
            RtlZeroMemory(&Info, sizeof(Info));
            Info.Info.bmiHeader = Selected->Dib.Header;
            Info.Info.bmiHeader.biWidth = Width;
            Info.Info.bmiHeader.biHeight = Height;
            if (Selected->Dib.Header.biCompression == BI_BITFIELDS)
            {
                RtlCopyMemory(Info.Info.bmiColors, Selected->Dib.Bitfields, sizeof(Selected->Dib.Bitfields));
            }
            else if (Selected->Dib.Header.biBitCount <= 8 && Selected->Palette != NULL)
            {
                Palette = W32kEngReferencePalette(Selected->Palette);
                if (Palette != NULL)
                {
                    Info.Info.bmiHeader.biClrUsed = min(Palette->Count, 256UL);
                    for (Index = 0; Index < Info.Info.bmiHeader.biClrUsed; Index++)
                    {
                        Info.Info.bmiColors[Index].rgbRed = GetRValue(Palette->Entries[Index]);
                        Info.Info.bmiColors[Index].rgbGreen = GetGValue(Palette->Entries[Index]);
                        Info.Info.bmiColors[Index].rgbBlue = GetBValue(Palette->Entries[Index]);
                    }
                    W32kDereferenceGdiObject(Palette);
                }
            }
        }
    }
    W32kUnlockDc(Dc);

    /* The 8 and 16 bpp display modes are emulated: an 8 bpp display gives a DIB, a 16 bpp display DC a 32 bpp DDB */
    if (DisplayBits == 8 && (Kind == W32kDcDisplay || DefaultBitmap))
    {
        RtlZeroMemory(&Info, sizeof(Info));
        Info.Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        Info.Info.bmiHeader.biWidth = Width;
        Info.Info.bmiHeader.biHeight = Height;
        Info.Info.bmiHeader.biPlanes = 1;
        Info.Info.bmiHeader.biBitCount = 8;
        Info.Info.bmiHeader.biCompression = BI_RGB;
        Info.Info.bmiHeader.biClrImportant = 256;
        RtlCopyMemory(Info.Info.bmiColors, W32kDefaultColorTable(8), 256 * sizeof(RGBQUAD));
        Dib = TRUE;
    }
    else if (DisplayBits == 16 && Kind == W32kDcDisplay)
    {
        return W32kCreateCompatible(Width, Height, Planes, 32);
    }

    if (!Dib)
        return W32kCreateCompatible(Width, Height, Planes, BitCount);
    if (!W32kDibValidFormat(&Info.Info.bmiHeader, 0))
        return NULL;
    if (Info.Info.bmiHeader.biBitCount <= 8)
        Info.Info.bmiHeader.biClrUsed = 1UL << Info.Info.bmiHeader.biBitCount;
    Info.Info.bmiHeader.biSizeImage = W32kDibImageSize(&Info.Info.bmiHeader);
    return W32kCreateDibSection(NULL, 0, &Info.Info, NULL);
}

static
ULONG
W32kBitmapBitsStride(
    _In_ PW32K_BITMAP Bitmap)
{
    ASSERT(Bitmap->Info.bmWidth > 0);
    return (((ULONG)Bitmap->Info.bmWidth * Bitmap->Info.bmBitsPixel + 15) >> 3) & ~1UL;
}

static
LONG
W32kBitmapBitsSize(
    _In_ PW32K_BITMAP Bitmap)
{
    ULONGLONG Size = (ULONGLONG)W32kBitmapBitsStride(Bitmap) * (ULONG)Bitmap->Info.bmHeight;

    ASSERT(Bitmap->Info.bmHeight > 0);
    return Size > MAXLONG ? 0 : (LONG)Size;
}

LONG
APIENTRY
NtGdiGetBitmapBits(
    _In_ HBITMAP Handle,
    _In_ LONG Count,
    _Out_writes_bytes_opt_(Count) PVOID Bits)
{
    PW32K_BITMAP Bitmap;
    SURFOBJ *Surface;
    PUCHAR Target, Source;
    ULONG Stride;
    LONG Size, Copied, Chunk;

    Bitmap = W32kReferenceBitmapBits(Handle);
    if (Bitmap == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }

    Size = W32kBitmapBitsSize(Bitmap);
    if (Bits == NULL || Size == 0)
    {
        W32kDereferenceGdiObject(Bitmap);
        return Size;
    }
    if (Count < 0 || Count > Size)
        Count = Size;

    Surface = &Bitmap->Surface.SurfObj;
    Stride = W32kBitmapBitsStride(Bitmap);
    ASSERT(Stride <= (ULONG)(Surface->lDelta < 0 ? -Surface->lDelta : Surface->lDelta));
    Target = Bits;
    Source = Surface->pvScan0;
    _SEH2_TRY
    {
        ProbeForWrite(Target, (SIZE_T)Count, 1);
        for (Copied = 0; Copied < Count; Copied += Chunk)
        {
            Chunk = min(Count - Copied, (LONG)Stride);
            RtlCopyMemory(Target + Copied, Source, Chunk);
            Source += Surface->lDelta;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Count = 0;
    }
    _SEH2_END;

    W32kDereferenceGdiObject(Bitmap);
    return Count;
}

LONG
APIENTRY
NtGdiSetBitmapBits(
    _In_ HBITMAP Handle,
    _In_ LONG Count,
    _In_reads_bytes_(Count) PVOID Bits)
{
    PW32K_BITMAP Bitmap;
    SURFOBJ *Surface;
    PUCHAR Target, Source;
    ULONG Stride;
    LONG Size, Copied, Chunk;
    RECTL Written;

    if (Bits == NULL)
        return 0;
    Bitmap = W32kReferenceBitmapBits(Handle);
    if (Bitmap == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }

    if (Count < 0)
        Count = Count == MINLONG ? MAXLONG : -Count;
    Size = W32kBitmapBitsSize(Bitmap);
    if (Count > Size)
        Count = Size;

    Surface = &Bitmap->Surface.SurfObj;
    Stride = W32kBitmapBitsStride(Bitmap);
    ASSERT(Stride <= (ULONG)(Surface->lDelta < 0 ? -Surface->lDelta : Surface->lDelta));
    Target = Surface->pvScan0;
    Source = Bits;
    /* FIXME: a byte count ending inside a pixel writes that pixel's leading bytes */
    _SEH2_TRY
    {
        ProbeForRead(Source, (SIZE_T)Count, 1);
        for (Copied = 0; Copied < Count; Copied += Chunk)
        {
            Chunk = min(Count - Copied, (LONG)Stride);
            RtlCopyMemory(Target, Source + Copied, Chunk);
            Target += Surface->lDelta;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        /* The count of an unreadable buffer comes back as if it had been copied */
        NOTHING;
    }
    _SEH2_END;
    Surface->iUniq++;
    if (Count > 0)
    {
        Written.left = 0;
        Written.top = 0;
        Written.right = Bitmap->Info.bmWidth;
        Written.bottom = (Count - 1) / (LONG)Stride + 1;
        ASSERT(Written.bottom <= Bitmap->Info.bmHeight);
        W32kCompositionSurfaceDrawn(Surface, &Written);
    }

    W32kDereferenceGdiObject(Bitmap);
    return Count;
}

BOOL
APIENTRY
NtGdiMonoBitmap(
    _In_ HBITMAP Handle)
{
    PW32K_BITMAP Bitmap;
    BOOL Result;

    Bitmap = W32kReferenceBitmapInfo(Handle);
    if (Bitmap == NULL)
        return FALSE;
    /* FIXME: a 1 bpp DIB section whose colour table is not black and white counts as monochrome */
    Result = Bitmap->Info.bmBitsPixel == 1 && Bitmap->Info.bmPlanes == 1;
    W32kDereferenceGdiObject(Bitmap);
    return Result;
}

HDC
APIENTRY
NtGdiGetDCforBitmap(
    _In_ HBITMAP Handle)
{
    PW32K_BITMAP Bitmap;
    HDC Result;

    Bitmap = W32kReferenceBitmapInfo(Handle);
    if (Bitmap == NULL)
        return NULL;
    Result = ReadPointerAcquire((PVOID *)&Bitmap->SelectedDc);
    W32kDereferenceGdiObject(Bitmap);
    return Result;
}

/* FIXME: the DPI scale values stand in until measured; LiberNT does not scale GDI output, so every DC and bitmap reports no scaling */
LONG
APIENTRY
NtGdiGetDCDpiScaleValue(
    _In_ HDC Handle)
{
    PW32K_DC Dc = W32kLockDc(Handle);

    if (Dc == NULL)
        return 0;
    W32kUnlockDc(Dc);
    return 0;
}

LONG
APIENTRY
NtGdiGetBitmapDpiScaleValue(
    _In_ HBITMAP Handle)
{
    PW32K_BITMAP Bitmap = W32kReferenceBitmapInfo(Handle);

    if (Bitmap == NULL)
        return 0;
    W32kDereferenceGdiObject(Bitmap);
    return 0;
}

HBITMAP
APIENTRY
NtGdiCreateSessionMappedDIBSection(
    _In_opt_ HDC Handle,
    _In_opt_ HANDLE Section,
    _In_ DWORD Offset,
    _In_reads_bytes_opt_(HeaderSize) LPBITMAPINFO Info,
    _In_ DWORD Usage,
    _In_ UINT HeaderSize,
    _In_ FLONG Flags,
    _In_ ULONG_PTR ColorSpace)
{
    /* FIXME: the bits are mapped in the calling process instead of session space */
    return W32kCreateDibSectionService(Handle, Section, Offset, Info, Usage, HeaderSize, Flags, ColorSpace, NULL, TRUE);
}

/* TODO: GDI rendering on DirectX surfaces through dxgkrnl; there is no bitmap backed by a DirectX surface yet */
HBITMAP
APIENTRY
NtGdiCreateBitmapFromDxSurface(
    _In_ HDC Handle,
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ DWORD Format,
    _In_opt_ HANDLE Surface)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Width);
    UNREFERENCED_PARAMETER(Height);
    UNREFERENCED_PARAMETER(Format);
    UNREFERENCED_PARAMETER(Surface);
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return NULL;
}

HBITMAP
APIENTRY
NtGdiCreateBitmapFromDxSurface2(
    _In_ HDC Handle,
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ DWORD Format,
    _In_ DWORD Subresource,
    _In_ BOOL NtHandle,
    _In_opt_ HANDLE Surface)
{
    UNREFERENCED_PARAMETER(Subresource);
    UNREFERENCED_PARAMETER(NtHandle);
    return NtGdiCreateBitmapFromDxSurface(Handle, Width, Height, Format, Surface);
}

BOOL
APIENTRY
NtGdiBeginGdiRendering(
    _In_ HBITMAP Handle,
    _In_ BOOL Discard,
    _In_ PVOID Device)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Discard);
    UNREFERENCED_PARAMETER(Device);
    return FALSE;
}

BOOL
APIENTRY
NtGdiEndGdiRendering(
    _In_ HBITMAP Handle,
    _In_ BOOL Discard,
    _Out_ BOOL *DeviceRemoved,
    _In_ PVOID Device)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Discard);
    UNREFERENCED_PARAMETER(DeviceRemoved);
    UNREFERENCED_PARAMETER(Device);
    return FALSE;
}

BOOL
APIENTRY
NtGdiDwmCreatedBitmapRemotingOutput(VOID)
{
    return FALSE;
}
