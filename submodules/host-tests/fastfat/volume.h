/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A FAT16 volume whose disk and cache report the failures a test asks for
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once

#include "drivers/filesystems/fastfat/fatprocs.h"
#include "drivers/filesystems/fastfat/flush.c"
#undef BugCheckFileId
#undef Dbg
#include "drivers/filesystems/fastfat/fsctrl.c"
#undef BugCheckFileId
#undef Dbg
#include "drivers/filesystems/fastfat/pnp.c"
#undef BugCheckFileId
#undef Dbg
#include "drivers/filesystems/fastfat/verfysup.c"
#include <hostrt.h>

FAT_DATA FatData;
BOOLEAN FatTestRaisedStatus;
LOGICAL FatDiskAccountingEnabled;

static VCB Volume;
static VPB VolumeVpb;
static FCB RootDirectory, DataFile;
static NON_PAGED_FCB RootNonPaged, FileNonPaged;
static ERESOURCE RootResource, FileResource;
static DRIVER_OBJECT DiskDriver;
static DEVICE_OBJECT Disk;
static FILE_OBJECT VolumeStream;
static IRP_CONTEXT Context;
static UCHAR Sectors[512];
static PIRP MarkerWrite, TopLevelIrp;

static NTSTATUS RootStatus, FileStatus, FatStatus, FlushStatus, WriteStatus, PnpStatus, FlushRaises, UnpinRaises;
static ULONG CacheFlushes, FatFlushes, DeviceFlushes, PnpCalls, CleanMarks, DirtyMarks, Ejects, Purges, Dismounts,
    Completions;
static BOOLEAN Pending, DirtyData, ShutdownDuringFlush;

PIRP NTAPI IoGetTopLevelIrp(VOID) { return TopLevelIrp; }
VOID NTAPI IoSetTopLevelIrp(PIRP Irp) { TopLevelIrp = Irp; }
VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { *Irql = KfRaiseIrql(DISPATCH_LEVEL); }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { KeLowerIrql(Irql); }
BOOLEAN NTAPI CcIsThereDirtyData(PVPB Vpb) { HOST_CHECK(Vpb == &VolumeVpb); return DirtyData; }
NTSTATUS NTAPI CcWaitForCurrentLazyWriterActivity(VOID) { return STATUS_SUCCESS; }
NTSTATUS NTAPI FsRtlNormalizeNtstatus(NTSTATUS Status, NTSTATUS Generic) { (void)Generic; return Status; }

BOOLEAN NTAPI FsRtlIsNtstatusExpected(NTSTATUS Status)
{
    return Status != STATUS_DATATYPE_MISALIGNMENT && Status != STATUS_ACCESS_VIOLATION &&
           Status != STATUS_ILLEGAL_INSTRUCTION && Status != STATUS_INSTRUCTION_MISALIGNMENT;
}

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK Iosb)
{
    HOST_CHECK(Offset == NULL && Length == 0);
    HOST_CHECK(Pointers == &RootNonPaged.SectionObjectPointers || Pointers == &FileNonPaged.SectionObjectPointers);
    CacheFlushes++;
    Iosb->Status = Pointers == &RootNonPaged.SectionObjectPointers ? RootStatus : FileStatus;
}

BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags)
{
    HOST_CHECK(Pointers == &Volume.SectionObjectPointers && Offset == NULL && Length == 0 && Flags == 0);
    Purges++;
    return TRUE;
}

BOOLEAN NTAPI CcPinRead(PFILE_OBJECT Stream, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags, PVOID *Bcb, PVOID *Buffer)
{
    HOST_CHECK(Stream == &VolumeStream);
    *Bcb = *Buffer = Sectors;
    if (Flags & PIN_IF_BCB)
        return Offset->QuadPart == 0;
    HOST_CHECK(Offset->QuadPart == 0 && Length <= sizeof(Sectors));
    return TRUE;
}

VOID NTAPI CcUnpinData(PVOID Bcb) { HOST_CHECK(Bcb == Sectors); }
VOID NTAPI CcSetDirtyPinnedData(PVOID Bcb, PLARGE_INTEGER Lsn) { HOST_CHECK(Bcb == Sectors && Lsn == NULL); }
VOID NTAPI CcRepinBcb(PVOID Bcb) { HOST_CHECK(Bcb == Sectors); }

VOID NTAPI CcUnpinRepinnedBcb(PVOID Bcb, BOOLEAN WriteThrough, PIO_STATUS_BLOCK Iosb)
{
    HOST_CHECK(Bcb == Sectors && WriteThrough);
    FatFlushes++;
    Iosb->Status = FatStatus;
}

VOID FatSetFatEntry(PIRP_CONTEXT IrpContext, PVCB Vcb, ULONG Index, FAT_ENTRY Entry)
{
    (void)IrpContext;
    HOST_CHECK(Vcb == &Volume && Index == FAT_DIRTY_BIT_INDEX);
    if (Entry == (FAT_ENTRY)FAT_CLEAN_VOLUME)
        CleanMarks++;
    else
        DirtyMarks++;
}

NTSTATUS FatToggleMediaEjectDisable(PIRP_CONTEXT IrpContext, PVCB Vcb, BOOLEAN PreventRemoval)
{
    (void)IrpContext;
    HOST_CHECK(Vcb == &Volume && !PreventRemoval);
    Ejects++;
    return STATUS_SUCCESS;
}

VOID FatUnpinRepinnedBcbs(PIRP_CONTEXT IrpContext)
{
    (void)IrpContext;
    if (UnpinRaises)
        ExRaiseStatus(UnpinRaises);
}

FINISHED FatAcquireExclusiveVcb_Real(PIRP_CONTEXT IrpContext, PVCB Vcb, BOOLEAN NoOpCheck)
{
    (void)IrpContext;
    (void)NoOpCheck;
    return ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
}

FINISHED FatAcquireExclusiveFcb(PIRP_CONTEXT IrpContext, PFCB Fcb)
{
    (void)IrpContext;
    return ExAcquireResourceExclusiveLite(Fcb->Header.Resource, TRUE);
}

PFCB FatGetNextFcbTopDown(PIRP_CONTEXT IrpContext, PFCB Fcb, PFCB TerminationFcb)
{
    (void)IrpContext;
    HOST_CHECK(Fcb == &RootDirectory && TerminationFcb == &RootDirectory);
    return NULL;
}

VOID FatPurgeReferencedFileObjects(PIRP_CONTEXT IrpContext, PFCB Fcb, FAT_FLUSH_TYPE FlushType)
{
    (void)IrpContext;
    HOST_CHECK(Fcb == &RootDirectory);
    if (FlushType == NoFlush)
        Purges++;
}

VOID FatCloseEaFile(PIRP_CONTEXT IrpContext, PVCB Vcb, BOOLEAN FlushFirst)
{
    (void)IrpContext;
    (void)FlushFirst;
    HOST_CHECK(Vcb == &Volume);
}

VOID FatFspClose(PVCB Vcb) { HOST_CHECK(Vcb == &Volume); }

BOOLEAN FatIsHandleCountZero(PIRP_CONTEXT IrpContext, PVCB Vcb)
{
    (void)IrpContext;
    HOST_CHECK(Vcb == &Volume);
    return TRUE;
}

VOID FatCompleteRequest_Real(PIRP_CONTEXT IrpContext, PIRP Irp, NTSTATUS Status)
{
    (void)IrpContext;
    if (Irp == NULL)
        return;
    Completions++;
    Irp->IoStatus.Status = Status;
}

PIRP NTAPI IoBuildAsynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Device, PVOID Buffer, ULONG Length,
                                         PLARGE_INTEGER Offset, PIO_STATUS_BLOCK Iosb)
{
    PIO_STACK_LOCATION Stack;

    (void)Buffer;
    (void)Iosb;
    HOST_CHECK(Major == IRP_MJ_WRITE && Device == &Disk && Offset->QuadPart == 0 && MarkerWrite == NULL);
    MarkerWrite = IoAllocateIrp(1, FALSE);
    Stack = IoGetNextIrpStackLocation(MarkerWrite);
    Stack->MajorFunction = IRP_MJ_WRITE;
    Stack->Parameters.Write.Length = Length;
    return MarkerWrite;
}

VOID NTAPI IoFreeIrp(PIRP Irp)
{
    if (Irp == MarkerWrite)
        MarkerWrite = NULL;
    ExFreePool(Irp);
}

static NTSTATUS NTAPI DiskDispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(Device == &Disk);
    Irp->IoStatus.Information = 0;
    switch (Stack->MajorFunction)
    {
        case IRP_MJ_FLUSH_BUFFERS:
            DeviceFlushes++;
            if (ShutdownDuringFlush)
                FatData.ShutdownStarted = TRUE;
            if (FlushRaises)
                ExRaiseStatus(FlushRaises);
            Status = FlushStatus;
            break;
        case IRP_MJ_WRITE:
            Status = WriteStatus;
            Irp->IoStatus.Information = NT_SUCCESS(Status) ? Stack->Parameters.Write.Length : 0;
            break;
        case IRP_MJ_PNP:
            HOST_CHECK(Stack->MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE);
            PnpCalls++;
            Status = PnpStatus;
            break;
        default:
            HOST_CHECK(FALSE);
    }
    Irp->IoStatus.Status = Status;
    if (Pending)
        IoMarkIrpPending(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Pending ? STATUS_PENDING : Status;
}

static VOID ResetFcb(PFCB Fcb, PNON_PAGED_FCB NonPaged, PERESOURCE Resource, NODE_TYPE_CODE Type)
{
    RtlZeroMemory(Fcb, sizeof(*Fcb));
    ExInitializeResourceLite(Resource);
    Fcb->Header.NodeTypeCode = Type;
    Fcb->Header.Resource = Fcb->Header.PagingIoResource = Resource;
    Fcb->NonPaged = NonPaged;
    Fcb->Vcb = &Volume;
    Fcb->FcbCondition = FcbGood;
}

static VOID ResetCounts(VOID)
{
    CacheFlushes = FatFlushes = DeviceFlushes = PnpCalls = CleanMarks = DirtyMarks = Ejects = Purges = Dismounts =
        Completions = 0;
}

static VOID ResetVolume(VOID)
{
    PPACKED_BOOT_SECTOR Boot = (PPACKED_BOOT_SECTOR)Sectors;
    UCHAR Major;

    RtlZeroMemory(&Volume, sizeof(Volume));
    RtlZeroMemory(&VolumeVpb, sizeof(VolumeVpb));
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&FatData, sizeof(FatData));
    RtlZeroMemory(Sectors, sizeof(Sectors));
    Boot->Jump[0] = 0xeb;
    Boot->PackedBpb.BytesPerSector[1] = 512 >> 8;
    Boot->PackedBpb.SectorsPerCluster[0] = 1;
    Boot->PackedBpb.ReservedSectors[0] = 1;
    Boot->PackedBpb.Fats[0] = 1;
    Boot->PackedBpb.RootEntries[0] = 16;
    Boot->PackedBpb.Sectors[1] = 32;
    Boot->PackedBpb.Media[0] = 0xf8;
    Boot->PackedBpb.SectorsPerFat[0] = 1;
    ExInitializeResourceLite(&FatData.Resource);
    InitializeListHead(&FatData.VcbQueue);
    ExInitializeResourceLite(&Volume.Resource);
    InsertTailList(&FatData.VcbQueue, &Volume.VcbLinks);
    KeInitializeTimer(&Volume.CleanVolumeTimer);
    KeInitializeDpc(&Volume.CleanVolumeDpc, FatCleanVolumeDpc, &Volume);
    Volume.VcbState = VCB_STATE_FLAG_VOLUME_DIRTY | VCB_STATE_FLAG_REMOVABLE_MEDIA;
    Volume.VcbCondition = VcbGood;
    Volume.VerifyThread = KeGetCurrentThread();
    Volume.Vpb = &VolumeVpb;
    Volume.TargetDeviceObject = &Disk;
    VolumeVpb.RealDevice = &Disk;
    Disk.Vpb = &VolumeVpb;
    Volume.VirtualVolumeFile = &VolumeStream;
    Volume.AllocationSupport.FatIndexBitSize = 16;
    Volume.Bpb.BytesPerSector = 512;
    Volume.Bpb.ReservedSectors = 1;
    Volume.Bpb.SectorsPerFat = 1;
    Volume.RootDcb = &RootDirectory;
    ResetFcb(&RootDirectory, &RootNonPaged, &RootResource, FAT_NTC_ROOT_DCB);
    ResetFcb(&DataFile, &FileNonPaged, &FileResource, FAT_NTC_FCB);
    DataFile.ParentDcb = &RootDirectory;
    Disk.DriverObject = &DiskDriver;
    Disk.StackSize = 1;
    for (Major = 0; Major <= IRP_MJ_MAXIMUM_FUNCTION; Major++)
        DiskDriver.MajorFunction[Major] = DiskDispatch;
    Context.Flags = IRP_CONTEXT_FLAG_WAIT;
    Context.MajorFunction = IRP_MJ_FLUSH_BUFFERS;
    RootStatus = FileStatus = FatStatus = FlushStatus = WriteStatus = PnpStatus = FlushRaises = UnpinRaises = STATUS_SUCCESS;
    Pending = DirtyData = ShutdownDuringFlush = FALSE;
    ResetCounts();
}

static VOID CheckUnlocked(VOID)
{
    HOST_CHECK(!ExIsResourceAcquiredLite(&FatData.Resource) && !ExIsResourceAcquiredLite(&Volume.Resource));
    HOST_CHECK(!ExIsResourceAcquiredLite(&FileResource) && !ExIsResourceAcquiredLite(&RootResource));
    HOST_CHECK(HostIrql == PASSIVE_LEVEL && MarkerWrite == NULL);
}

static NTSTATUS RunCleanWorker(VOID)
{
    PCLEAN_AND_DIRTY_VOLUME_PACKET Packet = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Packet), 'tseT');
    ULONG Frees = HostPoolFrees, Allocations = HostPoolAllocations;
    volatile NTSTATUS Status = STATUS_SUCCESS;

    KeCancelTimer(&Volume.CleanVolumeTimer);
    Packet->Vcb = &Volume;
    _SEH2_TRY
    {
        FatDeferredCleanVolume(Packet);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CheckUnlocked();
    HOST_CHECK(IoGetTopLevelIrp() == NULL);
    HOST_CHECK(HostPoolFrees - Frees >= HostPoolAllocations - Allocations + 1 || FlushRaises);
    return Status;
}
