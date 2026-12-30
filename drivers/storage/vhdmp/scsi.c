/*
 * PROJECT:     LiberNT VHD Loopback Controller
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     SCSI targets of the virtual DVD drive and the virtual disk, pass-through and storage properties
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "vhdmp.h"

#define NDEBUG
#include <debug.h>

#define KEEP_LENGTH MAXULONG

static const CHAR VhdmpVendor[] = "Msft    ";
static const CHAR VhdmpIdVendor[] = "MSFT    ";
static const CHAR VhdmpCdProduct[] = "Virtual DVD-ROM ";
static const CHAR VhdmpDiskProduct[] = "Virtual Disk    ";
static const CHAR VhdmpRevision[] = "1.0 ";
static const UCHAR VhdmpIsoIdentifier[16] =
    { 0x73, 0x05, 0xE3, 0x43, 0x77, 0x03, 0x54, 0x46, 0x94, 0x95, 0x7D, 0x7C, 0xED, 0x62, 0x4A, 0x7D };
static const UCHAR VhdmpProviderIdentifier[16] =
    { 0x15, 0x8F, 0xA9, 0x89, 0x28, 0xC9, 0x8B, 0x4D, 0x94, 0xCD, 0xEF, 0x51, 0xFA, 0xA9, 0x9D, 0x33 };
static const UCHAR VhdmpCopyPage[36] =
    { 0x00, 0x00, 0x00, 0x20, 0x4D, 0x1F, 0x83, 0x84, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00 };
static const UCHAR VhdmpAdapterDescriptor[32] =
    { 0x20, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
      0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x01, 0x01, 0x0F, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00 };
static const UCHAR VhdmpDvdPhysical[21] =
    { 0x08, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00 };

#define DEVICE_DESCRIPTOR_SIZE 0x18C
#define DEVICE_DESCRIPTOR_STRINGS 0x28

typedef struct _VHDMP_PASS_THROUGH32
{
    USHORT Length;
    UCHAR ScsiStatus;
    UCHAR PathId;
    UCHAR TargetId;
    UCHAR Lun;
    UCHAR CdbLength;
    UCHAR SenseInfoLength;
    UCHAR DataIn;
    ULONG DataTransferLength;
    ULONG TimeOutValue;
    ULONG DataBuffer;
    ULONG SenseInfoOffset;
    UCHAR Cdb[16];
} VHDMP_PASS_THROUGH32, *PVHDMP_PASS_THROUGH32;

C_ASSERT(sizeof(VHDMP_PASS_THROUGH32) == 44);

static VOID PutBe16(PUCHAR p, ULONG v) { p[0] = (UCHAR)(v >> 8); p[1] = (UCHAR)v; }
static VOID PutBe32(PUCHAR p, ULONG v) { p[0] = (UCHAR)(v >> 24); p[1] = (UCHAR)(v >> 16); p[2] = (UCHAR)(v >> 8); p[3] = (UCHAR)v; }
static VOID PutBe64(PUCHAR p, ULONG64 v) { PutBe32(p, (ULONG)(v >> 32)); PutBe32(p + 4, (ULONG)v); }
static ULONG GetBe16(const UCHAR *p) { return ((ULONG)p[0] << 8) | p[1]; }
static ULONG GetBe32(const UCHAR *p) { return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3]; }
static ULONG64 GetBe64(const UCHAR *p) { return ((ULONG64)GetBe32(p) << 32) | GetBe32(p + 4); }

static
VOID
ScsiGood(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _In_ ULONG Length)
{
    ASSERT(Length <= Srb->DataTransferLength);
    Srb->DataTransferLength = Length;
    Srb->ScsiStatus = SCSISTAT_GOOD;
    Srb->SrbStatus = SRB_STATUS_SUCCESS;
    if (Disk->IsDisk)
        Disk->SenseValid = FALSE;
}

static
VOID
ScsiReturn(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    Length = min(Length, Srb->DataTransferLength);
    if (Length)
        RtlCopyMemory(Buffer, Data, Length);
    ScsiGood(Disk, Srb, Length);
}

static
VOID
ScsiNoSense(
    _Inout_ PSCSI_REQUEST_BLOCK Srb)
{
    Srb->ScsiStatus = SCSISTAT_CHECK_CONDITION;
    Srb->SrbStatus = SRB_STATUS_ERROR;
}

static
VOID
ScsiUnsupported(
    _Inout_ PSCSI_REQUEST_BLOCK Srb)
{
    Srb->ScsiStatus = SCSISTAT_CHECK_CONDITION;
    Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
}

static
VOID
ScsiSense(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _In_ UCHAR Key,
    _In_ UCHAR Asc,
    _In_ UCHAR Ascq,
    _In_ ULONG Length)
{
    UCHAR Sense[VHDMP_SENSE_LENGTH];
    ULONG Copy;

    RtlZeroMemory(Sense, sizeof(Sense));
    Sense[0] = SCSI_SENSE_ERRORCODE_FIXED_CURRENT;
    Sense[2] = Key;
    Sense[7] = VHDMP_SENSE_LENGTH - 8;
    Sense[12] = Asc;
    Sense[13] = Ascq;
    RtlCopyMemory(Disk->Sense, Sense, sizeof(Sense));
    Disk->SenseValid = TRUE;

    if (Length != KEEP_LENGTH)
    {
        ASSERT(Length <= Srb->DataTransferLength);
        Srb->DataTransferLength = Length;
    }
    Srb->ScsiStatus = SCSISTAT_CHECK_CONDITION;
    Srb->SrbStatus = SRB_STATUS_ERROR;
    if (Srb->SenseInfoBuffer && Srb->SenseInfoBufferLength && !(Srb->SrbFlags & SRB_FLAGS_DISABLE_AUTOSENSE))
    {
        Copy = min(Srb->SenseInfoBufferLength, sizeof(Sense));
        RtlCopyMemory(Srb->SenseInfoBuffer, Sense, Copy);
        Srb->SenseInfoBufferLength = (UCHAR)Copy;
        Srb->SrbStatus |= SRB_STATUS_AUTOSENSE_VALID;
    }
}

static
VOID
ScsiNoSenseData(
    _Inout_ PSCSI_REQUEST_BLOCK Srb)
{
    UCHAR Copy;

    ASSERT(SRB_STATUS(Srb->SrbStatus) == SRB_STATUS_SUCCESS);
    if (!Srb->SenseInfoBuffer || !Srb->SenseInfoBufferLength || (Srb->SrbFlags & SRB_FLAGS_DISABLE_AUTOSENSE))
        return;
    Copy = (UCHAR)min(Srb->SenseInfoBufferLength, VHDMP_SENSE_LENGTH);
    RtlZeroMemory(Srb->SenseInfoBuffer, Copy);
    ((PUCHAR)Srb->SenseInfoBuffer)[0] = SCSI_SENSE_ERRORCODE_FIXED_CURRENT;
    if (Copy > 7)
        ((PUCHAR)Srb->SenseInfoBuffer)[7] = VHDMP_SENSE_LENGTH - 8;
    Srb->SenseInfoBufferLength = Copy;
    Srb->SrbStatus |= SRB_STATUS_AUTOSENSE_VALID;
}

static
VOID
ScsiNotReady(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb)
{
    ASSERT(Disk->MediaState != VHDMP_MEDIA_PRESENT);
    ScsiSense(Disk, Srb, SCSI_SENSE_NOT_READY, SCSI_ADSENSE_NO_MEDIA_IN_DEVICE,
              Disk->MediaState == VHDMP_MEDIA_TRAY_OPEN ? 0x02 : 0x01, 0);
}

static
VOID
ScsiRequestSense(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    UCHAR Data[VHDMP_SENSE_LENGTH];

    RtlZeroMemory(Data, sizeof(Data));
    if (Disk->SenseValid)
    {
        RtlCopyMemory(Data, Disk->Sense, sizeof(Data));
    }
    else
    {
        Data[0] = SCSI_SENSE_ERRORCODE_FIXED_CURRENT;
        Data[7] = VHDMP_SENSE_LENGTH - 8;
    }
    ScsiReturn(Disk, Srb, Buffer, Data, min(sizeof(Data), Srb->Cdb[4]));
    Disk->SenseValid = FALSE;
}

ULONG
VhdmpInquiry(
    _In_ PVHDMP_DISK Disk,
    _Out_writes_bytes_(36) PUCHAR Data)
{
    RtlZeroMemory(Data, 36);
    if (Disk->IsDisk)
    {
        Data[0] = DIRECT_ACCESS_DEVICE;
        Data[2] = 0x05;
        Data[7] = 0x02;
    }
    else
    {
        Data[0] = READ_ONLY_DIRECT_ACCESS_DEVICE;
        Data[1] = 0x80;
    }
    Data[3] = 0x02;
    Data[4] = 36 - 5;
    RtlCopyMemory(&Data[8], VhdmpVendor, 8);
    RtlCopyMemory(&Data[16], Disk->IsDisk ? VhdmpDiskProduct : VhdmpCdProduct, 16);
    RtlCopyMemory(&Data[32], VhdmpRevision, 4);
    return 36;
}

static
ULONG
DeviceIdentifiers(
    _In_ PVHDMP_DISK Disk,
    _Out_writes_bytes_(48) PUCHAR Data)
{
    const UCHAR *Id = Disk->IsDisk ? (const UCHAR *)&Disk->Image->VirtualDiskId : VhdmpIsoIdentifier;

    Data[0] = 0x01;
    Data[1] = 0x01;
    Data[2] = 0x00;
    Data[3] = 0x18;
    RtlCopyMemory(Data + 4, VhdmpIdVendor, 8);
    RtlCopyMemory(Data + 12, Id, 16);
    if (!Disk->IsDisk)
        return 28;
    Data[28] = 0x01;
    Data[29] = 0x03;
    Data[30] = 0x00;
    Data[31] = 0x10;
    Data[32] = 0x60;
    Data[33] = 0x02;
    Data[34] = 0x24;
    Data[35] = 0x80;
    RtlCopyMemory(Data + 36, Id, 6);
    RtlCopyMemory(Data + 42, Id + 10, 6);
    return 48;
}

static
ULONG
UnmapGranularity(
    _In_ PVHDMP_DISK Disk)
{
    ULONG BlockSize = Disk->Image->BlockSize ? Disk->Image->BlockSize : 2 * VHDMP_MB;

    ASSERT(Disk->SectorSize && BlockSize >= Disk->SectorSize);
    return BlockSize / Disk->SectorSize;
}

static
VOID
ScsiInquiry(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    static const UCHAR CdPages[] = { 0x00, 0x83 };
    static const UCHAR DiskPages[] = { 0x00, 0x83, 0x8F, 0xB0, 0xB1, 0xB2, 0xCE, 0xCF };
    const UCHAR *Cdb = Srb->Cdb;
    const UCHAR *Pages = Disk->IsDisk ? DiskPages : CdPages;
    ULONG Count = Disk->IsDisk ? sizeof(DiskPages) : sizeof(CdPages);
    ULONG Alloc = GetBe16(&Cdb[3]), Length;
    UCHAR Data[64];

    RtlZeroMemory(Data, sizeof(Data));
    if (!(Cdb[1] & 0x01))
    {
        Length = VhdmpInquiry(Disk, Data);
        ScsiReturn(Disk, Srb, Buffer, Data, min(Length, Alloc));
        return;
    }

    Data[0] = Disk->IsDisk ? DIRECT_ACCESS_DEVICE : READ_ONLY_DIRECT_ACCESS_DEVICE;
    Data[1] = Cdb[2];
    switch (Cdb[2])
    {
        case 0x00:
            RtlCopyMemory(Data + 4, Pages, Count);
            Length = 4 + Count;
            break;
        case 0x83:
            Length = 4 + DeviceIdentifiers(Disk, Data + 4);
            break;
        case 0x8F:
            Length = Disk->IsDisk ? 4 + sizeof(VhdmpCopyPage) : 0;
            RtlCopyMemory(Data + 4, VhdmpCopyPage, sizeof(VhdmpCopyPage));
            break;
        case 0xB0:
            Length = Disk->IsDisk ? 64 : 0;
            Data[5] = 0x01;
            PutBe32(Data + 20, 0xFFFFFFFF);
            PutBe32(Data + 24, 0x00001000);
            if (Disk->IsDisk)
                PutBe32(Data + 28, UnmapGranularity(Disk));
            Data[32] = 0x80;
            PutBe32(Data + 40, 0x00004000);
            break;
        case 0xB1:
            Length = Disk->IsDisk ? 64 : 0;
            break;
        case 0xB2:
            Length = Disk->IsDisk ? 8 : 0;
            Data[4] = 0x01;
            Data[5] = 0x80;
            Data[6] = 0x02;
            break;
        case 0xCE:
            Length = Disk->IsDisk ? 8 : 0;
            Data[4] = 0x01;
            Data[5] = 0x01;
            break;
        case 0xCF:
            Length = Disk->IsDisk ? 24 : 0;
            Data[4] = 0x01;
            RtlCopyMemory(Data + 8, VhdmpProviderIdentifier, 16);
            break;
        default:
            Length = 0;
            break;
    }
    if (!Length)
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, Disk->IsDisk ? KEEP_LENGTH : 0);
        return;
    }
    PutBe16(Data + 2, Length - 4);
    ScsiReturn(Disk, Srb, Buffer, Data, min(Length, Alloc));
}

static
VOID
ScsiReportLuns(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    UCHAR Data[16];

    RtlZeroMemory(Data, sizeof(Data));
    Data[3] = 8;
    Data[9] = (UCHAR)Disk->Lun;
    ScsiReturn(Disk, Srb, Buffer, Data, min(sizeof(Data), GetBe32(&Srb->Cdb[6])));
}

static
VOID
ScsiTransfer(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Inout_updates_bytes_(Srb->DataTransferLength) PUCHAR Buffer,
    _In_ BOOLEAN Write)
{
    const UCHAR *Cdb = Srb->Cdb;
    ULONG64 Lba;
    ULONG Blocks, Length;
    NTSTATUS Status;

    ASSERT(Disk->SectorSize && Disk->Image);

    switch (Cdb[0])
    {
        case SCSIOP_READ6:
        case SCSIOP_WRITE6:
            Lba = ((ULONG)(Cdb[1] & 0x1F) << 16) | ((ULONG)Cdb[2] << 8) | Cdb[3];
            Blocks = Cdb[4] ? Cdb[4] : 256;
            break;
        case SCSIOP_READ:
        case SCSIOP_WRITE:
            Lba = GetBe32(&Cdb[2]);
            Blocks = GetBe16(&Cdb[7]);
            break;
        case SCSIOP_READ12:
        case SCSIOP_WRITE12:
            Lba = GetBe32(&Cdb[2]);
            Blocks = GetBe32(&Cdb[6]);
            break;
        default:
            ASSERT(Cdb[0] == SCSIOP_READ16 || Cdb[0] == SCSIOP_WRITE16);
            Lba = GetBe64(&Cdb[2]);
            Blocks = GetBe32(&Cdb[10]);
            break;
    }

    if (Lba > Disk->SectorCount || Blocks > Disk->SectorCount - Lba)
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_BLOCK, 0, KEEP_LENGTH);
        return;
    }
    if ((ULONG64)Blocks * Disk->SectorSize > Srb->DataTransferLength)
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, KEEP_LENGTH);
        return;
    }
    if (Write && Disk->ReadOnly)
    {
        ScsiNoSense(Srb);
        return;
    }
    if (!Blocks)
    {
        ScsiGood(Disk, Srb, 0);
        return;
    }

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Length = Blocks * Disk->SectorSize;
    if (Write)
        Status = VhdmpImageWrite(Disk->Image, Lba * Disk->SectorSize, Length, Buffer);
    else
        Status = VhdmpImageRead(Disk->Image, Lba * Disk->SectorSize, Length, Buffer);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("vhdmp: %s of %I64u+%lu failed: 0x%08lx\n", Write ? "write" : "read", Lba, Blocks, Status);
        ScsiSense(Disk, Srb, SCSI_SENSE_MEDIUM_ERROR, SCSI_ADSENSE_NO_SENSE, 0, 0);
        return;
    }
    ScsiGood(Disk, Srb, Length);
}

static
VOID
CdPutAddress(
    _Out_writes_bytes_(4) PUCHAR Buffer,
    _In_ ULONG Lba,
    _In_ BOOLEAN Msf)
{
    ULONG Frames;

    if (!Msf)
    {
        PutBe32(Buffer, Lba);
        return;
    }
    Frames = Lba + 150;
    Buffer[0] = 0;
    Buffer[1] = (UCHAR)(Frames / (75 * 60));
    Buffer[2] = (UCHAR)((Frames / 75) % 60);
    Buffer[3] = (UCHAR)(Frames % 75);
}

static
ULONG
CdLastLba(
    _In_ PVHDMP_DISK Disk)
{
    ASSERT(Disk->SectorCount);
    return Disk->SectorCount - 1 > MAXULONG ? MAXULONG : (ULONG)(Disk->SectorCount - 1);
}

static
VOID
CdReadToc(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    const UCHAR *Cdb = Srb->Cdb;
    BOOLEAN Msf = (Cdb[1] & 0x02) != 0;
    UCHAR Format = Cdb[2] & 0x0F;
    UCHAR Data[20];
    ULONG Length;

    if (!Format && (Cdb[9] & 0xC0))
        Format = Cdb[9] >> 6;
    RtlZeroMemory(Data, sizeof(Data));
    Data[2] = 1;
    Data[3] = 1;
    if (Format == 0)
    {
        Data[5] = 0x14;
        Data[6] = 1;
        CdPutAddress(&Data[8], 0, Msf);
        Data[13] = 0x14;
        Data[14] = 0xAA;
        CdPutAddress(&Data[16], CdLastLba(Disk), Msf);
        Length = 20;
    }
    else if (Format == 1)
    {
        Data[5] = 0x14;
        Data[6] = 1;
        CdPutAddress(&Data[8], 0, Msf);
        Length = 12;
    }
    else
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, 0);
        return;
    }
    PutBe16(Data, Length - 2);
    ScsiReturn(Disk, Srb, Buffer, Data, min(Length, GetBe16(&Cdb[7])));
}

typedef struct _CD_FEATURE
{
    USHORT Code;
    UCHAR Flags;
    BOOLEAN CurrentWithMedia;
    UCHAR Length;
    UCHAR Data[8];
} CD_FEATURE;

static const CD_FEATURE CdFeatures[] =
{
    { 0x0000, 0x03, FALSE, 8, { 0x00, 0x10, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00 } },
    { 0x0001, 0x0B, FALSE, 8, { 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00 } },
    { 0x0002, 0x07, FALSE, 4, { 0x02, 0x00, 0x00, 0x00 } },
    { 0x0003, 0x07, FALSE, 4, { 0x39, 0x00, 0x00, 0x00 } },
    { 0x0010, 0x00, TRUE, 8, { 0x00, 0x00, 0x08, 0x00, 0x00, 0x10, 0x01, 0x00 } },
    { 0x001E, 0x08, FALSE, 4, { 0x00, 0x00, 0x00, 0x00 } },
    { 0x001F, 0x04, TRUE, 4, { 0x00, 0x00, 0x00, 0x00 } },
    { 0x0100, 0x03, FALSE, 0, { 0 } },
    { 0x0105, 0x07, FALSE, 4, { 0x01, 0x00, 0x02, 0x00 } },
    { 0x0107, 0x14, TRUE, 4, { 0x10, 0x00, 0x00, 0x00 } },
};

static
VOID
CdGetConfiguration(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    const UCHAR *Cdb = Srb->Cdb;
    UCHAR Type = Cdb[1] & 0x03;
    ULONG Start = GetBe16(&Cdb[2]);
    BOOLEAN Present = Disk->MediaState == VHDMP_MEDIA_PRESENT;
    UCHAR Data[8 + RTL_NUMBER_OF(CdFeatures) * 12];
    ULONG Index, Length = 8;
    UCHAR Flags;

    if (Type == 3)
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, 0);
        return;
    }
    RtlZeroMemory(Data, sizeof(Data));
    PutBe16(Data + 6, Present ? 0x0010 : 0x0000);
    for (Index = 0; Index < RTL_NUMBER_OF(CdFeatures); Index++)
    {
        const CD_FEATURE *Feature = &CdFeatures[Index];

        if (Feature->Code < Start || (Type == 2 && Feature->Code != Start))
            continue;
        Flags = Feature->Flags | ((Feature->CurrentWithMedia && Present) ? 0x01 : 0x00);
        if (Type == 1 && !(Flags & 0x01))
            continue;
        ASSERT(Length + 4 + Feature->Length <= sizeof(Data));
        PutBe16(Data + Length, Feature->Code);
        Data[Length + 2] = Flags;
        Data[Length + 3] = Feature->Length;
        RtlCopyMemory(Data + Length + 4, Feature->Data, Feature->Length);
        if (Feature->Code == 0x0000 && Present)
            Data[Length + 6] = 0x01;
        Length += 4 + Feature->Length;
    }
    PutBe32(Data, Length - 4);
    ScsiReturn(Disk, Srb, Buffer, Data, min(Length, GetBe16(&Cdb[7])));
}

static
VOID
CdEventStatus(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    const UCHAR *Cdb = Srb->Cdb;
    UCHAR Data[8];
    ULONG Class;

    if (!(Cdb[1] & 0x01))
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, 0);
        return;
    }
    RtlZeroMemory(Data, sizeof(Data));
    Data[3] = 0x7E;
    for (Class = 1; Class <= 6 && !(Cdb[4] & (1 << Class)); Class++);
    if (Class > 6)
    {
        Data[1] = 2;
        Data[2] = 0x80;
        ScsiReturn(Disk, Srb, Buffer, Data, min(4, GetBe16(&Cdb[7])));
        return;
    }
    Data[1] = 6;
    Data[2] = (UCHAR)Class;
    if (Class == 2)
        Data[5] = 0x01;
    else if (Class == 4)
        Data[5] = Disk->MediaState == VHDMP_MEDIA_PRESENT ? 0x02 : (Disk->MediaState == VHDMP_MEDIA_TRAY_OPEN ? 0x01 : 0x00);
    ScsiReturn(Disk, Srb, Buffer, Data, min(8, GetBe16(&Cdb[7])));
}

static
VOID
CdModeSense(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    static const UCHAR Page01[12] = { 0x01, 0x0A };
    static const UCHAR Page1A[12] = { 0x1A, 0x0A };
    static const UCHAR Page1D[12] = { 0x1D, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x14, 0x00, 0x0A };
    const UCHAR *Cdb = Srb->Cdb;
    UCHAR Page = Cdb[2] & 0x3F;
    UCHAR Data[8 + 3 * 12];
    ULONG Length = 8;

    RtlZeroMemory(Data, sizeof(Data));
    if (Page == 0x01 || Page == 0x3F)
    {
        RtlCopyMemory(Data + Length, Page01, sizeof(Page01));
        Length += sizeof(Page01);
    }
    if (Page == 0x1A || Page == 0x3F)
    {
        RtlCopyMemory(Data + Length, Page1A, sizeof(Page1A));
        Length += sizeof(Page1A);
    }
    if (Page == 0x1D || Page == 0x3F)
    {
        RtlCopyMemory(Data + Length, Page1D, sizeof(Page1D));
        Length += sizeof(Page1D);
    }
    if (Length == 8)
    {
        Length = min(8, Srb->DataTransferLength);
        RtlZeroMemory(Buffer, Length);
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, Length);
        return;
    }
    PutBe16(Data, Length - 2);
    ScsiReturn(Disk, Srb, Buffer, Data, min(Length, GetBe16(&Cdb[7])));
}

static
VOID
CdDvdStructure(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    static const UCHAR Copyright[8] = { 0x00, 0x06 };
    static const UCHAR Manufacturing[4] = { 0x08, 0x02 };
    const UCHAR *Cdb = Srb->Cdb;
    ULONG Alloc = GetBe16(&Cdb[8]);

    switch (Cdb[7])
    {
        case 0x00:
            ScsiReturn(Disk, Srb, Buffer, VhdmpDvdPhysical, min(sizeof(VhdmpDvdPhysical), Alloc));
            break;
        case 0x01:
            ScsiReturn(Disk, Srb, Buffer, Copyright, min(sizeof(Copyright), Alloc));
            break;
        case 0x04:
            ScsiReturn(Disk, Srb, Buffer, Manufacturing, min(sizeof(Manufacturing), Alloc));
            break;
        default:
            ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, 0);
            break;
    }
}

static
VOID
CdDiscInformation(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    UCHAR Data[34];

    if (Srb->Cdb[1] & 0x07)
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, 0);
        return;
    }
    RtlZeroMemory(Data, sizeof(Data));
    Data[1] = 0x20;
    Data[2] = 0x0E;
    Data[3] = 1;
    Data[4] = 1;
    Data[5] = 1;
    Data[6] = 1;
    Data[7] = 0x20;
    ScsiReturn(Disk, Srb, Buffer, Data, min(sizeof(Data), GetBe16(&Srb->Cdb[7])));
}

static
VOID
CdTrackInformation(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    const UCHAR *Cdb = Srb->Cdb;
    UCHAR Data[40];

    if ((Cdb[1] & 0x03) != 0x01 || GetBe32(&Cdb[2]) != 1)
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_BLOCK, 0, 0);
        return;
    }
    RtlZeroMemory(Data, sizeof(Data));
    Data[1] = 0x2E;
    Data[2] = 1;
    Data[3] = 1;
    Data[5] = 0x04;
    Data[6] = 0x21;
    PutBe32(Data + 20, 0x10);
    PutBe32(Data + 24, CdLastLba(Disk));
    ScsiReturn(Disk, Srb, Buffer, Data, min(sizeof(Data), GetBe16(&Cdb[7])));
}

static
VOID
CdExecute(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Inout_updates_bytes_opt_(Srb->DataTransferLength) PUCHAR Buffer)
{
    static const UCHAR BufferCapacity[12] = { 0x00, 0x0A };
    static const UCHAR Mechanism[8] = { 0 };
    const UCHAR *Cdb = Srb->Cdb;
    UCHAR Data[8];

    switch (Cdb[0])
    {
        case SCSIOP_TEST_UNIT_READY:
        case SCSIOP_READ_CAPACITY:
        case SCSIOP_READ:
        case SCSIOP_READ12:
        case SCSIOP_READ_TOC:
        case SCSIOP_READ_DISC_INFORMATION:
        case SCSIOP_READ_TRACK_INFORMATION:
        case SCSIOP_READ_DVD_STRUCTURE:
            if (Disk->MediaState != VHDMP_MEDIA_PRESENT)
            {
                ScsiNotReady(Disk, Srb);
                return;
            }
            break;
    }

    switch (Cdb[0])
    {
        case SCSIOP_TEST_UNIT_READY:
            Disk->SenseValid = FALSE;
            ScsiGood(Disk, Srb, 0);
            ScsiNoSenseData(Srb);
            break;

        case SCSIOP_MEDIUM_REMOVAL:
            ScsiGood(Disk, Srb, 0);
            break;

        case SCSIOP_REQUEST_SENSE:
            ScsiRequestSense(Disk, Srb, Buffer);
            break;

        case SCSIOP_INQUIRY:
            ScsiInquiry(Disk, Srb, Buffer);
            break;

        case SCSIOP_GET_CONFIGURATION:
            CdGetConfiguration(Disk, Srb, Buffer);
            break;

        case SCSIOP_READ_DISC_INFORMATION:
            CdDiscInformation(Disk, Srb, Buffer);
            break;

        case SCSIOP_READ_TRACK_INFORMATION:
            CdTrackInformation(Disk, Srb, Buffer);
            break;

        case SCSIOP_READ_TOC:
            CdReadToc(Disk, Srb, Buffer);
            break;

        case SCSIOP_MODE_SENSE10:
            CdModeSense(Disk, Srb, Buffer);
            break;

        case SCSIOP_GET_EVENT_STATUS:
            CdEventStatus(Disk, Srb, Buffer);
            break;

        case SCSIOP_READ_DVD_STRUCTURE:
            CdDvdStructure(Disk, Srb, Buffer);
            break;

        case SCSIOP_READ_CAPACITY:
            PutBe32(&Data[0], CdLastLba(Disk));
            PutBe32(&Data[4], Disk->SectorSize);
            ScsiReturn(Disk, Srb, Buffer, Data, 8);
            break;

        case SCSIOP_MECHANISM_STATUS:
            ScsiReturn(Disk, Srb, Buffer, Mechanism, min(sizeof(Mechanism), GetBe16(&Cdb[8])));
            break;

        case SCSIOP_READ_BUFFER_CAPACITY:
            ScsiReturn(Disk, Srb, Buffer, BufferCapacity, min(sizeof(BufferCapacity), GetBe16(&Cdb[7])));
            break;

        case SCSIOP_READ:
        case SCSIOP_READ12:
            ScsiTransfer(Disk, Srb, Buffer, FALSE);
            break;

        case SCSIOP_REPORT_LUNS:
            ScsiReportLuns(Disk, Srb, Buffer);
            break;

        case SCSIOP_START_STOP_UNIT:
            if ((Cdb[4] & 0x03) == 0x02)
                Disk->MediaState = VHDMP_MEDIA_TRAY_OPEN;
            else if ((Cdb[4] & 0x03) == 0x03 && Disk->MediaState == VHDMP_MEDIA_TRAY_OPEN)
                Disk->MediaState = VHDMP_MEDIA_TRAY_CLOSED;
            ScsiGood(Disk, Srb, 0);
            break;

        case SCSIOP_GET_PERFORMANCE:
            if (Cdb[10] == 0x00)
                ScsiUnsupported(Srb);
            else
                ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, 0);
            break;

        default:
            ScsiUnsupported(Srb);
            break;
    }
}

static
VOID
DiskReadCapacity16(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    UCHAR Data[32];
    ULONG Exponent;

    RtlZeroMemory(Data, sizeof(Data));
    PutBe64(Data, Disk->SectorCount - 1);
    PutBe32(Data + 8, Disk->SectorSize);
    for (Exponent = 0; (Disk->SectorSize << Exponent) < Disk->PhysicalSectorSize && Exponent < 15; Exponent++);
    Data[13] = (UCHAR)Exponent;
    Data[14] = 0x80;
    ScsiReturn(Disk, Srb, Buffer, Data, min(sizeof(Data), GetBe32(&Srb->Cdb[10])));
}

static
VOID
DiskLbaStatus(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    ULONG64 Lba = GetBe64(&Srb->Cdb[2]), Run;
    ULONG Alloc = min(GetBe32(&Srb->Cdb[10]), Srb->DataTransferLength), Offset = 8, Count;
    BOOLEAN Allocated;
    NTSTATUS Status;

    if (Lba >= Disk->SectorCount)
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_BLOCK, 0, KEEP_LENGTH);
        return;
    }
    if (Alloc < 24)
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, KEEP_LENGTH);
        return;
    }
    RtlZeroMemory(Buffer, Alloc);
    while (Offset + 16 <= Alloc && Lba < Disk->SectorCount)
    {
        Status = VhdmpImageQueryAllocation(Disk->Image, Lba * Disk->SectorSize,
                                           (Disk->SectorCount - Lba) * Disk->SectorSize, &Allocated, &Run);
        if (!NT_SUCCESS(Status))
        {
            ScsiSense(Disk, Srb, SCSI_SENSE_MEDIUM_ERROR, SCSI_ADSENSE_NO_SENSE, 0, 0);
            return;
        }
        Run /= Disk->SectorSize;
        ASSERT(Run && Run <= Disk->SectorCount - Lba);
        Count = Run > MAXULONG ? MAXULONG : (ULONG)Run;
        PutBe64(Buffer + Offset, Lba);
        PutBe32(Buffer + Offset + 8, Count);
        Buffer[Offset + 12] = Allocated ? 0x00 : 0x01;
        Offset += 16;
        Lba += Count;
    }
    PutBe32(Buffer, Offset - 4);
    ScsiGood(Disk, Srb, Alloc);
}

static
VOID
DiskModeSense(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Out_writes_bytes_(Srb->DataTransferLength) PUCHAR Buffer)
{
    const UCHAR *Cdb = Srb->Cdb;
    BOOLEAN Six = Cdb[0] == SCSIOP_MODE_SENSE;
    UCHAR Page = Cdb[2] & 0x3F, Control = Cdb[2] >> 6;
    UCHAR Data[8 + 12];
    ULONG Header = Six ? 4 : 8, Length, Alloc = Six ? Cdb[4] : GetBe16(&Cdb[7]);

    if (Page != 0x08 && Page != 0x3F)
    {
        ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, KEEP_LENGTH);
        return;
    }
    RtlZeroMemory(Data, sizeof(Data));
    Length = Header + 12;
    Data[Header] = 0x08;
    Data[Header + 1] = 0x0A;
    if (Control != 1)
        Data[Header + 2] = 0x04;
    if (Six)
    {
        Data[0] = (UCHAR)(Length - 1);
        Data[2] = Disk->ReadOnly ? MODE_DSP_WRITE_PROTECT : 0;
    }
    else
    {
        PutBe16(Data, Length - 2);
        Data[3] = Disk->ReadOnly ? MODE_DSP_WRITE_PROTECT : 0;
    }
    ScsiReturn(Disk, Srb, Buffer, Data, min(Length, Alloc));
}

static
VOID
DiskExecute(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Inout_updates_bytes_opt_(Srb->DataTransferLength) PUCHAR Buffer)
{
    const UCHAR *Cdb = Srb->Cdb;
    UCHAR Data[8];
    ULONG64 LastLba;

    ASSERT(Disk->IsDisk && Disk->SectorCount);

    switch (Cdb[0])
    {
        case SCSIOP_TEST_UNIT_READY:
        case SCSIOP_MEDIUM_REMOVAL:
        case SCSIOP_START_STOP_UNIT:
        case SCSIOP_VERIFY:
        case SCSIOP_VERIFY16:
            ScsiGood(Disk, Srb, 0);
            break;

        case SCSIOP_SYNCHRONIZE_CACHE:
        case SCSIOP_SYNCHRONIZE_CACHE16:
            if (!NT_SUCCESS(VhdmpImageFlush(Disk->Image)))
                ScsiSense(Disk, Srb, SCSI_SENSE_MEDIUM_ERROR, SCSI_ADSENSE_NO_SENSE, 0, 0);
            else
                ScsiGood(Disk, Srb, 0);
            break;

        case SCSIOP_REQUEST_SENSE:
            ScsiRequestSense(Disk, Srb, Buffer);
            break;

        case SCSIOP_INQUIRY:
            ScsiInquiry(Disk, Srb, Buffer);
            break;

        case SCSIOP_READ_CAPACITY:
            LastLba = Disk->SectorCount - 1;
            PutBe32(&Data[0], LastLba > MAXULONG ? MAXULONG : (ULONG)LastLba);
            PutBe32(&Data[4], Disk->SectorSize);
            ScsiReturn(Disk, Srb, Buffer, Data, 8);
            break;

        case SCSIOP_SERVICE_ACTION_IN16:
            if ((Cdb[1] & 0x1F) == SERVICE_ACTION_READ_CAPACITY16)
                DiskReadCapacity16(Disk, Srb, Buffer);
            else if ((Cdb[1] & 0x1F) == SERVICE_ACTION_GET_LBA_STATUS)
                DiskLbaStatus(Disk, Srb, Buffer);
            else
                ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, 0, KEEP_LENGTH);
            break;

        case SCSIOP_READ6:
        case SCSIOP_READ:
        case SCSIOP_READ12:
        case SCSIOP_READ16:
            ScsiTransfer(Disk, Srb, Buffer, FALSE);
            break;

        case SCSIOP_WRITE6:
        case SCSIOP_WRITE:
        case SCSIOP_WRITE12:
        case SCSIOP_WRITE16:
            ScsiTransfer(Disk, Srb, Buffer, TRUE);
            break;

        case SCSIOP_MODE_SENSE:
        case SCSIOP_MODE_SENSE10:
            DiskModeSense(Disk, Srb, Buffer);
            break;

        case SCSIOP_REPORT_LUNS:
            ScsiReportLuns(Disk, Srb, Buffer);
            break;

        case SCSIOP_UNMAP:
            if (Disk->ReadOnly)
                ScsiNoSense(Srb);
            else
                ScsiGood(Disk, Srb, Srb->DataTransferLength);
            break;

        case SCSIOP_WRITE_SAME:
        case SCSIOP_WRITE_SAME16:
            ScsiNoSense(Srb);
            break;

        default:
            ScsiSense(Disk, Srb, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_COMMAND, 0, KEEP_LENGTH);
            break;
    }
}

VOID
VhdmpExecuteCdb(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _Inout_updates_bytes_opt_(Srb->DataTransferLength) PUCHAR Buffer)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Srb->DataTransferLength || Buffer);
    ASSERT(!Disk->NonPnp);

    if (Disk->IsDisk)
        DiskExecute(Disk, Srb, Buffer);
    else
        CdExecute(Disk, Srb, Buffer);
}

static
ULONG
StoreDeviceIdDescriptor(
    _In_ PVHDMP_DISK Disk,
    _Out_writes_bytes_(92) PUCHAR Data)
{
    UCHAR Identifiers[48];
    ULONG Length, Count;

    DeviceIdentifiers(Disk, Identifiers);
    Count = Disk->IsDisk ? 2 : 1;
    Length = 12 + 44 + (Count == 2 ? 36 : 0);
    RtlZeroMemory(Data, Length);
    *(PULONG)(Data + 0) = 0x10;
    *(PULONG)(Data + 4) = Length;
    *(PULONG)(Data + 8) = Count;
    *(PULONG)(Data + 12) = StorageIdCodeSetBinary;
    *(PULONG)(Data + 16) = StorageIdTypeVendorId;
    *(PUSHORT)(Data + 20) = 0x18;
    *(PUSHORT)(Data + 22) = 44;
    *(PULONG)(Data + 24) = StorageIdAssocDevice;
    RtlCopyMemory(Data + 28, Identifiers + 4, 0x18);
    if (Count == 2)
    {
        *(PULONG)(Data + 56) = StorageIdCodeSetBinary;
        *(PULONG)(Data + 60) = StorageIdTypeFCPHName;
        *(PUSHORT)(Data + 64) = 0x10;
        *(PUSHORT)(Data + 66) = 36;
        *(PULONG)(Data + 68) = StorageIdAssocDevice;
        RtlCopyMemory(Data + 72, Identifiers + 32, 0x10);
    }
    return Length;
}

NTSTATUS
VhdmpQueryStorageProperty(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PSTORAGE_PROPERTY_QUERY Query = Irp->AssociatedIrp.SystemBuffer;
    ULONG OutputLength = Stack->Parameters.DeviceIoControl.OutputBufferLength, Size = 0;
    UCHAR Data[DEVICE_DESCRIPTOR_SIZE];
    PSTORAGE_DEVICE_DESCRIPTOR Device = (PSTORAGE_DEVICE_DESCRIPTOR)Data;
    PDEVICE_LB_PROVISIONING_DESCRIPTOR Provisioning = (PDEVICE_LB_PROVISIONING_DESCRIPTOR)Data;
    ULONG Offset;

    *Information = 0;
    if (Stack->Parameters.DeviceIoControl.InputBufferLength < FIELD_OFFSET(STORAGE_PROPERTY_QUERY, AdditionalParameters))
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Data, sizeof(Data));
    switch (Query->PropertyId)
    {
        case StorageDeviceProperty:
            Device->Version = DEVICE_DESCRIPTOR_STRINGS;
            Device->Size = DEVICE_DESCRIPTOR_SIZE;
            Device->DeviceType = Disk->IsDisk ? DIRECT_ACCESS_DEVICE : READ_ONLY_DIRECT_ACCESS_DEVICE;
            Device->RemovableMedia = !Disk->IsDisk;
            Device->CommandQueueing = Disk->IsDisk;
            Device->BusType = BusTypeFileBackedVirtual;
            Offset = DEVICE_DESCRIPTOR_STRINGS;
            Device->VendorIdOffset = Offset;
            RtlCopyMemory(Data + Offset, VhdmpVendor, sizeof(VhdmpVendor));
            Offset += sizeof(VhdmpVendor);
            Device->ProductIdOffset = Offset;
            RtlCopyMemory(Data + Offset, Disk->IsDisk ? VhdmpDiskProduct : VhdmpCdProduct, sizeof(VhdmpCdProduct));
            Offset += sizeof(VhdmpCdProduct);
            Device->ProductRevisionOffset = Offset;
            RtlCopyMemory(Data + Offset, VhdmpRevision, sizeof(VhdmpRevision));
            Size = DEVICE_DESCRIPTOR_SIZE;
            break;

        case StorageAdapterProperty:
            RtlCopyMemory(Data, VhdmpAdapterDescriptor, sizeof(VhdmpAdapterDescriptor));
            Size = sizeof(VhdmpAdapterDescriptor);
            break;

        case StorageDeviceIdProperty:
            Size = StoreDeviceIdDescriptor(Disk, Data);
            break;

        case StorageMiniportProperty:
            *(PULONG)(Data + 0) = 0x18;
            *(PULONG)(Data + 4) = 0x18;
            *(PULONG)(Data + 8) = StoragePortCodeSetStorport;
            Data[12] = TRUE;
            Data[13] = TRUE;
            Size = 0x18;
            break;

        case StorageDeviceSeekPenaltyProperty:
            *(PULONG)(Data + 0) = sizeof(DEVICE_SEEK_PENALTY_DESCRIPTOR);
            *(PULONG)(Data + 4) = sizeof(DEVICE_SEEK_PENALTY_DESCRIPTOR);
            Size = sizeof(DEVICE_SEEK_PENALTY_DESCRIPTOR);
            break;

        case StorageAccessAlignmentProperty:
            if (!Disk->IsDisk)
                return STATUS_INVALID_DEVICE_REQUEST;
            ((PSTORAGE_ACCESS_ALIGNMENT_DESCRIPTOR)Data)->Version = sizeof(STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR);
            ((PSTORAGE_ACCESS_ALIGNMENT_DESCRIPTOR)Data)->Size = sizeof(STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR);
            ((PSTORAGE_ACCESS_ALIGNMENT_DESCRIPTOR)Data)->BytesPerLogicalSector = Disk->SectorSize;
            ((PSTORAGE_ACCESS_ALIGNMENT_DESCRIPTOR)Data)->BytesPerPhysicalSector = Disk->PhysicalSectorSize;
            Size = sizeof(STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR);
            break;

        case StorageDeviceTrimProperty:
            if (!Disk->IsDisk)
                return STATUS_INVALID_DEVICE_REQUEST;
            ((PDEVICE_TRIM_DESCRIPTOR)Data)->Version = sizeof(DEVICE_TRIM_DESCRIPTOR);
            ((PDEVICE_TRIM_DESCRIPTOR)Data)->Size = sizeof(DEVICE_TRIM_DESCRIPTOR);
            ((PDEVICE_TRIM_DESCRIPTOR)Data)->TrimEnabled = TRUE;
            Size = sizeof(DEVICE_TRIM_DESCRIPTOR);
            break;

        case StorageDeviceLBProvisioningProperty:
            if (!Disk->IsDisk)
                return STATUS_INVALID_DEVICE_REQUEST;
            Provisioning->Version = 0x28;
            Provisioning->Size = 0x28;
            Provisioning->ThinProvisioningEnabled = TRUE;
            Provisioning->UnmapGranularityAlignmentValid = TRUE;
            Provisioning->OptimalUnmapGranularity = (ULONG64)UnmapGranularity(Disk) * Disk->SectorSize;
            Provisioning->MaxUnmapLbaCount = 0xFFFFFFFF;
            Provisioning->MaxUnmapBlockDescriptorCount = 0x1000;
            Size = 0x28;
            break;

        default:
            return STATUS_INVALID_DEVICE_REQUEST;
    }
    ASSERT(Size && Size <= sizeof(Data));

    if (Query->QueryType == PropertyExistsQuery)
        return STATUS_SUCCESS;
    if (Query->QueryType != PropertyStandardQuery)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (OutputLength < sizeof(STORAGE_DESCRIPTOR_HEADER))
        return STATUS_INFO_LENGTH_MISMATCH;
    Size = min(Size, OutputLength);
    RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Data, Size);
    *Information = Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PassThroughComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    ASSERT(Context);
    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
RunSrb(
    _In_ PVHDMP_DISK Disk,
    _Inout_ PSCSI_REQUEST_BLOCK Srb)
{
    PIO_STACK_LOCATION Next;
    KEVENT Event;
    PIRP Irp;

    PAGED_CODE();

    Irp = IoAllocateIrp(Disk->Common.Self->StackSize, FALSE);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Next = IoGetNextIrpStackLocation(Irp);
    Next->MajorFunction = IRP_MJ_SCSI;
    Next->Parameters.Scsi.Srb = Srb;
    Srb->OriginalRequest = Irp;
    IoSetCompletionRoutine(Irp, PassThroughComplete, &Event, TRUE, TRUE, TRUE);
    IoCallDriver(Disk->Common.Self, Irp);
    KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
    IoFreeIrp(Irp);
    return STATUS_SUCCESS;
}

typedef struct _PASS_THROUGH
{
    ULONG StructSize;
    UCHAR CdbLength;
    UCHAR Cdb[16];
    BOOLEAN DataOut;
    ULONG DataLength;
    ULONG TimeOut;
    PVOID UserData;
    ULONG_PTR DataOffset;
    ULONG SenseOffset;
    UCHAR SenseLength;
    PUCHAR ScsiStatus;
    PUCHAR SenseInfoLength;
    PULONG DataTransferLength;
} PASS_THROUGH;

static
BOOLEAN
VhdmpIsWow64Caller(
    _In_ PIRP Irp)
{
#if defined(_WIN64)
    return IoIs32bitProcess(Irp);
#else
    UNREFERENCED_PARAMETER(Irp);
    return FALSE;
#endif
}

static
NTSTATUS
ParsePassThrough(
    _In_ PIRP Irp,
    _In_ BOOLEAN Direct,
    _Out_ PASS_THROUGH *Pt)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG InLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    PUCHAR System = Irp->AssociatedIrp.SystemBuffer;
    USHORT Length;

    RtlZeroMemory(Pt, sizeof(*Pt));
    if (VhdmpIsWow64Caller(Irp))
    {
        PVHDMP_PASS_THROUGH32 Spt32 = (PVHDMP_PASS_THROUGH32)System;

        Pt->StructSize = sizeof(*Spt32);
        if (InLength < Pt->StructSize)
            return STATUS_INVALID_PARAMETER;
        Length = Spt32->Length;
        Pt->CdbLength = Spt32->CdbLength;
        RtlCopyMemory(Pt->Cdb, Spt32->Cdb, min(Spt32->CdbLength, sizeof(Spt32->Cdb)));
        Pt->DataOut = Spt32->DataIn == SCSI_IOCTL_DATA_OUT;
        Pt->DataLength = Spt32->DataTransferLength;
        Pt->TimeOut = Spt32->TimeOutValue;
        if (Direct)
            Pt->UserData = (PVOID)(ULONG_PTR)Spt32->DataBuffer;
        else
            Pt->DataOffset = Spt32->DataBuffer;
        Pt->SenseOffset = Spt32->SenseInfoOffset;
        Pt->SenseLength = Spt32->SenseInfoLength;
        Pt->ScsiStatus = &Spt32->ScsiStatus;
        Pt->SenseInfoLength = &Spt32->SenseInfoLength;
        Pt->DataTransferLength = &Spt32->DataTransferLength;
    }
    else if (Direct)
    {
        PSCSI_PASS_THROUGH_DIRECT Sptd = (PSCSI_PASS_THROUGH_DIRECT)System;

        Pt->StructSize = sizeof(*Sptd);
        if (InLength < Pt->StructSize)
            return STATUS_INVALID_PARAMETER;
        Length = Sptd->Length;
        Pt->CdbLength = Sptd->CdbLength;
        RtlCopyMemory(Pt->Cdb, Sptd->Cdb, min(Sptd->CdbLength, sizeof(Sptd->Cdb)));
        Pt->DataOut = Sptd->DataIn == SCSI_IOCTL_DATA_OUT;
        Pt->DataLength = Sptd->DataTransferLength;
        Pt->TimeOut = Sptd->TimeOutValue;
        Pt->UserData = Sptd->DataBuffer;
        Pt->SenseOffset = Sptd->SenseInfoOffset;
        Pt->SenseLength = Sptd->SenseInfoLength;
        Pt->ScsiStatus = &Sptd->ScsiStatus;
        Pt->SenseInfoLength = &Sptd->SenseInfoLength;
        Pt->DataTransferLength = &Sptd->DataTransferLength;
    }
    else
    {
        PSCSI_PASS_THROUGH Spt = (PSCSI_PASS_THROUGH)System;

        Pt->StructSize = sizeof(*Spt);
        if (InLength < Pt->StructSize)
            return STATUS_INVALID_PARAMETER;
        Length = Spt->Length;
        Pt->CdbLength = Spt->CdbLength;
        RtlCopyMemory(Pt->Cdb, Spt->Cdb, min(Spt->CdbLength, sizeof(Spt->Cdb)));
        Pt->DataOut = Spt->DataIn == SCSI_IOCTL_DATA_OUT;
        Pt->DataLength = Spt->DataTransferLength;
        Pt->TimeOut = Spt->TimeOutValue;
        Pt->DataOffset = Spt->DataBufferOffset;
        Pt->SenseOffset = Spt->SenseInfoOffset;
        Pt->SenseLength = Spt->SenseInfoLength;
        Pt->ScsiStatus = &Spt->ScsiStatus;
        Pt->SenseInfoLength = &Spt->SenseInfoLength;
        Pt->DataTransferLength = &Spt->DataTransferLength;
    }
    if (Length != Pt->StructSize)
        return STATUS_REVISION_MISMATCH;
    if (Pt->CdbLength > sizeof(Pt->Cdb))
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS
VhdmpPassThrough(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    ULONG InLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PUCHAR System = Irp->AssociatedIrp.SystemBuffer, Data = NULL;
    BOOLEAN Direct = Code == IOCTL_SCSI_PASS_THROUGH_DIRECT;
    ULONG Result;
    PSCSI_REQUEST_BLOCK Srb;
    KAPC_STATE ApcState;
    PEPROCESS Process;
    PASS_THROUGH Pt;
    PMDL Mdl = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    *Information = 0;
    if (Disk->NonPnp)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (Code == IOCTL_SCSI_PASS_THROUGH_EX || Code == IOCTL_SCSI_PASS_THROUGH_DIRECT_EX)
    {
        if (InLength >= FIELD_OFFSET(SCSI_PASS_THROUGH_EX, ScsiStatus) &&
            ((PSCSI_PASS_THROUGH_EX)System)->StorAddressLength)
        {
            return STATUS_NOT_SUPPORTED;
        }
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    ASSERT(Code == IOCTL_SCSI_PASS_THROUGH || Code == IOCTL_SCSI_PASS_THROUGH_DIRECT);

    Status = ParsePassThrough(Irp, Direct, &Pt);
    if (!NT_SUCCESS(Status))
        return Status;
    if (OutLength < Pt.StructSize || !Pt.TimeOut || Pt.TimeOut > VHDMP_MAX_PASS_THROUGH_TIMEOUT ||
        Pt.DataLength > VHDMP_MAX_TRANSFER ||
        (Pt.SenseLength && (Pt.SenseOffset > OutLength || Pt.SenseLength > OutLength - Pt.SenseOffset)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (!Direct && OutLength > InLength)
        RtlZeroMemory(System + InLength, OutLength - InLength);
    if (Pt.DataLength && !Direct)
    {
        if (Pt.DataOffset > (Pt.DataOut ? InLength : OutLength) ||
            Pt.DataLength > (Pt.DataOut ? InLength : OutLength) - Pt.DataOffset)
        {
            return STATUS_INVALID_PARAMETER;
        }
        Data = System + Pt.DataOffset;
    }
    else if (Pt.DataLength)
    {
        if (!Pt.UserData)
            return STATUS_INVALID_PARAMETER;
        Mdl = IoAllocateMdl(Pt.UserData, Pt.DataLength, FALSE, FALSE, NULL);
        if (!Mdl)
            return STATUS_INSUFFICIENT_RESOURCES;
        Process = IoGetRequestorProcess(Irp);
        if (Process && Process != PsGetCurrentProcess())
            KeStackAttachProcess((PRKPROCESS)Process, &ApcState);
        _SEH2_TRY
        {
            MmProbeAndLockPages(Mdl, Irp->RequestorMode, Pt.DataOut ? IoReadAccess : IoWriteAccess);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (Process && Process != PsGetCurrentProcess())
            KeUnstackDetachProcess(&ApcState);
        if (!NT_SUCCESS(Status))
        {
            IoFreeMdl(Mdl);
            return Status;
        }
        Data = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute);
        if (!Data)
        {
            MmUnlockPages(Mdl);
            IoFreeMdl(Mdl);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    Srb = ExAllocatePoolZero(NonPagedPool, sizeof(*Srb) + MAXUCHAR, TAG_VHDMP);
    if (!Srb)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    Srb->Length = sizeof(*Srb);
    Srb->Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb->Lun = (UCHAR)Disk->Lun;
    Srb->CdbLength = Pt.CdbLength;
    RtlCopyMemory(Srb->Cdb, Pt.Cdb, sizeof(Srb->Cdb));
    Srb->DataTransferLength = Pt.DataLength;
    Srb->DataBuffer = Data;
    Srb->SenseInfoBuffer = Pt.SenseLength ? (PUCHAR)(Srb + 1) : NULL;
    Srb->SenseInfoBufferLength = Pt.SenseLength;
    Srb->TimeOutValue = Pt.TimeOut;
    if (!Pt.DataLength)
        Srb->SrbFlags = SRB_FLAGS_NO_DATA_TRANSFER;
    else
        Srb->SrbFlags = Pt.DataOut ? SRB_FLAGS_DATA_OUT : SRB_FLAGS_DATA_IN;
    if (!Pt.SenseLength)
        Srb->SrbFlags |= SRB_FLAGS_DISABLE_AUTOSENSE;

    Status = RunSrb(Disk, Srb);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Srb->DataTransferLength <= Pt.DataLength);
        if (SRB_STATUS(Srb->SrbStatus) == SRB_STATUS_NO_DEVICE)
        {
            Status = STATUS_NO_SUCH_DEVICE;
        }
        else
        {
            *Pt.ScsiStatus = Srb->ScsiStatus;
            *Pt.DataTransferLength = Srb->DataTransferLength;
            Result = Pt.StructSize;
            if (Srb->SrbStatus & SRB_STATUS_AUTOSENSE_VALID)
            {
                ASSERT(Pt.SenseLength && Srb->SenseInfoBufferLength <= Pt.SenseLength);
                RtlCopyMemory(System + Pt.SenseOffset, Srb->SenseInfoBuffer, Srb->SenseInfoBufferLength);
                *Pt.SenseInfoLength = Srb->SenseInfoBufferLength;
                Result = max(Result, Pt.SenseOffset + Srb->SenseInfoBufferLength);
            }
            else if (SRB_STATUS(Srb->SrbStatus) == SRB_STATUS_SUCCESS)
            {
                *Pt.SenseInfoLength = 0;
            }
            if (!Direct && !Pt.DataOut && Srb->DataTransferLength)
                Result = max(Result, (ULONG)Pt.DataOffset + Srb->DataTransferLength);
            ASSERT(Result <= OutLength);
            *Information = Result;
        }
    }
    ExFreePoolWithTag(Srb, TAG_VHDMP);

Done:
    if (Mdl)
    {
        MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }
    return Status;
}

NTSTATUS
VhdmpAdapterInquiryData(
    _In_ PVHDMP_HBA Hba,
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG OutLength = Stack->Parameters.DeviceIoControl.OutputBufferLength, Count = 0, Size, Offset;
    PUCHAR Out = Irp->AssociatedIrp.SystemBuffer;
    PSCSI_INQUIRY_DATA Inquiry = NULL;
    PLIST_ENTRY Link;
    PVHDMP_DISK Disk;

    PAGED_CODE();

    *Information = 0;
    ExAcquireFastMutex(&Hba->Lock);
    for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
    {
        if (!CONTAINING_RECORD(Link, VHDMP_DISK, Link)->NonPnp)
            Count++;
    }
    Size = sizeof(SCSI_ADAPTER_BUS_INFO) + Count * ALIGN_UP_BY(FIELD_OFFSET(SCSI_INQUIRY_DATA, InquiryData) + 36, sizeof(ULONG));
    if (OutLength < Size)
    {
        ExReleaseFastMutex(&Hba->Lock);
        return STATUS_BUFFER_TOO_SMALL;
    }
    RtlZeroMemory(Out, Size);
    ((PSCSI_ADAPTER_BUS_INFO)Out)->NumberOfBuses = 1;
    ((PSCSI_ADAPTER_BUS_INFO)Out)->BusData[0].NumberOfLogicalUnits = (UCHAR)Count;
    ((PSCSI_ADAPTER_BUS_INFO)Out)->BusData[0].InitiatorBusId = 0xFF;
    Offset = sizeof(SCSI_ADAPTER_BUS_INFO);
    if (Count)
        ((PSCSI_ADAPTER_BUS_INFO)Out)->BusData[0].InquiryDataOffset = Offset;
    for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
    {
        Disk = CONTAINING_RECORD(Link, VHDMP_DISK, Link);
        if (Disk->NonPnp)
            continue;
        if (Inquiry)
            Inquiry->NextInquiryDataOffset = Offset;
        Inquiry = (PSCSI_INQUIRY_DATA)(Out + Offset);
        Inquiry->Lun = (UCHAR)Disk->Lun;
        Inquiry->DeviceClaimed = Disk->Claimed;
        Inquiry->InquiryDataLength = VhdmpInquiry(Disk, Inquiry->InquiryData);
        Offset += ALIGN_UP_BY(FIELD_OFFSET(SCSI_INQUIRY_DATA, InquiryData) + 36, sizeof(ULONG));
    }
    ExReleaseFastMutex(&Hba->Lock);
    ASSERT(Offset == Size);
    *Information = Size;
    return STATUS_SUCCESS;
}

NTSTATUS
VhdmpAdapterCapabilities(
    _In_ PIRP Irp,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PIO_SCSI_CAPABILITIES Capabilities = Irp->AssociatedIrp.SystemBuffer;

    PAGED_CODE();

    *Information = 0;
    if (Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Capabilities))
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Capabilities, sizeof(*Capabilities));
    Capabilities->Length = sizeof(*Capabilities);
    Capabilities->MaximumTransferLength = VHDMP_MAX_TRANSFER;
    Capabilities->MaximumPhysicalPages = MAXULONG;
    Capabilities->AlignmentMask = FILE_WORD_ALIGNMENT;
    Capabilities->TaggedQueuing = TRUE;
    *Information = sizeof(*Capabilities);
    return STATUS_SUCCESS;
}

VOID
VhdmpNonPnpTransfer(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN Write = Stack->MajorFunction == IRP_MJ_WRITE;
    ULONG64 Offset = Stack->Parameters.Read.ByteOffset.QuadPart;
    ULONG64 Size = Disk->SectorCount * Disk->SectorSize;
    ULONG Length = Stack->Parameters.Read.Length;
    NTSTATUS Status;
    PVOID Data;

    PAGED_CODE();
    ASSERT(Disk->NonPnp && Disk->Image && Disk->SectorSize);
    ASSERT(Stack->MajorFunction == IRP_MJ_READ || Stack->MajorFunction == IRP_MJ_WRITE);

    Irp->IoStatus.Information = 0;
    if (Stack->Parameters.Read.ByteOffset.QuadPart < 0 || Offset % Disk->SectorSize || Length % Disk->SectorSize ||
        Offset > Size || Length > Size - Offset)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (Write && Disk->ReadOnly)
    {
        Status = STATUS_MEDIA_WRITE_PROTECTED;
    }
    else if (!Length)
    {
        Status = STATUS_SUCCESS;
    }
    else
    {
        ASSERT(Irp->MdlAddress);
        Data = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
        if (!Data)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else if (Write)
            Status = VhdmpImageWrite(Disk->Image, Offset, Length, Data);
        else
            Status = VhdmpImageRead(Disk->Image, Offset, Length, Data);
        if (NT_SUCCESS(Status))
            Irp->IoStatus.Information = Length;
    }
    Irp->IoStatus.Status = Status;
}

NTSTATUS
VhdmpNonPnpDeviceControl(
    _In_ PVHDMP_DISK Disk,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG OutLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG64 Size = Disk->SectorCount * Disk->SectorSize;
    PDISK_GEOMETRY Geometry = Irp->AssociatedIrp.SystemBuffer;
    PGET_LENGTH_INFORMATION Length = Irp->AssociatedIrp.SystemBuffer;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Disk->NonPnp && Disk->SectorSize);

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_DISK_GET_LENGTH_INFO:
            if (OutLength < sizeof(*Length))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            Length->Length.QuadPart = (LONGLONG)Size;
            Information = sizeof(*Length);
            Status = STATUS_SUCCESS;
            break;

        case IOCTL_DISK_GET_DRIVE_GEOMETRY:
            if (OutLength < sizeof(*Geometry))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            RtlZeroMemory(Geometry, sizeof(*Geometry));
            Geometry->Cylinders.QuadPart = (LONGLONG)(Size / (255ULL * 63 * Disk->SectorSize));
            Geometry->MediaType = FixedMedia;
            Geometry->TracksPerCylinder = 255;
            Geometry->SectorsPerTrack = 63;
            Geometry->BytesPerSector = Disk->SectorSize;
            Information = sizeof(*Geometry);
            Status = STATUS_SUCCESS;
            break;

        case IOCTL_DISK_IS_WRITABLE:
            Status = Disk->ReadOnly ? STATUS_MEDIA_WRITE_PROTECTED : STATUS_SUCCESS;
            break;

        case IOCTL_STORAGE_QUERY_PROPERTY:
            Status = STATUS_NOT_SUPPORTED;
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
