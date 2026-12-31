/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     FAT boot volume read sizes, end-of-volume bounds and failed read-ahead
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define _In_
#define TRUE 1
#define FALSE 0
#define MAXULONG UINT32_MAX
#define VOID void
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define RtlEqualMemory(a,b,n) (memcmp(a,b,n) == 0)
#define CHECK(x) do { if (!(x)) { printf("failed: %s\n", #x); return 1; } } while (0)

typedef uint32_t ULONG, UINT;
typedef uint64_t ULONGLONG, LBA_t;
typedef uint8_t BYTE, UCHAR, *PUCHAR, BOOLEAN;
typedef size_t SIZE_T;
typedef int FATFS, DRESULT;
typedef struct { ULONGLONG Length; BOOLEAN Usb; } DK_DEVICE, *PDK_DEVICE;
enum { FR_OK, RES_OK = 0, RES_ERROR, RES_PARERR };
static ULONG Calls, SectorSize, RejectAbove;
static int SkipCache;
static void *FwAllocate(size_t Size);

static void FwFree(void *Memory)
{
    if (!Memory)
        abort();
    free(Memory);
}

static int f_mount(void *Fs, const char *Path, int Mode)
{
    return FR_OK;
}

static BOOLEAN FwIsUsbDisk(PDK_DEVICE Device, BOOLEAN *Xhci)
{
    *Xhci = FALSE;
    return Device->Usb;
}

static BOOLEAN DkRead(PDK_DEVICE Device, ULONGLONG Offset, ULONG Size, PUCHAR Buffer)
{
    ULONG i;

    ++Calls;
    if (Offset > Device->Length || Size > Device->Length - Offset)
        abort();
    if (Size > RejectAbove)
        return FALSE;
    for (i = 0; i < Size; ++i)
        Buffer[i] = (UCHAR)((Offset + i) / SectorSize);
    if (!Offset && Size >= 512)
    {
        Buffer[11] = 0;
        Buffer[12] = (BYTE)(SectorSize >> 8);
        Buffer[510] = 0x55;
        Buffer[511] = 0xAA;
    }
    return TRUE;
}

#include "fat_usb_reads.h"

static void *FwAllocate(size_t Size)
{
    return SkipCache && Size != sizeof(EXFAT_VOLUME) ? NULL : malloc(Size);
}

int main(void)
{
    DK_DEVICE Device;
    UCHAR Buffer[8192];
    ULONG i;

    for (SectorSize = 512; SectorSize <= 4096; SectorSize *= 8)
    {
        Device.Length = ((1ULL << 32) + 513) * SectorSize;
        Device.Usb = TRUE;
        RejectAbove = MAXULONG;
        CHECK(ExFatMount(&Device));
        Calls = 0;
        for (i = 0; i < 65536 / SectorSize; ++i)
        {
            CHECK(disk_read(0, Buffer, i, 1) == RES_OK);
            CHECK(Buffer[0] == i && Buffer[SectorSize - 4] == i);
        }
        CHECK(Calls == 1);
        CHECK(disk_read(0, Buffer, 1, 2) == RES_OK && Calls == 1);
        CHECK(Buffer[0] == 1 && Buffer[SectorSize] == 2);
        i = 65536 / SectorSize;
        CHECK(disk_read(0, Buffer, i - 1, 2) == RES_OK && Calls == 2);
        CHECK(Buffer[0] == i - 1 && Buffer[SectorSize] == i);
        CHECK(disk_read(0, Buffer, i, 2) == RES_OK && Calls == 3);
        CHECK(disk_read(0, Buffer, i + 1, 2) == RES_OK && Calls == 3);
        CHECK(Buffer[0] == i + 1 && Buffer[SectorSize] == i + 2);
        CHECK(disk_read(0, Buffer, (1ULL << 32) + 512, 1) == RES_OK);
        CHECK(disk_read(0, Buffer, (1ULL << 32) + 512, 2) == RES_PARERR);
        RejectAbove = SectorSize;
        CHECK(disk_read(0, Buffer, 301, 1) == RES_OK && Buffer[0] == (UCHAR)301);
        RejectAbove = 0;
        CHECK(disk_read(0, Buffer, 301, 1) == RES_ERROR);
        ExFatUnmount();
        RejectAbove = MAXULONG;
        SkipCache = TRUE;
        CHECK(ExFatMount(&Device) && !ExFatVolume->CacheBuffer);
        Calls = 0;
        CHECK(disk_read(0, Buffer, 3, 2) == RES_OK && Calls == 1);
        CHECK(Buffer[0] == 3 && Buffer[SectorSize] == 4);
        CHECK(disk_read(0, Buffer, 4, 1) == RES_OK && Calls == 2);
        ExFatUnmount();
        SkipCache = FALSE;
        Device.Usb = FALSE;
        RejectAbove = 4096;
        CHECK(ExFatMount(&Device));
        Calls = 0;
        CHECK(disk_read(0, Buffer, 1, 1) == RES_OK && Buffer[0] == 1 && Calls == 1);
        CHECK(disk_read(0, Buffer, 1, 1) == RES_OK && Calls == 1);
        CHECK(disk_read(0, Buffer, 1 + 4096 / SectorSize, 1) == RES_OK && Calls == 2);
        RejectAbove = MAXULONG;
        CHECK(disk_read(0, Buffer, 1, 2) == RES_OK && Calls == 3);
        ExFatUnmount();
    }
    return 0;
}
