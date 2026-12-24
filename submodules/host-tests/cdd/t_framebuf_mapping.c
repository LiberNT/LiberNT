/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The framebuffer driver refuses a mapping smaller than its mode and gives the mapping back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <winerror.h>
#include "subsystems/win/win32k/drivers/displays/framebuf/surface.c"
#include <hostrt.h>

#define WIDTH 64
#define HEIGHT 16
#define BYTES (WIDTH * HEIGHT * 4)

static ULONG MappedLength, ReturnedLength, Maps, Unmaps, Bitmaps, Locks;
static BOOL NoBase, NoBitmap, NoAssociation;
static PUCHAR Memory;
static UCHAR ShadowBits[BYTES];
static SURFOBJ Shadow;

BOOL APIENTRY IntSetPalette(DHPDEV dhpdev, PPALETTEENTRY Entries, ULONG Start, ULONG Count) { return TRUE; }

DWORD APIENTRY
EngDeviceIoControl(HANDLE Driver, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    PVIDEO_MEMORY_INFORMATION Information = Out;

    *Returned = 0;
    switch (Code)
    {
        case IOCTL_VIDEO_SET_CURRENT_MODE:
            return ERROR_SUCCESS;

        case IOCTL_VIDEO_MAP_VIDEO_MEMORY:
            HOST_CHECK(OutSize == sizeof(*Information));
            Maps++;
            Information->VideoRamBase = Information->FrameBufferBase = NoBase ? NULL : Memory;
            Information->VideoRamLength = Information->FrameBufferLength = MappedLength;
            *Returned = ReturnedLength;
            return ERROR_SUCCESS;

        case IOCTL_VIDEO_UNMAP_VIDEO_MEMORY:
            HOST_CHECK(((PVIDEO_MEMORY)In)->RequestedVirtualAddress == Memory);
            Unmaps++;
            return ERROR_SUCCESS;
    }
    HOST_CHECK(FALSE);
    return ERROR_INVALID_FUNCTION;
}

HBITMAP APIENTRY
EngCreateBitmap(SIZEL Size, LONG Delta, ULONG Format, FLONG Flags, PVOID Bits)
{
    HOST_CHECK(Size.cx == WIDTH && Size.cy == HEIGHT);
    if (NoBitmap)
        return NULL;
    Bitmaps++;
    return (HBITMAP)(ULONG_PTR)1;
}

HSURF APIENTRY
EngCreateDeviceSurface(DHSURF dhsurf, SIZEL Size, ULONG Format)
{
    Bitmaps++;
    return (HSURF)(ULONG_PTR)2;
}

BOOL APIENTRY EngDeleteSurface(HSURF hsurf) { Bitmaps--; return TRUE; }
BOOL APIENTRY EngAssociateSurface(HSURF hsurf, HDEV hdev, FLONG Hooks) { return !NoAssociation; }
SURFOBJ *APIENTRY EngLockSurface(HSURF hsurf) { Locks++; Shadow.pvScan0 = ShadowBits; return &Shadow; }
VOID APIENTRY EngUnlockSurface(SURFOBJ *pso) { Locks--; }

BOOL APIENTRY
EngModifySurface(HSURF hsurf, HDEV hdev, FLONG Hooks, FLONG Flags, DHSURF dhsurf, PVOID Scan0, LONG Delta, PVOID Reserved)
{
    return TRUE;
}

static VOID
Enable(const char *Case, ULONG Bits, ULONG Length, ULONG Returned, BOOL Expected)
{
    static PDEV Pdev;
    HSURF Surface;

    RtlZeroMemory(&Pdev, sizeof(Pdev));
    Pdev.ScreenWidth = WIDTH;
    Pdev.ScreenHeight = HEIGHT;
    Pdev.ScreenDelta = WIDTH * 4;
    Pdev.BitsPerPixel = Bits;
    MappedLength = Length;
    ReturnedLength = Returned;
    Maps = Unmaps = Bitmaps = Locks = 0;
    RtlFillMemory(ShadowBits, sizeof(ShadowBits), 0);
    Memory = ExAllocatePoolZero(NonPagedPool, BYTES, 'tseT');
    RtlFillMemory(Memory, BYTES, 0x5a);
    Surface = DrvEnableSurface((DHPDEV)&Pdev);
    HOST_CHECK_MSG(Maps == 1, "%s: %u mappings", Case, Maps);
    HOST_CHECK_MSG((Surface != NULL) == Expected, "%s: surface %p", Case, Surface);
    HOST_CHECK_MSG(ShadowBits[BYTES - 1] == (Expected ? 0x5a : 0), "%s: the last byte read is %x", Case, ShadowBits[BYTES - 1]);
    if (Surface != NULL)
    {
        HOST_CHECK_MSG(Unmaps == 0, "%s: %u unmaps while enabled", Case, Unmaps);
        DrvDisableSurface((DHPDEV)&Pdev);
    }
    else
    {
        HOST_CHECK_MSG(Pdev.ScreenPtr == NULL, "%s: the refused mapping is still in the device", Case);
    }
    HOST_CHECK_MSG(Unmaps == (NoBase ? 0 : 1), "%s: %u unmaps", Case, Unmaps);
    HOST_CHECK_MSG(Bitmaps == 0 && Locks == 0, "%s: %u surfaces and %u locks left", Case, Bitmaps, Locks);
    ExFreePool(Memory);
}

int
main(void)
{
    Enable("whole mode", 32, BYTES, sizeof(VIDEO_MEMORY_INFORMATION), TRUE);
    Enable("larger mapping", 32, BYTES * 2, sizeof(VIDEO_MEMORY_INFORMATION), TRUE);
    Enable("one byte short", 32, BYTES - 1, sizeof(VIDEO_MEMORY_INFORMATION), FALSE);
    Enable("smaller mode", 32, BYTES / 2, sizeof(VIDEO_MEMORY_INFORMATION), FALSE);
    Enable("no size", 32, 0, sizeof(VIDEO_MEMORY_INFORMATION), FALSE);
    Enable("nothing returned", 32, BYTES, 0, FALSE);
    Enable("unknown depth", 12, BYTES, sizeof(VIDEO_MEMORY_INFORMATION), FALSE);
    NoBase = TRUE;
    Enable("no address", 32, BYTES, sizeof(VIDEO_MEMORY_INFORMATION), FALSE);
    NoBase = FALSE;
    NoBitmap = TRUE;
    Enable("no bitmap", 32, BYTES, sizeof(VIDEO_MEMORY_INFORMATION), FALSE);
    NoBitmap = FALSE;
    NoAssociation = TRUE;
    Enable("no association", 32, BYTES, sizeof(VIDEO_MEMORY_INFORMATION), FALSE);
    return HOST_CHECK_DONE();
}
