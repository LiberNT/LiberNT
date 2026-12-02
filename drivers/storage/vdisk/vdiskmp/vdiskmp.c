/*
 * PROJECT:     LiberNT Virtual Disk Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     StorPort virtual miniport that presents attached ISO images as DVD-ROM units
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <ntddk.h>
#include <storport.h>
#include <ntstrsafe.h>
#include <libernt/drivers/vdisk.h>

#define NDEBUG
#include <debug.h>

#define VDISKMP_TAG 'pmDV'
#define VDISKMP_SECTOR_SIZE 2048
#define VDISKMP_MAX_TRANSFER (1024 * 1024)
#define VDISKMP_PROFILE_DVD_ROM 0x0010
#define VDISKMP_PROFILE_CD_ROM 0x0008

typedef enum _VDISKMP_UNIT_STATE
{
    UnitFree,
    UnitPresent,
    UnitRemoving,
    UnitRetired
} VDISKMP_UNIT_STATE;

typedef struct _VDISKMP_ADAPTER *PVDISKMP_ADAPTER;

typedef struct _VDISKMP_UNIT
{
    PVDISKMP_ADAPTER Adapter;
    VDISKMP_UNIT_STATE State;
    PFILE_OBJECT FileObject;
    ULONGLONG Sectors;
    ULONG Serial;
    LONG IoCount;
    BOOLEAN Prevent;
    BOOLEAN Ejected;
    BOOLEAN Stopping;
    LIST_ENTRY Queue;
    KEVENT QueueEvent;
    KEVENT IoIdle;
    PKTHREAD Worker;
} VDISKMP_UNIT, *PVDISKMP_UNIT;

typedef struct _VDISKMP_ADAPTER
{
    KSPIN_LOCK Lock;
    BOOLEAN Initialized;
    ULONG NextSerial;
    ULONG EjectPending;
    PIRP EjectIrp;
    VDISKMP_UNIT Units[VDISKMP_MAX_TARGETS];
} VDISKMP_ADAPTER;

typedef struct _VDISKMP_SRB_EXTENSION
{
    LIST_ENTRY Entry;
    PSCSI_REQUEST_BLOCK Srb;
} VDISKMP_SRB_EXTENSION, *PVDISKMP_SRB_EXTENSION;

C_ASSERT(VDISKMP_MAX_TARGETS <= 32);

DRIVER_INITIALIZE DriverEntry;

static
ULONG
VdiskmpGetBe(
    _In_reads_(Length) const UCHAR *Bytes,
    _In_ ULONG Length)
{
    ULONG Value = 0;
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        Value = (Value << 8) | Bytes[Index];
    return Value;
}

static
ULONGLONG
VdiskmpGetBe64(
    _In_reads_(8) const UCHAR *Bytes)
{
    return ((ULONGLONG)VdiskmpGetBe(Bytes, 4) << 32) | VdiskmpGetBe(Bytes + 4, 4);
}

static
VOID
VdiskmpPutBe(
    _Out_writes_(Length) PUCHAR Bytes,
    _In_ ULONGLONG Value,
    _In_ ULONG Length)
{
    while (Length--)
    {
        Bytes[Length] = (UCHAR)Value;
        Value >>= 8;
    }
}

static
VOID
VdiskmpComplete(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _In_ UCHAR SrbStatus)
{
    Srb->SrbStatus = SrbStatus;
    StorPortNotification(RequestComplete, Adapter, Srb);
}

static
VOID
VdiskmpCompleteSense(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _In_ UCHAR SenseKey,
    _In_ UCHAR AdditionalSense,
    _In_ UCHAR Qualifier)
{
    PSENSE_DATA Sense = Srb->SenseInfoBuffer;
    UCHAR SrbStatus = SRB_STATUS_ERROR;

    Srb->ScsiStatus = SCSISTAT_CHECK_CONDITION;
    Srb->DataTransferLength = 0;
    if ((Sense != NULL) && (Srb->SenseInfoBufferLength >= sizeof(SENSE_DATA)))
    {
        RtlZeroMemory(Sense, Srb->SenseInfoBufferLength);
        Sense->ErrorCode = SCSI_SENSE_ERRORCODE_FIXED_CURRENT;
        Sense->SenseKey = SenseKey;
        Sense->AdditionalSenseLength = sizeof(SENSE_DATA) - RTL_SIZEOF_THROUGH_FIELD(SENSE_DATA, AdditionalSenseLength);
        Sense->AdditionalSenseCode = AdditionalSense;
        Sense->AdditionalSenseCodeQualifier = Qualifier;
        Srb->SenseInfoBufferLength = sizeof(SENSE_DATA);
        SrbStatus |= SRB_STATUS_AUTOSENSE_VALID;
    }
    VdiskmpComplete(Adapter, Srb, SrbStatus);
}

static
VOID
VdiskmpCompleteData(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    ULONG Copy = min(Length, Srb->DataTransferLength);

    if (Copy != 0)
    {
        ASSERT(Srb->DataBuffer != NULL);
        RtlCopyMemory(Srb->DataBuffer, Data, Copy);
    }
    Srb->DataTransferLength = Copy;
    Srb->ScsiStatus = SCSISTAT_GOOD;
    VdiskmpComplete(Adapter, Srb, SRB_STATUS_SUCCESS);
}

static
VOID
VdiskmpInquiry(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    UCHAR Buffer[96];
    CHAR Serial[16];
    ULONG Length;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    if (Srb->Cdb[1] & 1)
    {
        switch (Srb->Cdb[2])
        {
            case 0x00:
                Buffer[0] = READ_ONLY_DIRECT_ACCESS_DEVICE;
                Buffer[3] = 2;
                Buffer[4] = 0x00;
                Buffer[5] = 0x80;
                Length = 6;
                break;

            case 0x80:
                RtlStringCbPrintfA(Serial, sizeof(Serial), "LNTVD%08lu", Unit->Serial);
                Length = (ULONG)strlen(Serial);
                Buffer[0] = READ_ONLY_DIRECT_ACCESS_DEVICE;
                Buffer[1] = 0x80;
                Buffer[3] = (UCHAR)Length;
                RtlCopyMemory(Buffer + 4, Serial, Length);
                Length += 4;
                break;

            default:
                VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0);
                return;
        }
        VdiskmpCompleteData(Adapter, Srb, Buffer, Length);
        return;
    }

    if (Srb->Cdb[2] != 0)
    {
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0);
        return;
    }

    Buffer[0] = READ_ONLY_DIRECT_ACCESS_DEVICE;
    Buffer[1] = 0x80;
    Buffer[2] = 0x05;
    Buffer[3] = 0x02;
    Buffer[4] = INQUIRYDATABUFFERSIZE - 5;
    RtlCopyMemory(Buffer + 8, "LiberNT ", 8);
    RtlCopyMemory(Buffer + 16, "Virtual DVD-ROM ", 16);
    RtlCopyMemory(Buffer + 32, "1.0 ", 4);
    VdiskmpCompleteData(Adapter, Srb, Buffer, INQUIRYDATABUFFERSIZE);
}

static
ULONG
VdiskmpAddFeature(
    _Out_writes_bytes_(64) PUCHAR Buffer,
    _In_ USHORT Code,
    _In_ UCHAR Version,
    _In_ BOOLEAN Current,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ UCHAR Length)
{
    VdiskmpPutBe(Buffer, Code, 2);
    Buffer[2] = (UCHAR)((Version << 2) | (Current ? 0x03 : 0x02));
    Buffer[3] = Length;
    RtlCopyMemory(Buffer + 4, Data, Length);
    return 4 + Length;
}

static
VOID
VdiskmpGetConfiguration(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    static const UCHAR ProfileList[] = { 0x00, 0x10, 0x01, 0x00, 0x00, 0x08, 0x00, 0x00 };
    static const UCHAR Core[] = { 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR Removable[] = { 0x29, 0x00, 0x00, 0x00 };
    static const UCHAR RandomReadable[] = { 0x00, 0x00, 0x08, 0x00, 0x00, 0x10, 0x00, 0x00 };
    static const UCHAR CdRead[] = { 0x00, 0x00, 0x00, 0x00 };
    static const UCHAR DvdRead[] = { 0x00, 0x00, 0x00, 0x00 };
    static const struct
    {
        USHORT Code;
        UCHAR Version;
        BOOLEAN Current;
        const UCHAR *Data;
        UCHAR Length;
    } Features[] =
    {
        { 0x0000, 0, TRUE, ProfileList, sizeof(ProfileList) },
        { 0x0001, 1, TRUE, Core, sizeof(Core) },
        { 0x0003, 0, TRUE, Removable, sizeof(Removable) },
        { 0x0010, 0, TRUE, RandomReadable, sizeof(RandomReadable) },
        { 0x001E, 2, FALSE, CdRead, sizeof(CdRead) },
        { 0x001F, 1, TRUE, DvdRead, sizeof(DvdRead) },
    };
    UCHAR Buffer[8 + RTL_NUMBER_OF(Features) * 16];
    ULONG Offset = 8;
    ULONG Index;
    USHORT Start = (USHORT)VdiskmpGetBe(&Srb->Cdb[2], 2);
    UCHAR Rt = Srb->Cdb[1] & 0x03;
    BOOLEAN Media = !Unit->Ejected;

    if (Rt == 3)
    {
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0);
        return;
    }

    RtlZeroMemory(Buffer, sizeof(Buffer));
    for (Index = 0; Index < RTL_NUMBER_OF(Features); Index++)
    {
        BOOLEAN Current = Features[Index].Current && (Media || Features[Index].Code <= 0x0003);

        if (Features[Index].Code < Start)
            continue;
        if ((Rt == 2) && (Features[Index].Code != Start))
            continue;
        if ((Rt == 1) && !Current)
            continue;
        ASSERT(Offset + 4 + Features[Index].Length <= sizeof(Buffer));
        Offset += VdiskmpAddFeature(Buffer + Offset, Features[Index].Code, Features[Index].Version,
                                    Current, Features[Index].Data, Features[Index].Length);
    }

    VdiskmpPutBe(Buffer, Offset - 4, 4);
    VdiskmpPutBe(Buffer + 6, Media ? VDISKMP_PROFILE_DVD_ROM : 0, 2);
    Srb->DataTransferLength = min(Srb->DataTransferLength, VdiskmpGetBe(&Srb->Cdb[7], 2));
    VdiskmpCompleteData(Adapter, Srb, Buffer, Offset);
}

static
VOID
VdiskmpGetEventStatus(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    UCHAR Buffer[8];
    ULONG Length;

    if (!(Srb->Cdb[1] & 1))
    {
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0);
        return;
    }

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Buffer[3] = 0x10;
    if (Srb->Cdb[4] & 0x10)
    {
        Buffer[1] = 6;
        Buffer[2] = 4;
        Buffer[5] = Unit->Ejected ? 0 : 0x02;
        Length = 8;
    }
    else
    {
        Buffer[1] = 2;
        Buffer[2] = 0x80;
        Length = 4;
    }

    Srb->DataTransferLength = min(Srb->DataTransferLength, VdiskmpGetBe(&Srb->Cdb[7], 2));
    VdiskmpCompleteData(Adapter, Srb, Buffer, Length);
}

static
VOID
VdiskmpPutAddress(
    _Out_writes_(4) PUCHAR Buffer,
    _In_ ULONG Lba,
    _In_ BOOLEAN Msf)
{
    if (Msf)
    {
        ULONG Frames = Lba + 150;

        Buffer[0] = 0;
        Buffer[1] = (UCHAR)(Frames / (75 * 60));
        Buffer[2] = (UCHAR)((Frames / 75) % 60);
        Buffer[3] = (UCHAR)(Frames % 75);
    }
    else
    {
        VdiskmpPutBe(Buffer, Lba, 4);
    }
}

static
VOID
VdiskmpReadToc(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    UCHAR Buffer[20];
    BOOLEAN Msf = (Srb->Cdb[1] & 0x02) != 0;
    UCHAR Format = Srb->Cdb[2] & 0x0F;
    UCHAR Track = Srb->Cdb[6];
    ULONG LeadOut = (ULONG)min(Unit->Sectors, (ULONGLONG)MAXULONG);
    ULONG Length;

    if (Unit->Ejected)
    {
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_NOT_READY, SCSI_ADSENSE_NO_MEDIA_IN_DEVICE, 0);
        return;
    }
    if ((Format == 0) && (Srb->Cdb[9] & 0xC0))
        Format = Srb->Cdb[9] >> 6;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Buffer[2] = 1;
    Buffer[3] = 1;
    switch (Format)
    {
        case 0:
            if ((Track > 1) && (Track != 0xAA))
            {
                VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0);
                return;
            }
            Length = 4;
            if (Track <= 1)
            {
                Buffer[Length + 1] = 0x14;
                Buffer[Length + 2] = 1;
                VdiskmpPutAddress(Buffer + Length + 4, 0, Msf);
                Length += 8;
            }
            Buffer[Length + 1] = 0x14;
            Buffer[Length + 2] = 0xAA;
            VdiskmpPutAddress(Buffer + Length + 4, LeadOut, Msf);
            Length += 8;
            break;

        case 1:
            Buffer[5] = 0x14;
            Buffer[6] = 1;
            VdiskmpPutAddress(Buffer + 8, 0, Msf);
            Length = 12;
            break;

        default:
            VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0);
            return;
    }

    VdiskmpPutBe(Buffer, Length - 2, 2);
    Srb->DataTransferLength = min(Srb->DataTransferLength, VdiskmpGetBe(&Srb->Cdb[7], 2));
    VdiskmpCompleteData(Adapter, Srb, Buffer, Length);
}

static
VOID
VdiskmpModeSense(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    UCHAR Buffer[8 + 22];
    BOOLEAN Ten = (Srb->Cdb[0] == SCSIOP_MODE_SENSE10);
    UCHAR Page = Srb->Cdb[2] & 0x3F;
    ULONG Header = Ten ? 8 : 4;
    ULONG Length;
    PUCHAR Capabilities;

    if ((Page != MODE_PAGE_CAPABILITIES) && (Page != MODE_SENSE_RETURN_ALL))
    {
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0);
        return;
    }

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Capabilities = Buffer + Header;
    Capabilities[0] = MODE_PAGE_CAPABILITIES;
    Capabilities[1] = 20;
    Capabilities[2] = 0x08;
    Capabilities[6] = (UCHAR)(0x29 | (Unit->Prevent ? 0x02 : 0));
    Length = Header + 22;

    if (Ten)
    {
        VdiskmpPutBe(Buffer, Length - 2, 2);
        Srb->DataTransferLength = min(Srb->DataTransferLength, VdiskmpGetBe(&Srb->Cdb[7], 2));
    }
    else
    {
        Buffer[0] = (UCHAR)(Length - 1);
        Srb->DataTransferLength = min(Srb->DataTransferLength, Srb->Cdb[4]);
    }
    VdiskmpCompleteData(Adapter, Srb, Buffer, Length);
}

static
VOID
VdiskmpReadCapacity(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit,
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _In_ BOOLEAN Long)
{
    UCHAR Buffer[32];
    ULONGLONG Last;

    if (Unit->Ejected)
    {
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_NOT_READY, SCSI_ADSENSE_NO_MEDIA_IN_DEVICE, 0);
        return;
    }

    ASSERT(Unit->Sectors != 0);
    Last = Unit->Sectors - 1;
    RtlZeroMemory(Buffer, sizeof(Buffer));
    if (Long)
    {
        VdiskmpPutBe(Buffer, Last, 8);
        VdiskmpPutBe(Buffer + 8, VDISKMP_SECTOR_SIZE, 4);
        Srb->DataTransferLength = min(Srb->DataTransferLength, VdiskmpGetBe(&Srb->Cdb[10], 4));
        VdiskmpCompleteData(Adapter, Srb, Buffer, 32);
    }
    else
    {
        VdiskmpPutBe(Buffer, min(Last, (ULONGLONG)MAXULONG), 4);
        VdiskmpPutBe(Buffer + 4, VDISKMP_SECTOR_SIZE, 4);
        VdiskmpCompleteData(Adapter, Srb, Buffer, 8);
    }
}

static
VOID
VdiskmpQueueEjectLocked(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ ULONG Target,
    _Out_ PIRP *CompleteIrp)
{
    PIRP Irp = Adapter->EjectIrp;
    PVDISKMP_REQUEST Request;

    *CompleteIrp = NULL;
    if (Irp == NULL)
    {
        Adapter->EjectPending |= 1UL << Target;
        return;
    }

    Adapter->EjectIrp = NULL;
    Request = Irp->AssociatedIrp.SystemBuffer;
    Request->Target = Target;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = sizeof(*Request);
    *CompleteIrp = Irp;
}

static
VOID
VdiskmpStartStop(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    KLOCK_QUEUE_HANDLE LockHandle;
    PIRP Irp = NULL;

    if ((Srb->Cdb[4] & 0x03) != 0x02)
    {
        VdiskmpComplete(Adapter, Srb, SRB_STATUS_SUCCESS);
        return;
    }

    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    if (Unit->Prevent)
    {
        KeReleaseInStackQueuedSpinLock(&LockHandle);
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, 0x53, 0x02);
        return;
    }
    if (!Unit->Ejected)
    {
        Unit->Ejected = TRUE;
        VdiskmpQueueEjectLocked(Adapter, Srb->TargetId, &Irp);
    }
    KeReleaseInStackQueuedSpinLock(&LockHandle);

    if (Irp != NULL)
        StorPortCompleteServiceIrp(Adapter, Irp);
    VdiskmpComplete(Adapter, Srb, SRB_STATUS_SUCCESS);
}

static
BOOLEAN
VdiskmpParseRead(
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _Out_ PULONGLONG Lba,
    _Out_ PULONG Blocks)
{
    switch (Srb->Cdb[0])
    {
        case SCSIOP_READ:
            *Lba = VdiskmpGetBe(&Srb->Cdb[2], 4);
            *Blocks = VdiskmpGetBe(&Srb->Cdb[7], 2);
            return TRUE;
        case SCSIOP_READ12:
            *Lba = VdiskmpGetBe(&Srb->Cdb[2], 4);
            *Blocks = VdiskmpGetBe(&Srb->Cdb[6], 4);
            return TRUE;
        case SCSIOP_READ16:
            *Lba = VdiskmpGetBe64(&Srb->Cdb[2]);
            *Blocks = VdiskmpGetBe(&Srb->Cdb[10], 4);
            return TRUE;
    }
    *Lba = 0;
    *Blocks = 0;
    return FALSE;
}

static
VOID
VdiskmpQueueRead(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PVDISKMP_SRB_EXTENSION Extension = Srb->SrbExtension;
    KLOCK_QUEUE_HANDLE LockHandle;
    ULONGLONG Lba;
    ULONG Blocks;

    VdiskmpParseRead(Srb, &Lba, &Blocks);
    if (Unit->Ejected)
    {
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_NOT_READY, SCSI_ADSENSE_NO_MEDIA_IN_DEVICE, 0);
        return;
    }
    if ((Lba > Unit->Sectors) || (Blocks > Unit->Sectors - Lba))
    {
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_BLOCK, 0);
        return;
    }
    if (((ULONGLONG)Blocks * VDISKMP_SECTOR_SIZE > Srb->DataTransferLength) || (Srb->DataBuffer == NULL && Blocks != 0))
    {
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0);
        return;
    }
    if (Blocks == 0)
    {
        Srb->DataTransferLength = 0;
        VdiskmpComplete(Adapter, Srb, SRB_STATUS_SUCCESS);
        return;
    }

    ASSERT(Extension != NULL);
    Extension->Srb = Srb;
    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    if (Unit->State != UnitPresent)
    {
        KeReleaseInStackQueuedSpinLock(&LockHandle);
        VdiskmpComplete(Adapter, Srb, SRB_STATUS_SELECTION_TIMEOUT);
        return;
    }
    InsertTailList(&Unit->Queue, &Extension->Entry);
    KeReleaseInStackQueuedSpinLock(&LockHandle);
    KeSetEvent(&Unit->QueueEvent, IO_NO_INCREMENT, FALSE);
}

static
NTSTATUS
VdiskmpReadImage(
    _In_ PFILE_OBJECT FileObject,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ ULONGLONG Offset,
    _Out_ PULONG Transferred)
{
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER ByteOffset;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    *Transferred = 0;
    ByteOffset.QuadPart = (LONGLONG)Offset;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_READ,
                                       IoGetRelatedDeviceObject(FileObject),
                                       Buffer,
                                       Length,
                                       &ByteOffset,
                                       &Event,
                                       &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    Status = IoCallDriver(IoGetRelatedDeviceObject(FileObject), Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status))
        *Transferred = (ULONG)IoStatus.Information;
    return Status;
}

static
VOID
VdiskmpProcessRead(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    KLOCK_QUEUE_HANDLE LockHandle;
    PFILE_OBJECT FileObject = NULL;
    ULONGLONG Lba;
    ULONG Blocks;
    ULONG Length;
    ULONG Transferred = 0;
    NTSTATUS Status;

    VdiskmpParseRead(Srb, &Lba, &Blocks);
    Length = Blocks * VDISKMP_SECTOR_SIZE;

    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    if (Unit->State == UnitPresent)
    {
        Unit->IoCount++;
        FileObject = Unit->FileObject;
    }
    KeReleaseInStackQueuedSpinLock(&LockHandle);

    if (FileObject == NULL)
    {
        VdiskmpComplete(Adapter, Srb, SRB_STATUS_SELECTION_TIMEOUT);
        return;
    }

    Status = VdiskmpReadImage(FileObject, Srb->DataBuffer, Length, Lba * VDISKMP_SECTOR_SIZE, &Transferred);

    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    ASSERT(Unit->IoCount > 0);
    if ((--Unit->IoCount == 0) && (Unit->State == UnitRemoving))
        KeSetEvent(&Unit->IoIdle, IO_NO_INCREMENT, FALSE);
    KeReleaseInStackQueuedSpinLock(&LockHandle);

    if (!NT_SUCCESS(Status) || (Transferred != Length))
    {
        DPRINT1("vdiskmp: reading %lu bytes at sector %I64u gave 0x%08lx, %lu bytes\n",
                Length, Lba, Status, Transferred);
        VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_MEDIUM_ERROR, SCSI_ADSENSE_UNRECOVERED_ERROR, 0);
        return;
    }

    Srb->DataTransferLength = Length;
    Srb->ScsiStatus = SCSISTAT_GOOD;
    VdiskmpComplete(Adapter, Srb, SRB_STATUS_SUCCESS);
}

static
VOID
NTAPI
VdiskmpWorker(
    _In_ PVOID Context)
{
    PVDISKMP_UNIT Unit = Context;
    PVDISKMP_ADAPTER Adapter = Unit->Adapter;
    PVDISKMP_SRB_EXTENSION Extension;
    KLOCK_QUEUE_HANDLE LockHandle;
    PLIST_ENTRY Entry;

    for (;;)
    {
        KeWaitForSingleObject(&Unit->QueueEvent, Executive, KernelMode, FALSE, NULL);
        for (;;)
        {
            KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
            Entry = IsListEmpty(&Unit->Queue) ? NULL : RemoveHeadList(&Unit->Queue);
            if ((Entry == NULL) && Unit->Stopping)
            {
                KeReleaseInStackQueuedSpinLock(&LockHandle);
                PsTerminateSystemThread(STATUS_SUCCESS);
            }
            KeReleaseInStackQueuedSpinLock(&LockHandle);
            if (Entry == NULL)
                break;

            Extension = CONTAINING_RECORD(Entry, VDISKMP_SRB_EXTENSION, Entry);
            VdiskmpProcessRead(Adapter, Unit, Extension->Srb);
        }
    }
}

static
VOID
VdiskmpStopWorker(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PVDISKMP_UNIT Unit)
{
    KLOCK_QUEUE_HANDLE LockHandle;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Unit->Worker == NULL)
        return;

    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    Unit->Stopping = TRUE;
    KeReleaseInStackQueuedSpinLock(&LockHandle);
    KeSetEvent(&Unit->QueueEvent, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(Unit->Worker, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(Unit->Worker);
    Unit->Worker = NULL;
    ASSERT(IsListEmpty(&Unit->Queue));
}

static
VOID
VdiskmpExecuteScsi(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    KLOCK_QUEUE_HANDLE LockHandle;
    PVDISKMP_UNIT Unit;
    VDISKMP_UNIT_STATE State;

    if ((Srb->PathId != 0) || (Srb->TargetId >= VDISKMP_MAX_TARGETS) || (Srb->Lun != 0))
    {
        VdiskmpComplete(Adapter, Srb, SRB_STATUS_SELECTION_TIMEOUT);
        return;
    }

    Unit = &Adapter->Units[Srb->TargetId];
    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    State = Unit->State;
    if ((State == UnitRetired) && (Srb->Cdb[0] == SCSIOP_INQUIRY))
        Unit->State = UnitFree;
    KeReleaseInStackQueuedSpinLock(&LockHandle);
    if (State != UnitPresent)
    {
        VdiskmpComplete(Adapter, Srb, SRB_STATUS_SELECTION_TIMEOUT);
        return;
    }

    switch (Srb->Cdb[0])
    {
        case SCSIOP_INQUIRY:
            VdiskmpInquiry(Adapter, Unit, Srb);
            break;

        case SCSIOP_TEST_UNIT_READY:
            if (Unit->Ejected)
                VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_NOT_READY, SCSI_ADSENSE_NO_MEDIA_IN_DEVICE, 0);
            else
                VdiskmpComplete(Adapter, Srb, SRB_STATUS_SUCCESS);
            break;

        case SCSIOP_REQUEST_SENSE:
        {
            UCHAR Sense[18] = { SCSI_SENSE_ERRORCODE_FIXED_CURRENT, 0, 0, 0, 0, 0, 0, 10 };

            VdiskmpCompleteData(Adapter, Srb, Sense, sizeof(Sense));
            break;
        }

        case SCSIOP_READ_CAPACITY:
            VdiskmpReadCapacity(Adapter, Unit, Srb, FALSE);
            break;

        case SCSIOP_SERVICE_ACTION_IN16:
            if ((Srb->Cdb[1] & 0x1F) == SERVICE_ACTION_READ_CAPACITY16)
                VdiskmpReadCapacity(Adapter, Unit, Srb, TRUE);
            else
                VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0);
            break;

        case SCSIOP_READ:
        case SCSIOP_READ12:
        case SCSIOP_READ16:
            VdiskmpQueueRead(Adapter, Unit, Srb);
            break;

        case SCSIOP_WRITE:
        case SCSIOP_WRITE12:
        case SCSIOP_WRITE16:
        case SCSIOP_WRITE_VERIFY:
            VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_DATA_PROTECT, SCSI_ADSENSE_WRITE_PROTECT, 0);
            break;

        case SCSIOP_READ_TOC:
            VdiskmpReadToc(Adapter, Unit, Srb);
            break;

        case SCSIOP_GET_CONFIGURATION:
            VdiskmpGetConfiguration(Adapter, Unit, Srb);
            break;

        case SCSIOP_GET_EVENT_STATUS:
            VdiskmpGetEventStatus(Adapter, Unit, Srb);
            break;

        case SCSIOP_MODE_SENSE:
        case SCSIOP_MODE_SENSE10:
            VdiskmpModeSense(Adapter, Unit, Srb);
            break;

        case SCSIOP_MODE_SELECT:
        case SCSIOP_MODE_SELECT10:
        case SCSIOP_SYNCHRONIZE_CACHE:
        case SCSIOP_SEEK:
            VdiskmpComplete(Adapter, Srb, SRB_STATUS_SUCCESS);
            break;

        case SCSIOP_MEDIUM_REMOVAL:
            KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
            Unit->Prevent = (Srb->Cdb[4] & 1) != 0;
            KeReleaseInStackQueuedSpinLock(&LockHandle);
            VdiskmpComplete(Adapter, Srb, SRB_STATUS_SUCCESS);
            break;

        case SCSIOP_START_STOP_UNIT:
            VdiskmpStartStop(Adapter, Unit, Srb);
            break;

        default:
            VdiskmpCompleteSense(Adapter, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_COMMAND, 0);
            break;
    }
}

static
BOOLEAN
NTAPI
VdiskmpHwStartIo(
    _In_ PVOID DeviceExtension,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PVDISKMP_ADAPTER Adapter = DeviceExtension;

    switch (Srb->Function)
    {
        case SRB_FUNCTION_EXECUTE_SCSI:
            VdiskmpExecuteScsi(Adapter, Srb);
            break;

        case SRB_FUNCTION_RESET_BUS:
        case SRB_FUNCTION_RESET_DEVICE:
        case SRB_FUNCTION_RESET_LOGICAL_UNIT:
        case SRB_FUNCTION_ABORT_COMMAND:
        case SRB_FUNCTION_FLUSH:
        case SRB_FUNCTION_SHUTDOWN:
        case SRB_FUNCTION_POWER:
            VdiskmpComplete(Adapter, Srb, SRB_STATUS_SUCCESS);
            break;

        default:
            VdiskmpComplete(Adapter, Srb, SRB_STATUS_INVALID_REQUEST);
            break;
    }
    return TRUE;
}

static
NTSTATUS
VdiskmpAttach(
    _In_ PVDISKMP_ADAPTER Adapter,
    _Inout_ PVDISKMP_REQUEST Request)
{
    KLOCK_QUEUE_HANDLE LockHandle;
    PVDISKMP_UNIT Unit = NULL;
    HANDLE Thread;
    ULONG Target;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if ((Request->FileObject == NULL) || (Request->Size < VDISKMP_SECTOR_SIZE))
        return STATUS_INVALID_PARAMETER;

    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    for (Target = 0; Target < VDISKMP_MAX_TARGETS; Target++)
    {
        if (Adapter->Units[Target].State == UnitFree)
        {
            Unit = &Adapter->Units[Target];
            Unit->State = UnitRemoving;
            break;
        }
    }
    KeReleaseInStackQueuedSpinLock(&LockHandle);
    if (Unit == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    ASSERT(Unit->Worker == NULL && Unit->IoCount == 0 && IsListEmpty(&Unit->Queue));
    Unit->Stopping = FALSE;
    Unit->Prevent = FALSE;
    Unit->Ejected = FALSE;
    Unit->Sectors = Request->Size / VDISKMP_SECTOR_SIZE;
    KeInitializeEvent(&Unit->QueueEvent, SynchronizationEvent, FALSE);

    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, VdiskmpWorker, Unit);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(Thread, SYNCHRONIZE, *PsThreadType, KernelMode,
                                           (PVOID *)&Unit->Worker, NULL);
        ZwClose(Thread);
    }
    if (!NT_SUCCESS(Status))
    {
        KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
        Unit->State = UnitFree;
        KeReleaseInStackQueuedSpinLock(&LockHandle);
        return Status;
    }

    ObReferenceObject(Request->FileObject);
    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    Unit->FileObject = Request->FileObject;
    Unit->Serial = ++Adapter->NextSerial;
    Adapter->EjectPending &= ~(1UL << Target);
    Unit->State = UnitPresent;
    KeReleaseInStackQueuedSpinLock(&LockHandle);

    Request->Target = Target;
    StorPortNotification(BusChangeDetected, Adapter, 0);
    return STATUS_SUCCESS;
}

static
NTSTATUS
VdiskmpDetach(
    _In_ PVDISKMP_ADAPTER Adapter,
    _In_ ULONG Target,
    _In_ BOOLEAN Notify)
{
    KLOCK_QUEUE_HANDLE LockHandle;
    PVDISKMP_UNIT Unit;
    PFILE_OBJECT FileObject;
    BOOLEAN Wait;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Target >= VDISKMP_MAX_TARGETS)
        return STATUS_INVALID_PARAMETER;

    Unit = &Adapter->Units[Target];
    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    if (Unit->State != UnitPresent)
    {
        KeReleaseInStackQueuedSpinLock(&LockHandle);
        return STATUS_DEVICE_NOT_READY;
    }
    Unit->State = UnitRemoving;
    KeInitializeEvent(&Unit->IoIdle, NotificationEvent, FALSE);
    Wait = (Unit->IoCount != 0);
    Adapter->EjectPending &= ~(1UL << Target);
    KeReleaseInStackQueuedSpinLock(&LockHandle);

    if (Notify)
        StorPortNotification(BusChangeDetected, Adapter, 0);
    if (Wait)
        KeWaitForSingleObject(&Unit->IoIdle, Executive, KernelMode, FALSE, NULL);
    VdiskmpStopWorker(Adapter, Unit);

    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    ASSERT(Unit->IoCount == 0);
    FileObject = Unit->FileObject;
    Unit->FileObject = NULL;
    Unit->State = UnitRetired;
    KeReleaseInStackQueuedSpinLock(&LockHandle);

    ObDereferenceObject(FileObject);
    if (Notify)
        StorPortNotification(BusChangeDetected, Adapter, 0);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
VdiskmpHwProcessServiceRequest(
    _In_ PVOID DeviceExtension,
    _In_ PVOID Context)
{
    PVDISKMP_ADAPTER Adapter = DeviceExtension;
    PIRP Irp = Context;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVDISKMP_REQUEST Request = Irp->AssociatedIrp.SystemBuffer;
    KLOCK_QUEUE_HANDLE LockHandle;
    NTSTATUS Status;
    ULONG Target;

    Irp->IoStatus.Information = 0;
    if ((Irp->RequestorMode != KernelMode) ||
        (Request == NULL) ||
        (Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Request)) ||
        (Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Request)) ||
        (Request->Signature != VDISKMP_SIGNATURE))
    {
        Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        StorPortCompleteServiceIrp(Adapter, Irp);
        return;
    }

    switch (Request->Function)
    {
        case VDISKMP_FUNCTION_QUERY:
            Status = STATUS_SUCCESS;
            break;

        case VDISKMP_FUNCTION_ATTACH:
            Status = VdiskmpAttach(Adapter, Request);
            break;

        case VDISKMP_FUNCTION_DETACH:
            Status = VdiskmpDetach(Adapter, Request->Target, TRUE);
            break;

        case VDISKMP_FUNCTION_WAIT_EJECT:
            KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
            if (Adapter->EjectIrp != NULL)
            {
                Status = STATUS_DEVICE_BUSY;
            }
            else if (Adapter->EjectPending != 0)
            {
                for (Target = 0; !(Adapter->EjectPending & (1UL << Target)); Target++);
                Adapter->EjectPending &= ~(1UL << Target);
                Request->Target = Target;
                Status = STATUS_SUCCESS;
            }
            else
            {
                Adapter->EjectIrp = Irp;
                Status = STATUS_PENDING;
            }
            KeReleaseInStackQueuedSpinLock(&LockHandle);
            if (Status == STATUS_PENDING)
                return;
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

    if (NT_SUCCESS(Status))
        Irp->IoStatus.Information = sizeof(*Request);
    Irp->IoStatus.Status = Status;
    StorPortCompleteServiceIrp(Adapter, Irp);
}

static
VOID
NTAPI
VdiskmpHwCompleteServiceIrp(
    _In_ PVOID DeviceExtension)
{
    PVDISKMP_ADAPTER Adapter = DeviceExtension;
    KLOCK_QUEUE_HANDLE LockHandle;
    PIRP Irp;

    KeAcquireInStackQueuedSpinLock(&Adapter->Lock, &LockHandle);
    Irp = Adapter->EjectIrp;
    Adapter->EjectIrp = NULL;
    KeReleaseInStackQueuedSpinLock(&LockHandle);

    if (Irp != NULL)
    {
        Irp->IoStatus.Status = STATUS_CANCELLED;
        Irp->IoStatus.Information = 0;
        StorPortCompleteServiceIrp(Adapter, Irp);
    }
}

static
ULONG
NTAPI
VdiskmpHwFindAdapter(
    _In_ PVOID DeviceExtension,
    _In_ PVOID HwContext,
    _In_ PVOID BusInformation,
    _In_z_ PCHAR ArgumentString,
    _Inout_ PPORT_CONFIGURATION_INFORMATION ConfigInfo,
    _In_ PBOOLEAN Reserved3)
{
    PVDISKMP_ADAPTER Adapter = DeviceExtension;
    ULONG Target;

    UNREFERENCED_PARAMETER(HwContext);
    UNREFERENCED_PARAMETER(BusInformation);
    UNREFERENCED_PARAMETER(ArgumentString);
    UNREFERENCED_PARAMETER(Reserved3);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!Adapter->Initialized)
    {
        KeInitializeSpinLock(&Adapter->Lock);
        for (Target = 0; Target < VDISKMP_MAX_TARGETS; Target++)
        {
            Adapter->Units[Target].Adapter = Adapter;
            Adapter->Units[Target].State = UnitFree;
            InitializeListHead(&Adapter->Units[Target].Queue);
        }
        Adapter->Initialized = TRUE;
    }

    ConfigInfo->VirtualDevice = TRUE;
    ConfigInfo->MaximumTransferLength = VDISKMP_MAX_TRANSFER;
    ConfigInfo->NumberOfPhysicalBreaks = SP_UNINITIALIZED_VALUE;
    ConfigInfo->AlignmentMask = 0;
    ConfigInfo->NumberOfBuses = 1;
    ConfigInfo->MaximumNumberOfTargets = VDISKMP_MAX_TARGETS;
    ConfigInfo->MaximumNumberOfLogicalUnits = 1;
    ConfigInfo->CachesData = FALSE;
    ConfigInfo->MapBuffers = STOR_MAP_ALL_BUFFERS_INCLUDING_READ_WRITE;
    ConfigInfo->SynchronizationModel = StorSynchronizeFullDuplex;
    ConfigInfo->WmiDataProvider = FALSE;
    return SP_RETURN_FOUND;
}

static
BOOLEAN
NTAPI
VdiskmpHwInitialize(
    _In_ PVOID DeviceExtension)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
    return TRUE;
}

static
BOOLEAN
NTAPI
VdiskmpHwResetBus(
    _In_ PVOID DeviceExtension,
    _In_ ULONG PathId)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
    UNREFERENCED_PARAMETER(PathId);
    return TRUE;
}

static
SCSI_ADAPTER_CONTROL_STATUS
NTAPI
VdiskmpHwAdapterControl(
    _In_ PVOID DeviceExtension,
    _In_ SCSI_ADAPTER_CONTROL_TYPE ControlType,
    _In_ PVOID Parameters)
{
    PSCSI_SUPPORTED_CONTROL_TYPE_LIST List = Parameters;

    UNREFERENCED_PARAMETER(DeviceExtension);

    switch (ControlType)
    {
        case ScsiQuerySupportedControlTypes:
            if (List->MaxControlType > ScsiStopAdapter)
                List->SupportedTypeList[ScsiStopAdapter] = TRUE;
            if (List->MaxControlType > ScsiRestartAdapter)
                List->SupportedTypeList[ScsiRestartAdapter] = TRUE;
            return ScsiAdapterControlSuccess;

        case ScsiStopAdapter:
        case ScsiRestartAdapter:
            return ScsiAdapterControlSuccess;

        default:
            return ScsiAdapterControlUnsuccessful;
    }
}

static
VOID
NTAPI
VdiskmpHwFreeAdapterResources(
    _In_ PVOID DeviceExtension)
{
    PVDISKMP_ADAPTER Adapter = DeviceExtension;
    ULONG Target;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Adapter->EjectIrp == NULL);

    if (!Adapter->Initialized)
        return;
    for (Target = 0; Target < VDISKMP_MAX_TARGETS; Target++)
    {
        if (Adapter->Units[Target].State == UnitPresent)
            VdiskmpDetach(Adapter, Target, FALSE);
        ASSERT(Adapter->Units[Target].FileObject == NULL);
        ASSERT(Adapter->Units[Target].Worker == NULL);
    }
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    HW_INITIALIZATION_DATA InitData;

    RtlZeroMemory(&InitData, sizeof(InitData));
    InitData.HwInitializationDataSize = sizeof(InitData);
    InitData.AdapterInterfaceType = Internal;
    InitData.HwInitialize = VdiskmpHwInitialize;
    InitData.HwStartIo = VdiskmpHwStartIo;
    InitData.HwFindAdapter = VdiskmpHwFindAdapter;
    InitData.HwResetBus = VdiskmpHwResetBus;
    InitData.HwAdapterControl = VdiskmpHwAdapterControl;
    InitData.HwFreeAdapterResources = VdiskmpHwFreeAdapterResources;
    InitData.HwProcessServiceRequest = VdiskmpHwProcessServiceRequest;
    InitData.HwCompleteServiceIrp = VdiskmpHwCompleteServiceIrp;
    InitData.DeviceExtensionSize = sizeof(VDISKMP_ADAPTER);
    InitData.SrbExtensionSize = sizeof(VDISKMP_SRB_EXTENSION);
    InitData.MapBuffers = STOR_MAP_ALL_BUFFERS_INCLUDING_READ_WRITE;
    InitData.TaggedQueuing = TRUE;
    InitData.AutoRequestSense = TRUE;
    InitData.MultipleRequestPerLu = TRUE;
    InitData.FeatureSupport = STOR_FEATURE_VIRTUAL_MINIPORT;
    InitData.SrbTypeFlags = SRB_TYPE_FLAG_SCSI_REQUEST_BLOCK;
    return StorPortInitialize(DriverObject, RegistryPath, &InitData, NULL);
}
