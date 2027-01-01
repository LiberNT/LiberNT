/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DIB sections keep their bits in the caller's address space, described by the header the caller passed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/bitmap.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

#define FAKE_BITMAP_HANDLE ((HANDLE)(ULONG_PTR)0x00050040)
#define FAKE_PALETTE_HANDLE ((HPALETTE)(ULONG_PTR)0x00080044)
#define FAKE_SECTION ((HANDLE)(ULONG_PTR)0x1234)
#define FAKE_SECURE ((HANDLE)(ULONG_PTR)0x5678)

static PW32K_BITMAP FakeBitmap;
static ULONG BitmapsCreated;
static ULONG HandlesDeleted;
static ULONG PaletteMode;
static ULONG PaletteCount;
static ULONG PaletteMasks[3];
static ULONG PaletteColors[256];
static ULONG PalettesCreated;
static ULONG PalettesDeleted;
static PVOID Allocated;
static SIZE_T AllocatedSize;
static ULONG Allocations;
static ULONG Frees;
static ULONG Maps;
static ULONG Unmaps;
static LARGE_INTEGER MapOffset;
static SIZE_T MapSize;
static UCHAR SectionView[0x30000];
static PVOID SecuredAddress;
static SIZE_T SecuredSize;
static ULONG Secures;
static ULONG Unsecures;
static BOOLEAN FailSecure;
static ULONG FakeProcess;
static W32K_GDI_OBJECT StockPalette[2];

PVOID NTAPI W32kCreateGdiObject(W32K_GDI_TYPE Type, SIZE_T Size, ULONG Flags, PHANDLE Handle)
{
    PW32K_GDI_OBJECT Object;

    (VOID)Flags;
    HOST_CHECK(Type == W32kGdiTypeBitmap);
    HOST_CHECK(Size == sizeof(W32K_BITMAP));
    HOST_CHECK(FakeBitmap == NULL);
    Object = calloc(1, Size);
    Object->Handle = FAKE_BITMAP_HANDLE;
    Object->References = 1;
    FakeBitmap = (PW32K_BITMAP)Object;
    BitmapsCreated++;
    *Handle = Object->Handle;
    return Object;
}

BOOLEAN NTAPI W32kDeleteGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    HOST_CHECK(Handle == FAKE_BITMAP_HANDLE);
    HOST_CHECK(Type == W32kGdiTypeBitmap);
    HandlesDeleted++;
    if (FakeBitmap->Palette != NULL)
        EngDeletePalette(FakeBitmap->Palette);
    FakeBitmap->Palette = NULL;
    return TRUE;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    PW32K_GDI_OBJECT Header = Object;

    HOST_CHECK(Header == &FakeBitmap->Surface.Header);
    HOST_CHECK(Header->References > 0);
    Header->References--;
}

PVOID NTAPI W32kGetStockGdiObject(ULONG Index)
{
    (VOID)Index;
    return StockPalette;
}

HPALETTE APIENTRY EngCreatePalette(ULONG Mode, ULONG Count, ULONG *Colors, FLONG Red, FLONG Green, FLONG Blue)
{
    PaletteMode = Mode;
    PaletteCount = Count;
    PaletteMasks[0] = Red;
    PaletteMasks[1] = Green;
    PaletteMasks[2] = Blue;
    if (Count != 0)
    {
        HOST_CHECK(Count <= RTL_NUMBER_OF(PaletteColors));
        memcpy(PaletteColors, Colors, Count * sizeof(ULONG));
    }
    PalettesCreated++;
    return FAKE_PALETTE_HANDLE;
}

BOOL APIENTRY EngDeletePalette(HPALETTE Palette)
{
    HOST_CHECK(Palette == FAKE_PALETTE_HANDLE);
    PalettesDeleted++;
    return TRUE;
}

PEPROCESS NTAPI IoGetCurrentProcess(VOID)
{
    return (PEPROCESS)&FakeProcess;
}

NTSTATUS NTAPI ZwAllocateVirtualMemory(HANDLE Process, PVOID *Base, ULONG_PTR ZeroBits, PSIZE_T Size, ULONG Type,
                                       ULONG Protect)
{
    HOST_CHECK(Process == NtCurrentProcess());
    HOST_CHECK(*Base == NULL);
    HOST_CHECK(ZeroBits == 0);
    HOST_CHECK(Type == (MEM_RESERVE | MEM_COMMIT));
    HOST_CHECK(Protect == PAGE_READWRITE);
    Allocated = calloc(1, *Size);
    AllocatedSize = *Size;
    Allocations++;
    *Base = Allocated;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwFreeVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG Type)
{
    HOST_CHECK(Process == NtCurrentProcess());
    HOST_CHECK(*Base == Allocated);
    HOST_CHECK(*Size == 0);
    HOST_CHECK(Type == MEM_RELEASE);
    free(Allocated);
    Allocated = NULL;
    Frees++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwMapViewOfSection(HANDLE Section, HANDLE Process, PVOID *Base, ULONG_PTR ZeroBits, SIZE_T CommitSize,
                                  PLARGE_INTEGER Offset, PSIZE_T ViewSize, SECTION_INHERIT Inherit, ULONG Type,
                                  ULONG Protect)
{
    HOST_CHECK(Section == FAKE_SECTION);
    HOST_CHECK(Process == NtCurrentProcess());
    HOST_CHECK(*Base == NULL);
    HOST_CHECK(ZeroBits == 0 && CommitSize == 0 && Type == 0);
    HOST_CHECK(Inherit == ViewShare);
    HOST_CHECK(Protect == PAGE_READWRITE);
    MapOffset = *Offset;
    MapSize = *ViewSize;
    Maps++;
    *Base = SectionView;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwUnmapViewOfSection(HANDLE Process, PVOID Base)
{
    HOST_CHECK(Process == NtCurrentProcess());
    HOST_CHECK(Base == SectionView);
    Unmaps++;
    return STATUS_SUCCESS;
}

HANDLE NTAPI MmSecureVirtualMemory(PVOID Address, SIZE_T Size, ULONG Mode)
{
    HOST_CHECK(Mode == PAGE_READWRITE);
    SecuredAddress = Address;
    SecuredSize = Size;
    Secures++;
    return FailSecure ? NULL : FAKE_SECURE;
}

VOID NTAPI MmUnsecureVirtualMemory(HANDLE Secure)
{
    HOST_CHECK(Secure == FAKE_SECURE);
    Unsecures++;
}

PW32K_DC W32kLockDc(HDC Handle)
{
    (VOID)Handle;
    return NULL;
}

VOID W32kUnlockDc(PW32K_DC Dc)
{
    (VOID)Dc;
}

PW32K_PALETTE NTAPI W32kEngReferencePalette(HPALETTE Palette)
{
    (VOID)Palette;
    return NULL;
}

PW32K_BITMAP W32kReferenceBitmap(HBITMAP Handle)
{
    if (FakeBitmap == NULL || FakeBitmap->Surface.Header.Handle != Handle)
        return NULL;
    FakeBitmap->Surface.Header.References++;
    return FakeBitmap;
}

PW32K_BITMAP W32kReferenceBitmapBits(HBITMAP Handle) { return W32kReferenceBitmap(Handle); }
PW32K_BITMAP W32kReferenceBitmapInfo(HBITMAP Handle) { return W32kReferenceBitmap(Handle); }
VOID W32kCompositionSurfaceDrawn(SURFOBJ *Surface, const RECTL *Drawn) { (VOID)Surface; (VOID)Drawn; }

HBITMAP APIENTRY NtGdiCreateBitmap(INT Width, INT Height, UINT Planes, UINT BitsPerPixel, PBYTE Bits)
{
    (VOID)Width;
    (VOID)Height;
    (VOID)Planes;
    (VOID)BitsPerPixel;
    (VOID)Bits;
    return NULL;
}

VOID NTAPI W32kSetLastError(ULONG Error) { (VOID)Error; }

static
VOID
Reset(VOID)
{
    free(FakeBitmap);
    FakeBitmap = NULL;
    BitmapsCreated = HandlesDeleted = PalettesCreated = PalettesDeleted = 0;
    PaletteMode = PaletteCount = 0;
    memset(PaletteMasks, 0, sizeof(PaletteMasks));
    free(Allocated);
    Allocated = NULL;
    AllocatedSize = 0;
    Allocations = Frees = Maps = Unmaps = Secures = Unsecures = 0;
    SecuredAddress = NULL;
    SecuredSize = 0;
    FailSecure = FALSE;
}

static
VOID
FillHeader(
    _Out_ PBITMAPINFOHEADER Header,
    _In_ LONG Width,
    _In_ LONG Height,
    _In_ WORD BitCount,
    _In_ DWORD Compression)
{
    memset(Header, 0, sizeof(*Header));
    Header->biSize = sizeof(*Header);
    Header->biWidth = Width;
    Header->biHeight = Height;
    Header->biPlanes = 1;
    Header->biBitCount = BitCount;
    Header->biCompression = Compression;
}

static
HBITMAP
CreateDibSection(
    _In_opt_ HANDLE Section,
    _In_ DWORD Offset,
    _In_ const BITMAPINFO *Info,
    _In_ UINT Usage,
    _Out_opt_ PVOID *Bits)
{
    ULONG HeaderSize;

    if (!NT_SUCCESS(W32kDibInfoBytes(Info, Usage, &HeaderSize)))
        HeaderSize = 0;
    return NtGdiCreateDIBSection(NULL, Section, Offset, Info, Usage, HeaderSize, 0, 0, Bits);
}

static
VOID
TestTopDownCompositorSurface(VOID)
{
    BITMAPINFO Info;
    PVOID Bits = (PVOID)(ULONG_PTR)1;
    HBITMAP Bitmap;
    SURFOBJ *Surface;

    Reset();
    FillHeader(&Info.bmiHeader, 640, -480, 32, BI_RGB);
    Bitmap = CreateDibSection(NULL, 0, &Info, DIB_RGB_COLORS, &Bits);
    HOST_CHECK_MSG(Bitmap == (HBITMAP)FAKE_BITMAP_HANDLE, "a 32 bpp top-down BI_RGB DIB section is created");
    if (Bitmap == NULL)
        return;
    Surface = &FakeBitmap->Surface.SurfObj;
    HOST_CHECK_MSG(Bits == Allocated, "the bits are returned to the caller");
    HOST_CHECK(AllocatedSize == 640 * 480 * 4);
    HOST_CHECK(Secures == 1 && SecuredAddress == Allocated && SecuredSize == 640 * 480 * 4);
    HOST_CHECK(Surface->iBitmapFormat == BMF_32BPP);
    HOST_CHECK(Surface->fjBitmap == BMF_TOPDOWN);
    HOST_CHECK(Surface->pvScan0 == Allocated && Surface->pvBits == Allocated);
    HOST_CHECK(Surface->lDelta == 640 * 4);
    HOST_CHECK(Surface->sizlBitmap.cx == 640 && Surface->sizlBitmap.cy == 480);
    HOST_CHECK(Surface->cjBits == 640 * 480 * 4);
    HOST_CHECK(PaletteMode == PAL_BGR);
    HOST_CHECK(FakeBitmap->Palette == FAKE_PALETTE_HANDLE);
    HOST_CHECK(FakeBitmap->Dib.Present);
    HOST_CHECK(FakeBitmap->Dib.Header.biHeight == -480);
    HOST_CHECK(FakeBitmap->Dib.Header.biSizeImage == 640 * 480 * 4);
    HOST_CHECK(FakeBitmap->Info.bmWidthBytes == 640 * 4 && FakeBitmap->Info.bmHeight == 480);
    HOST_CHECK(FakeBitmap->Info.bmBits == Allocated);
    HOST_CHECK(FakeBitmap->Surface.Header.References == 0);

    W32kFreeDibBits(FakeBitmap);
    HOST_CHECK_MSG(Unsecures == 1 && Frees == 1, "freeing the DIB unsecures and releases the caller's bits");
    HOST_CHECK(FakeBitmap->Dib.Process == NULL && FakeBitmap->Dib.Bits == NULL);
}

static
VOID
TestBottomUpRows(VOID)
{
    BITMAPINFO Info;
    PVOID Bits = NULL;
    HBITMAP Bitmap;
    SURFOBJ *Surface;

    Reset();
    FillHeader(&Info.bmiHeader, 3, 5, 24, BI_RGB);
    Bitmap = CreateDibSection(NULL, 0, &Info, DIB_RGB_COLORS, &Bits);
    HOST_CHECK(Bitmap != NULL);
    if (Bitmap == NULL)
        return;
    Surface = &FakeBitmap->Surface.SurfObj;
    HOST_CHECK(AllocatedSize == 12 * 5);
    HOST_CHECK_MSG(Surface->lDelta == -12, "a bottom-up DIB walks its rows backwards");
    HOST_CHECK(Surface->pvScan0 == (PUCHAR)Allocated + 4 * 12);
    HOST_CHECK(Surface->fjBitmap == 0);
}

static
VOID
TestSixteenBitsIsFiveFiveFive(VOID)
{
    BITMAPINFO Info;
    PVOID Bits = NULL;
    HBITMAP Bitmap;

    Reset();
    FillHeader(&Info.bmiHeader, 4, 4, 16, BI_RGB);
    Bitmap = CreateDibSection(NULL, 0, &Info, DIB_RGB_COLORS, &Bits);
    HOST_CHECK(Bitmap != NULL);
    if (Bitmap == NULL)
        return;
    HOST_CHECK_MSG(PaletteMode == PAL_BITFIELDS, "16 bpp BI_RGB gets bitfield masks");
    HOST_CHECK(PaletteMasks[0] == 0x7C00 && PaletteMasks[1] == 0x03E0 && PaletteMasks[2] == 0x001F);
    HOST_CHECK(FakeBitmap->Dib.Header.biCompression == BI_BITFIELDS);
    HOST_CHECK(FakeBitmap->Dib.Bitfields[0] == 0x7C00);
}

static
VOID
TestIndexedColorTable(VOID)
{
    struct
    {
        BITMAPINFOHEADER Header;
        RGBQUAD Colors[2];
    } Info;
    PVOID Bits = NULL;
    HBITMAP Bitmap;

    Reset();
    FillHeader(&Info.Header, 8, 8, 1, BI_RGB);
    Info.Colors[0] = (RGBQUAD){ 0x10, 0x20, 0x30, 0 };
    Info.Colors[1] = (RGBQUAD){ 0xF0, 0xE0, 0xD0, 0 };
    Bitmap = CreateDibSection(NULL, 0, (PBITMAPINFO)&Info, DIB_RGB_COLORS, &Bits);
    HOST_CHECK(Bitmap != NULL);
    if (Bitmap == NULL)
        return;
    HOST_CHECK(PaletteMode == PAL_INDEXED && PaletteCount == 2);
    HOST_CHECK_MSG(PaletteColors[0] == RGB(0x30, 0x20, 0x10), "the color table becomes the bitmap palette");
    HOST_CHECK(PaletteColors[1] == RGB(0xD0, 0xE0, 0xF0));
    HOST_CHECK(FakeBitmap->Surface.SurfObj.iBitmapFormat == BMF_1BPP);
}

static
VOID
TestRejectedHeaders(VOID)
{
    struct
    {
        BITMAPINFOHEADER Header;
        DWORD Masks[3];
    } Info;
    PVOID Bits = (PVOID)(ULONG_PTR)1;

    Reset();
    FillHeader(&Info.Header, 4, 4, 32, BI_BITFIELDS);
    Info.Masks[0] = 0xFF0000;
    Info.Masks[1] = 0x00FF00;
    Info.Masks[2] = 0x0000FF;
    HOST_CHECK_MSG(CreateDibSection(NULL, 0, (PBITMAPINFO)&Info, DIB_PAL_COLORS, &Bits) == NULL,
                   "bitfields cannot be palette indices");
    HOST_CHECK_MSG(Bits == (PVOID)(ULONG_PTR)1, "a refused DIB section changes the bits pointer");
    HOST_CHECK(CreateDibSection(NULL, 0, (PBITMAPINFO)&Info, 3, NULL) == NULL);
    Info.Masks[1] = 0;
    HOST_CHECK(CreateDibSection(NULL, 0, (PBITMAPINFO)&Info, DIB_RGB_COLORS, NULL) == NULL);
    FillHeader(&Info.Header, 0, 4, 32, BI_RGB);
    HOST_CHECK(CreateDibSection(NULL, 0, (PBITMAPINFO)&Info, DIB_RGB_COLORS, NULL) == NULL);
    FillHeader(&Info.Header, 4, 4, 8, BI_RLE8);
    Info.Header.biSizeImage = 16;
    HOST_CHECK(CreateDibSection(NULL, 0, (PBITMAPINFO)&Info, DIB_RGB_COLORS, NULL) == NULL);
    HOST_CHECK_MSG(BitmapsCreated == 0 && Allocations == 0, "a rejected header creates nothing");
}

static
VOID
TestSecureFailureCleansUp(VOID)
{
    BITMAPINFO Info;
    PVOID Bits = (PVOID)(ULONG_PTR)1;

    Reset();
    FailSecure = TRUE;
    FillHeader(&Info.bmiHeader, 16, 16, 32, BI_RGB);
    HOST_CHECK(CreateDibSection(NULL, 0, &Info, DIB_RGB_COLORS, &Bits) == NULL);
    HOST_CHECK_MSG(Bits == (PVOID)(ULONG_PTR)1, "a failed DIB section changes the bits pointer");
    HOST_CHECK_MSG(Allocations == 1 && Frees == 1, "the bits are released when they cannot be secured");
    HOST_CHECK(HandlesDeleted == 1 && PalettesDeleted == 1);
    HOST_CHECK(FakeBitmap->Surface.Header.References == 0);
    HOST_CHECK(Unsecures == 0);
}

static
VOID
TestSectionOffset(VOID)
{
    BITMAPINFO Info;
    PVOID Bits = NULL;
    HBITMAP Bitmap;

    Reset();
    FillHeader(&Info.bmiHeader, 8, -8, 32, BI_RGB);
    Bitmap = CreateDibSection(FAKE_SECTION, 0x10010, &Info, DIB_RGB_COLORS, &Bits);
    HOST_CHECK(Bitmap != NULL);
    if (Bitmap == NULL)
        return;
    HOST_CHECK_MSG(MapOffset.QuadPart == 0x10000, "the view starts at the allocation granularity below the offset");
    HOST_CHECK(MapSize == 8 * 8 * 4 + 0x10);
    HOST_CHECK(Bits == SectionView + 0x10);
    HOST_CHECK(FakeBitmap->Dib.Section == FAKE_SECTION && FakeBitmap->Dib.Offset == 0x10010);
    HOST_CHECK(Allocations == 0);
    W32kFreeDibBits(FakeBitmap);
    HOST_CHECK(Unmaps == 1 && Frees == 0 && Unsecures == 1);
}

static
VOID
TestBitmapBitsAreTopDownWordRows(VOID)
{
    BITMAPINFO Info;
    PVOID Bits = NULL;
    HBITMAP Bitmap;
    PUCHAR Memory;
    UCHAR Buffer[32];
    ULONG Index, Uniq;

    Reset();
    FillHeader(&Info.bmiHeader, 3, 2, 24, BI_RGB);
    Bitmap = CreateDibSection(NULL, 0, &Info, DIB_RGB_COLORS, &Bits);
    HOST_CHECK(Bitmap != NULL);
    if (Bitmap == NULL)
        return;
    Memory = Allocated;
    for (Index = 0; Index < 24; Index++)
        Memory[Index] = (UCHAR)(0x10 + Index);

    HOST_CHECK_MSG(NtGdiGetBitmapBits(Bitmap, 0, NULL) == 20, "two rows of 9 bytes padded to a WORD each");
    memset(Buffer, 0xEE, sizeof(Buffer));
    HOST_CHECK(NtGdiGetBitmapBits(Bitmap, sizeof(Buffer), Buffer) == 20);
    HOST_CHECK_MSG(Buffer[0] == 0x1C && Buffer[9] == 0x25, "the first row returned is the top row, stored last");
    HOST_CHECK(Buffer[10] == 0x10 && Buffer[19] == 0x19);
    HOST_CHECK(Buffer[20] == 0xEE);
    memset(Buffer, 0xEE, sizeof(Buffer));
    HOST_CHECK(NtGdiGetBitmapBits(Bitmap, 15, Buffer) == 15);
    HOST_CHECK(Buffer[14] == 0x14 && Buffer[15] == 0xEE);
    HOST_CHECK(NtGdiGetBitmapBits(Bitmap, -1, Buffer) == 20);
    HOST_CHECK(NtGdiGetBitmapBits(NULL, 20, Buffer) == 0);

    Uniq = FakeBitmap->Surface.SurfObj.iUniq;
    memset(Buffer, 0xAA, sizeof(Buffer));
    HOST_CHECK(NtGdiSetBitmapBits(Bitmap, -10, Buffer) == 10);
    HOST_CHECK_MSG(Memory[12] == 0xAA && Memory[21] == 0xAA, "the first row written is the top row");
    HOST_CHECK(Memory[22] == 0x26 && Memory[11] == 0x1B && Memory[0] == 0x10);
    HOST_CHECK(FakeBitmap->Surface.SurfObj.iUniq == Uniq + 1);
    HOST_CHECK(NtGdiSetBitmapBits(Bitmap, 100, Buffer) == 20);
    HOST_CHECK(Memory[9] == 0xAA && Memory[10] == 0x1A);
    HOST_CHECK(NtGdiSetBitmapBits(Bitmap, 10, NULL) == 0);
}

int main(void)
{
    TestTopDownCompositorSurface();
    TestBottomUpRows();
    TestSixteenBitsIsFiveFiveFive();
    TestIndexedColorTable();
    TestRejectedHeaders();
    TestSecureFailureCleansUp();
    TestSectionOffset();
    TestBitmapBitsAreTopDownWordRows();
    Reset();
    return HOST_CHECK_DONE();
}
