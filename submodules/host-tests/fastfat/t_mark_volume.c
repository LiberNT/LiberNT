/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise FASTFAT marker writes and the lifetime of each FAT32 metadata request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/fastfat/fatprocs.h"
#include "drivers/filesystems/fastfat/verfysup.c"
#include <hostrt.h>

FAT_DATA FatData;
BOOLEAN FatTestRaisedStatus;
static VCB Vcb;
static IRP_CONTEXT Context;
static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Disk;
static UCHAR Sectors[4 * 512];
static ULONG Pins, Writes, Entries, Releases, Allocations;
static PIRP Requests[2];
static ULONG FailWrite;
static ULONG BootWrites;
static BOOLEAN Pending, ShortWrite, FailPin, ValidBoot;
static FAT_ENTRY LastEntry;

BOOLEAN FatIsBootSectorFat(PPACKED_BOOT_SECTOR Boot)
{
    HOST_CHECK((PUCHAR)Boot == Sectors);
    return ValidBoot;
}

BOOLEAN NTAPI CcPinRead(PFILE_OBJECT File, PLARGE_INTEGER Offset, ULONG Length,
                       ULONG Flags, PVOID *Bcb, PVOID *Buffer)
{
    if (FailPin && Offset->QuadPart)
        ExRaiseStatus(STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(Offset->QuadPart + Length <= sizeof(Sectors));
    *Bcb = *Buffer = Sectors + Offset->QuadPart;
    Pins++;
    return TRUE;
}

VOID NTAPI CcUnpinData(PVOID Bcb)
{
    HOST_CHECK(Pins != 0);
    Pins--;
}

VOID FatSetFatEntry(PIRP_CONTEXT IrpContext, PVCB Volume, ULONG Index, FAT_ENTRY Entry)
{
    HOST_CHECK(Index == FAT_DIRTY_BIT_INDEX);
    Entries++;
    LastEntry = Entry;
}

NTSTATUS NTAPI FsRtlNormalizeNtstatus(NTSTATUS Status, NTSTATUS Generic)
{
    return Status;
}

PIRP NTAPI IoBuildAsynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Device, PVOID Buffer,
                                       ULONG Length, PLARGE_INTEGER Offset, PIO_STATUS_BLOCK Iosb)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;

    if (!Irp)
        return NULL;
    HOST_CHECK(Allocations < RTL_NUMBER_OF(Requests));
    Requests[Allocations++] = Irp;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = Major;
    Stack->Parameters.Write.Length = Length;
    Stack->Parameters.Write.ByteOffset = *Offset;
    return Irp;
}

VOID NTAPI IoFreeIrp(PIRP Irp)
{
    HOST_CHECK(Releases < Allocations && Requests[Releases] == Irp);
    Releases++;
}

static NTSTATUS NTAPI Write(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = ++Writes == FailWrite ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
    HOST_CHECK(FlagOn(Stack->Flags, SL_WRITE_THROUGH));
    if (!Stack->Parameters.Write.ByteOffset.QuadPart && NT_SUCCESS(Status) && !ShortWrite)
        BootWrites++;
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? Stack->Parameters.Write.Length - ShortWrite : 0;
    if (Pending)
        IoMarkIrpPending(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Pending ? STATUS_PENDING : Status;
}

static VOID Reset(ULONG Width, USHORT FsInfo)
{
    RtlZeroMemory(&Vcb, sizeof(Vcb));
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(Sectors, sizeof(Sectors));
    Vcb.AllocationSupport.FatIndexBitSize = Width;
    Vcb.Bpb.BytesPerSector = 512;
    Vcb.Bpb.FsInfoSector = FsInfo;
    Vcb.TargetDeviceObject = &Disk;
    Disk.DriverObject = &Driver;
    Driver.MajorFunction[IRP_MJ_WRITE] = Write;
    Context.Flags = IRP_CONTEXT_FLAG_WAIT;
    Pending = ShortWrite = FailPin = FALSE;
    ValidBoot = TRUE;
    Pins = Writes = BootWrites = Entries = Allocations = Releases = FailWrite = LastEntry = 0;
    HostPoolFailAfter = -1;
}

static NTSTATUS Mark(FAT_VOLUME_STATE State)
{
    volatile NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;
    _SEH2_TRY
    {
        FatMarkVolume(&Context, &Vcb, State);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    HOST_CHECK(Pins == 0);
    HOST_CHECK(Context.PinCount == 0);
    HOST_CHECK(Allocations == Releases);
    for (i = 0; i < Allocations; i++)
        ExFreePool(Requests[i]);
    return Status;
}

int main(void)
{
    PPACKED_BOOT_SECTOR_EX Boot = (PPACKED_BOOT_SECTOR_EX)Sectors;
    ULONG Mode;

    Reset(16, 0);
    HOST_CHECK(Mark(VolumeDirty) == STATUS_SUCCESS);
    HOST_CHECK(FlagOn(((PPACKED_BOOT_SECTOR)Sectors)->CurrentHead, FAT_BOOT_SECTOR_DIRTY));
    HOST_CHECK(Entries == 1 && LastEntry == (FAT_ENTRY)FAT_DIRTY_VOLUME);

    Reset(32, 1);
    HOST_CHECK(Mark(VolumeDirtyWithSurfaceTest) == STATUS_SUCCESS);
    HOST_CHECK(FlagOn(Boot->CurrentHead, FAT_BOOT_SECTOR_DIRTY));
    HOST_CHECK(FlagOn(Boot->CurrentHead, FAT_BOOT_SECTOR_TEST_SURFACE));
    HOST_CHECK(Entries == 1 && LastEntry == (FAT_ENTRY)FAT_DIRTY_VOLUME);

    for (Mode = 0; Mode < 2; Mode++)
    {
        Reset(32, Mode ? 3 : 1);
        Boot->CurrentHead = FAT_BOOT_SECTOR_DIRTY;
        Pending = (BOOLEAN)Mode;
        HOST_CHECK(Mark(VolumeClean) == STATUS_SUCCESS);
        HOST_CHECK(!FlagOn(Boot->CurrentHead, FAT_BOOT_SECTOR_DIRTY));
        HOST_CHECK(Writes == Mode + 1);
        HOST_CHECK(Entries == 1 && LastEntry == (FAT_ENTRY)FAT_CLEAN_VOLUME);

        Reset(32, 1);
        Boot->CurrentHead = FAT_BOOT_SECTOR_DIRTY;
        Pending = (BOOLEAN)Mode;
        FailWrite = 1;
        HOST_CHECK(Mark(VolumeClean) == STATUS_IO_DEVICE_ERROR);
        HOST_CHECK(Entries == 0);
        HOST_CHECK(FlagOn(Boot->CurrentHead, FAT_BOOT_SECTOR_DIRTY));
    }

    Reset(32, 3);
    FailPin = TRUE;
    Boot->CurrentHead = FAT_BOOT_SECTOR_DIRTY;
    HOST_CHECK(Mark(VolumeClean) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(Entries == 0 && BootWrites == 0);
    HOST_CHECK(FlagOn(Boot->CurrentHead, FAT_BOOT_SECTOR_DIRTY));

    Reset(32, 3);
    ValidBoot = FALSE;
    HOST_CHECK(Mark(VolumeClean) == STATUS_WRONG_VOLUME);
    HOST_CHECK(Writes == 0 && Entries == 0);

    Reset(32, 3);
    HostPoolFailAfter = 0;
    Boot->CurrentHead = FAT_BOOT_SECTOR_DIRTY;
    HOST_CHECK(Mark(VolumeClean) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Writes == 0 && Entries == 0);
    HOST_CHECK(FlagOn(Boot->CurrentHead, FAT_BOOT_SECTOR_DIRTY));

    Reset(16, 0);
    ShortWrite = TRUE;
    HOST_CHECK(Mark(VolumeClean) == STATUS_DEVICE_DATA_ERROR);
    HOST_CHECK(Entries == 0);

    for (Mode = 1; Mode <= 2; Mode++)
    {
        Reset(32, 3);
        Pending = TRUE;
        Boot->CurrentHead = FAT_BOOT_SECTOR_DIRTY;
        FailWrite = Mode;
        HOST_CHECK(Mark(VolumeClean) == STATUS_IO_DEVICE_ERROR);
        HOST_CHECK(Entries == 0 && BootWrites == 0);
        HOST_CHECK(FlagOn(Boot->CurrentHead, FAT_BOOT_SECTOR_DIRTY));
    }

    Reset(12, 0);
    HOST_CHECK(Mark(VolumeClean) == STATUS_SUCCESS);
    HOST_CHECK(Writes == 0 && Entries == 0);

    Reset(32, 1);
    Vcb.VcbState = VCB_STATE_FLAG_WRITE_PROTECTED;
    HOST_CHECK(Mark(VolumeClean) == STATUS_SUCCESS);
    HOST_CHECK(Writes == 0 && Entries == 0);
    return HOST_CHECK_DONE();
}
