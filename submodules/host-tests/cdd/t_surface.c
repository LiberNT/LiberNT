/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The primary surface of the canonical display driver and the scan-out mappings it holds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/cdd/surface.c"
#include <winerror.h>
#include <hostrt.h>

#define WIDTH 64
#define HEIGHT 16
#define STRIDE (WIDTH * 4)
#define COMMITTED_STRIDE (STRIDE + 64)

static UCHAR FrameA[COMMITTED_STRIDE * HEIGHT];
static UCHAR FrameB[COMMITTED_STRIDE * HEIGHT];
static PVOID MapBase;
static ULONG MapLength;
static LONG MappedA, MappedB;
static BOOL SetFails, MapFails, QueryFails, CreateFails, AssociateFails, ModifyFails, SourceFails, SourceWithoutBits;
static ULONG CommittedWidth, CommittedStride, Requests, SourceEnables, SourceDisables, Deleted;
static SIZEL CreatedSize;
static LONG CreatedStride;
static ULONG CreatedFormat;
static FLONG CreatedFlags, AssociatedHooks;
static PVOID CreatedBits, ModifiedBits;
static LONG ModifiedStride;

#define SURFACE ((HBITMAP)(ULONG_PTR)0x5000)

BOOL RcddSetMode(PRCDD_PDEV ppdev) { Requests++; return !SetFails; }
VOID APIENTRY EngUnlockSurface(SURFOBJ *Surface) { }

BOOL
RcddDxgkEnableSource(PRCDD_PDEV ppdev)
{
    SourceEnables++;
    if (SourceFails)
        return FALSE;
    ppdev->ScreenPtr = SourceWithoutBits ? NULL : FrameA;
    return TRUE;
}

VOID
RcddDxgkDisableSource(PRCDD_PDEV ppdev)
{
    SourceDisables++;
    ppdev->ScreenPtr = NULL;
}

HBITMAP APIENTRY
EngCreateBitmap(SIZEL Size, LONG Stride, ULONG Format, FLONG Flags, PVOID Bits)
{
    CreatedSize = Size;
    CreatedStride = Stride;
    CreatedFormat = Format;
    CreatedFlags = Flags;
    CreatedBits = Bits;
    return CreateFails ? NULL : SURFACE;
}

BOOL APIENTRY
EngAssociateSurface(HSURF Surface, HDEV Device, FLONG Hooks)
{
    HOST_CHECK(Surface == (HSURF)SURFACE);
    AssociatedHooks = Hooks;
    return !AssociateFails;
}

BOOL APIENTRY
EngDeleteSurface(HSURF Surface)
{
    HOST_CHECK(Surface == (HSURF)SURFACE);
    Deleted++;
    return TRUE;
}

BOOL APIENTRY
EngModifySurface(HSURF Surface, HDEV Device, FLONG Hooks, FLONG Flags, DHSURF Driver, VOID *Bits, LONG Stride, VOID *Reserved)
{
    HOST_CHECK(Surface == (HSURF)SURFACE && Hooks == RCDD_SURFACE_HOOKS);
    ModifiedBits = Bits;
    ModifiedStride = Stride;
    return !ModifyFails;
}

DWORD APIENTRY
EngDeviceIoControl(HANDLE Driver, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    *Returned = 0;
    switch (Code)
    {
        case IOCTL_VIDEO_MAP_VIDEO_MEMORY:
        {
            PVIDEO_MEMORY_INFORMATION Info = Out;

            HOST_CHECK(InSize == sizeof(VIDEO_MEMORY) && OutSize == sizeof(VIDEO_MEMORY_INFORMATION));
            HOST_CHECK(((PVIDEO_MEMORY)In)->RequestedVirtualAddress == NULL);
            if (MapFails)
                return ERROR_INVALID_PARAMETER;
            Info->FrameBufferBase = MapBase;
            Info->FrameBufferLength = MapLength;
            Info->VideoRamBase = MapBase;
            Info->VideoRamLength = MapLength;
            if (MapBase == FrameA)
                MappedA++;
            else
                MappedB++;
            *Returned = sizeof(*Info);
            return ERROR_SUCCESS;
        }

        case IOCTL_VIDEO_UNMAP_VIDEO_MEMORY:
        {
            PVOID Base = ((PVIDEO_MEMORY)In)->RequestedVirtualAddress;

            HOST_CHECK(InSize == sizeof(VIDEO_MEMORY));
            HOST_CHECK_MSG(Base == FrameA || Base == FrameB, "an unmapping of %p", Base);
            if (Base == FrameA)
                MappedA--;
            else
                MappedB--;
            return ERROR_SUCCESS;
        }

        case IOCTL_VIDEO_SET_CURRENT_MODE:
            HOST_CHECK(InSize == sizeof(ULONG));
            Requests++;
            return SetFails ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS;

        case IOCTL_VIDEO_QUERY_CURRENT_MODE:
        {
            PVIDEO_MODE_INFORMATION Mode = Out;

            HOST_CHECK(OutSize == sizeof(*Mode));
            if (QueryFails)
                return ERROR_INVALID_PARAMETER;
            Mode->Length = sizeof(*Mode);
            Mode->VisScreenWidth = CommittedWidth;
            Mode->VisScreenHeight = HEIGHT;
            Mode->ScreenStride = CommittedStride;
            *Returned = sizeof(*Mode);
            return ERROR_SUCCESS;
        }
    }
    HostFail("unexpected request %#x", Code);
    return ERROR_INVALID_FUNCTION;
}

static RCDD_PDEV Pdev;

static VOID
Reset(VOID)
{
    RtlZeroMemory(&Pdev, sizeof(Pdev));
    KeInitializeMutex(&Pdev.CaptureMutex, 0);
    Pdev.ScreenWidth = WIDTH;
    Pdev.ScreenHeight = HEIGHT;
    Pdev.ScreenDelta = STRIDE;
    Pdev.BitsPerPixel = 32;
    Pdev.hDevEng = (HDEV)(ULONG_PTR)0x77;
    MapBase = FrameA;
    MapLength = sizeof(FrameA);
    MappedA = MappedB = 0;
    SetFails = MapFails = QueryFails = CreateFails = AssociateFails = ModifyFails = SourceFails = SourceWithoutBits = FALSE;
    CommittedWidth = WIDTH;
    CommittedStride = COMMITTED_STRIDE;
    Requests = SourceEnables = SourceDisables = Deleted = 0;
    CreatedBits = ModifiedBits = NULL;
}

static VOID
CheckRefused(const char *Case, ULONG Deletes)
{
    HSURF Surface = RcddEnableSurface((DHPDEV)&Pdev);

    HOST_CHECK_MSG(Surface == NULL, "%s: a surface is made", Case);
    HOST_CHECK_MSG(Pdev.hSurfEng == NULL && Pdev.ScreenPtr == NULL, "%s: the PDEV keeps a surface or a scan-out", Case);
    HOST_CHECK_MSG(MappedA == 0 && MappedB == 0, "%s: %d mappings stay", Case, MappedA + MappedB);
    HOST_CHECK_MSG(Deleted == Deletes, "%s: %u surfaces deleted, expected %u", Case, Deleted, Deletes);
}

static VOID
CheckBridge(VOID)
{
    HSURF Surface;

    Reset();
    Surface = RcddEnableSurface((DHPDEV)&Pdev);
    HOST_CHECK(Surface == (HSURF)SURFACE && Pdev.hSurfEng == Surface);
    HOST_CHECK(Requests == 1 && MappedA == 1 && Pdev.ScreenPtr == FrameA);
    HOST_CHECK_MSG(Pdev.ScreenDelta == COMMITTED_STRIDE && CreatedStride == COMMITTED_STRIDE, "the committed stride %u is drawn with",
                   (ULONG)CreatedStride);
    HOST_CHECK(CreatedSize.cx == WIDTH && CreatedSize.cy == HEIGHT);
    HOST_CHECK(CreatedFormat == BMF_32BPP && CreatedFlags == BMF_TOPDOWN && CreatedBits == FrameA);
    HOST_CHECK(AssociatedHooks == RCDD_SURFACE_HOOKS);

    RcddDisableSurface((DHPDEV)&Pdev);
    HOST_CHECK(Deleted == 1 && MappedA == 0 && Pdev.ScreenPtr == NULL && Pdev.hSurfEng == NULL);

    Reset();
    QueryFails = TRUE;
    HOST_CHECK(RcddEnableSurface((DHPDEV)&Pdev) == (HSURF)SURFACE);
    HOST_CHECK_MSG(Pdev.ScreenDelta == STRIDE, "a device that does not give its mode keeps the stride of the list");
    RcddDisableSurface((DHPDEV)&Pdev);
    HOST_CHECK(MappedA == 0);

    Reset();
    CommittedStride = 0;
    HOST_CHECK(RcddEnableSurface((DHPDEV)&Pdev) == (HSURF)SURFACE && Pdev.ScreenDelta == STRIDE);
    RcddDisableSurface((DHPDEV)&Pdev);

    Reset();
    SetFails = TRUE;
    CheckRefused("the mode is refused", 0);
    Reset();
    MapFails = TRUE;
    CheckRefused("the scan-out is not mapped", 0);
    Reset();
    CommittedWidth = WIDTH * 2;
    CheckRefused("another size is committed", 0);
    Reset();
    MapLength = COMMITTED_STRIDE * HEIGHT - 1;
    CheckRefused("a scan-out too small", 0);
    Reset();
    CommittedStride = STRIDE - 4;
    CheckRefused("a stride shorter than a line", 0);
    Reset();
    CreateFails = TRUE;
    CheckRefused("no bitmap", 0);
    Reset();
    AssociateFails = TRUE;
    CheckRefused("the bitmap is not associated", 1);
    Reset();
    Pdev.BitsPerPixel = 16;
    CheckRefused("a 16 bpp mode", 0);
    HOST_CHECK(Requests == 0);
}

static VOID
CheckRemap(VOID)
{
    ULONG Index;

    Reset();
    HOST_CHECK(RcddEnableSurface((DHPDEV)&Pdev) == (HSURF)SURFACE);
    for (Index = 0; Index < sizeof(FrameA); Index++)
        FrameA[Index] = (UCHAR)Index;
    RtlZeroMemory(FrameB, sizeof(FrameB));

    RcddRemapSurface(&Pdev);
    HOST_CHECK_MSG(MappedA == 1 && Pdev.ScreenPtr == FrameA && ModifiedBits == NULL,
                   "a scan-out that stays is mapped %d times", MappedA);

    MapBase = FrameB;
    ModifyFails = TRUE;
    RcddRemapSurface(&Pdev);
    HOST_CHECK_MSG(MappedA == 1 && MappedB == 0 && Pdev.ScreenPtr == FrameA, "a surface that cannot move stays on its scan-out");

    ModifyFails = FALSE;
    ModifiedBits = NULL;
    MapLength = COMMITTED_STRIDE * HEIGHT - 1;
    RcddRemapSurface(&Pdev);
    HOST_CHECK_MSG(MappedB == 0 && Pdev.ScreenPtr == FrameA && ModifiedBits == NULL, "a scan-out too small is not taken");

    MapLength = sizeof(FrameB);
    RcddRemapSurface(&Pdev);
    HOST_CHECK_MSG(MappedA == 0 && MappedB == 1 && Pdev.ScreenPtr == FrameB, "the surface follows its scan-out");
    HOST_CHECK(ModifiedBits == FrameB && ModifiedStride == COMMITTED_STRIDE);
    HOST_CHECK_MSG(RtlCompareMemory(FrameA, FrameB, sizeof(FrameA)) == sizeof(FrameA), "the pixels move with the surface");

    RcddDisableSurface((DHPDEV)&Pdev);
    HOST_CHECK(MappedA == 0 && MappedB == 0);
    RcddRemapSurface(&Pdev);
    HOST_CHECK_MSG(MappedA == 0 && MappedB == 0, "a disabled surface is not mapped again");
}

static VOID
CheckHandOver(VOID)
{
    Reset();
    Pdev.DxgkAdapter = (struct _RCDD_DXGK_ADAPTER *)&Pdev;
    HOST_CHECK(RcddEnableSurface((DHPDEV)&Pdev) == (HSURF)SURFACE);
    HOST_CHECK(SourceEnables == 1 && CreatedBits == FrameA && CreatedStride == STRIDE && Requests == 0);
    RcddRemapSurface(&Pdev);
    HOST_CHECK(MappedA == 0 && ModifiedBits == NULL);
    RcddDisableSurface((DHPDEV)&Pdev);
    HOST_CHECK(SourceDisables == 1 && Deleted == 1 && MappedA == 0);

    Reset();
    Pdev.DxgkAdapter = (struct _RCDD_DXGK_ADAPTER *)&Pdev;
    SourceWithoutBits = TRUE;
    CheckRefused("a source without a primary", 0);
    HOST_CHECK(SourceDisables == 1);

    Reset();
    Pdev.DxgkAdapter = (struct _RCDD_DXGK_ADAPTER *)&Pdev;
    AssociateFails = TRUE;
    CheckRefused("a source whose bitmap is not associated", 1);
    HOST_CHECK(SourceDisables == 1);

    Reset();
    Pdev.DxgkAdapter = (struct _RCDD_DXGK_ADAPTER *)&Pdev;
    SourceFails = TRUE;
    CheckRefused("a source that is not enabled", 0);
    HOST_CHECK(SourceDisables == 0);
}

int
main(void)
{
    CheckBridge();
    CheckRemap();
    CheckHandOver();
    return HOST_CHECK_DONE();
}
