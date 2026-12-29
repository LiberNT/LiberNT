/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A redirection bitmap is marked as video memory exactly when its allocation is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "subsystems/win/win32k/drivers/displays/cdd/redirection.c"
#include <hostrt.h>

static ULONG TheBits[8 * 8];
static ULONG ReportedFlags, Destroys, Deletes;
static FLONG ModifiedSurface;
static LONG Held;

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { (void)Semaphore; Held++; }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { (void)Semaphore; Held--; }
PVOID APIENTRY EngAllocMem(ULONG Flags, ULONG Size, ULONG Tag) { (void)Flags; return ExAllocatePoolZero(PagedPool, Size, Tag); }
VOID APIENTRY EngFreeMem(PVOID Memory) { ExFreePool(Memory); }
HBITMAP APIENTRY EngCreateRedirectionDeviceBitmap(DHSURF dhsurf, SIZEL sizl, ULONG iFormatCompat)
{
    (void)dhsurf; (void)sizl;
    HOST_CHECK(iFormatCompat == BMF_32BPP);
    return (HBITMAP)(ULONG_PTR)0x1234;
}

BOOL APIENTRY
EngDeleteSurface(HSURF hsurf)
{
    HOST_CHECK(hsurf == (HSURF)(ULONG_PTR)0x1234);
    Deletes++;
    return TRUE;
}

BOOL APIENTRY
EngModifySurface(HSURF hsurf, HDEV hdev, FLONG flHooks, FLONG flSurface, DHSURF dhsurf,
                 PVOID pvScan0, LONG lDelta, PVOID pvReserved)
{
    (void)hdev; (void)flHooks; (void)dhsurf; (void)lDelta; (void)pvReserved;
    HOST_CHECK(hsurf == (HSURF)(ULONG_PTR)0x1234 && pvScan0 == TheBits);
    ModifiedSurface = flSurface;
    return TRUE;
}

DWORD APIENTRY
EngDeviceIoControl(HANDLE Driver, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    PDXGK_REDIRECTION_SURFACE_CREATE Create = Out;

    (void)Driver; (void)In; (void)InSize;
    *Returned = 0;
    switch (Code)
    {
        case IOCTL_VIDEO_DXGK_CREATE_REDIRECTION_SURFACE:
            HOST_CHECK(OutSize == sizeof(*Create) && Create->Flags == 0);
            Create->Flags = ReportedFlags;
            Create->Pitch = Create->Width * sizeof(ULONG);
            Create->AllocationBytes = sizeof(TheBits);
            Create->AllocationHandle = 0x40000040;
            Create->ResourceHandle = 0x40000002;
            Create->GlobalShare = 0x40000003;
            Create->CpuAddress = (ULONGLONG)(ULONG_PTR)TheBits;
            *Returned = sizeof(*Create);
            return 0;

        case IOCTL_VIDEO_DXGK_ASSOCIATE_REDIRECTION_SURFACE:
            return 0;

        case IOCTL_VIDEO_DXGK_DESTROY_REDIRECTION_SURFACE:
            Destroys++;
            return 0;
    }
    HOST_CHECK_MSG(FALSE, "unexpected IOCTL %x", (unsigned)Code);
    return 1;
}

static HBITMAP
CreateWith(PRCDD_PDEV ppdev, ULONG Flags)
{
    SIZEL Size = { 8, 8 };
    HANDLE Shared = NULL;
    HBITMAP Bitmap;

    ReportedFlags = Flags;
    ModifiedSurface = (FLONG)~0u;
    Bitmap = RcddCreateDeviceBitmapEx((DHPDEV)ppdev, Size, BMF_32BPP, CDBEX_REDIRECTION, NULL,
                                      DWM_DX_FORMAT_B8G8R8A8_UNORM,
#if (NTDDI_VERSION >= NTDDI_WIN8)
                                      0,
#endif
                                      &Shared);
    HOST_CHECK(Bitmap == NULL || Shared == (HANDLE)(ULONG_PTR)0x40000003);
    return Bitmap;
}

int main(void)
{
    RCDD_PDEV Pdev;

    RtlZeroMemory(&Pdev, sizeof(Pdev));
    InitializeListHead(&Pdev.RedirectionBitmapList);

    HOST_CHECK(CreateWith(&Pdev, 0) != NULL);
    HOST_CHECK_MSG(ModifiedSurface == MS_SHAREDACCESS,
                   "an allocation in system memory leaves the bitmap in system memory (flags %x)", (unsigned)ModifiedSurface);

    HOST_CHECK(CreateWith(&Pdev, DXGK_REDIRECTION_SURFACE_VIDEO_MEMORY) != NULL);
    HOST_CHECK_MSG(ModifiedSurface == (MS_SHAREDACCESS | MS_NOTSYSTEMMEMORY),
                   "an allocation in video memory marks the bitmap as not in system memory (flags %x)", (unsigned)ModifiedSurface);
    HOST_CHECK(Pdev.RedirectionBitmapCount == 2 && Destroys == 0 && Deletes == 0);

    HOST_CHECK_MSG(CreateWith(&Pdev, 0x80000000u) == NULL, "an allocation with an unknown placement is refused");
    HOST_CHECK_MSG(Destroys == 1 && Deletes == 0, "the refused allocation is destroyed");
    HOST_CHECK(Pdev.RedirectionBitmapCount == 2 && Held == 0);
    return HOST_CHECK_DONE();
}
