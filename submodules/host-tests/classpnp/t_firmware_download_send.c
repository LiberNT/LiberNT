/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A firmware download that cannot be sent is cleaned up once, by its completion routine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/class/classpnp/utils.c"
#include <hostrt.h>

#define IMAGE_ALIGNMENT 4096
#define OTHER_REQUESTS 8

static PVOID ImageBuffer;
static PIRP DownloadIrp;
static int ImageFrees, DownloadIrpFrees, MasterCompletions, Rundowns;
static NTSTATUS MasterStatus;

PMDL NTAPI IoAllocateMdl(PVOID VirtualAddress, ULONG Length, BOOLEAN SecondaryBuffer, BOOLEAN ChargeQuota, PIRP Irp)
{
    ImageBuffer = VirtualAddress;
    DownloadIrp = Irp;
    return NULL;
}

VOID NTAPI ExFreePool(PVOID P)
{
    if (P == ImageBuffer)
        ImageFrees++;
}

VOID NTAPI IoFreeIrp(PIRP Irp)
{
    if (Irp == DownloadIrp)
        DownloadIrpFrees++;
}

BOOLEAN FASTCALL ExAcquireRundownProtectionCacheAware(PEX_RUNDOWN_REF_CACHE_AWARE RunRef)
{
    Rundowns++;
    return TRUE;
}

VOID FASTCALL ExReleaseRundownProtectionCacheAware(PEX_RUNDOWN_REF_CACHE_AWARE RunRef)
{
    Rundowns--;
}

static NTSTATUS NTAPI MasterCompleted(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    MasterCompletions++;
    MasterStatus = Irp->IoStatus.Status;
    IoSetNextIrpStackLocation(Irp);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

int main(void)
{
    static DEVICE_OBJECT Fdo;
    static FUNCTIONAL_DEVICE_EXTENSION Extension;
    static struct { CLASS_PRIVATE_COMMON_DATA Data; UCHAR Rundown[64]; } Common;
    static CLASS_FUNCTION_SUPPORT_INFO Support;
    static STORAGE_HW_FIRMWARE_INFO Firmware;
    static STORAGE_MINIPORT_DESCRIPTOR Miniport;
    static STORAGE_ADAPTER_DESCRIPTOR Adapter;
    static __declspec(align(4096)) UCHAR Input[2 * IMAGE_ALIGNMENT];
    PSTORAGE_HW_FIRMWARE_DOWNLOAD Download = (PSTORAGE_HW_FIRMWARE_DOWNLOAD)Input;
    PIO_STACK_LOCATION Stack;
    PSCSI_REQUEST_BLOCK Srb;
    NTSTATUS Status;
    PIRP Master;

    Fdo.DeviceExtension = &Extension;
    Fdo.StackSize = 1;
    Extension.CommonExtension.DeviceObject = &Fdo;
    Extension.CommonExtension.IsFdo = TRUE;
    Extension.CommonExtension.PrivateCommonData = &Common.Data;
    KeInitializeSpinLock(&Extension.CommonExtension.RemoveTrackingSpinlock);
    Extension.CommonExtension.RemoveLock = 1 + OTHER_REQUESTS;
    Extension.CommonExtension.RemoveTrackingUntrackedCount = OTHER_REQUESTS;
    Extension.MiniportDescriptor = &Miniport;
    Extension.AdapterDescriptor = &Adapter;
    Extension.FunctionSupportInfo = &Support;
    Miniport.Portdriver = StoragePortCodeSetStorport;
    Adapter.MaximumTransferLength = MAXULONG;
    KeInitializeSpinLock(&Support.SyncLock);
    Support.HwFirmwareInfo = &Firmware;
    Firmware.SupportUpgrade = TRUE;
    Firmware.SlotCount = 1;
    Firmware.ImagePayloadAlignment = IMAGE_ALIGNMENT;
    Firmware.ImagePayloadMaxSize = IMAGE_ALIGNMENT;
    Download->Version = sizeof(*Download);
    Download->Size = sizeof(Input);
    Download->BufferSize = IMAGE_ALIGNMENT;

    Master = IoAllocateIrp(2, FALSE);
    IoSetCompletionRoutine(Master, MasterCompleted, NULL, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Master);
    Stack = IoGetCurrentIrpStackLocation(Master);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Input);
    Master->AssociatedIrp.SystemBuffer = Input;
    Srb = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Srb), 'srbC');

    ClassAcquireRemoveLock(&Fdo, Master);
    Status = ClassDeviceHwFirmwareDownloadProcess(&Fdo, Master, Srb);

    HOST_CHECK_MSG(ImageBuffer && ImageBuffer != Download->ImageBuffer, "the download did not get as far as its send");
    HOST_CHECK_MSG(Status == STATUS_PENDING, "the download marked pending was answered with 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(ImageFrees == 1, "the image buffer was freed %d times", ImageFrees);
    HOST_CHECK_MSG(DownloadIrpFrees == 1, "the new IRP was freed %d times", DownloadIrpFrees);
    HOST_CHECK_MSG(MasterCompletions == 1, "the original IRP was completed %d times", MasterCompletions);
    HOST_CHECK_MSG(MasterStatus == STATUS_INSUFFICIENT_RESOURCES, "the original IRP was completed with 0x%08X",
                   (unsigned)MasterStatus);
    HOST_CHECK_MSG(Extension.CommonExtension.RemoveLock == 1 + OTHER_REQUESTS && !Rundowns,
                   "the remove lock was released %d times too often", -Rundowns);
    return HOST_CHECK_DONE();
}
