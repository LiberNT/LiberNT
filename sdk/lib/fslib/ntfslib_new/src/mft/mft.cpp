/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

#define MFT_ALLOCATION_BITMAP_CHUNK_SIZE 0x10000
#define MFT_FIRST_ORDINARY_FILE_RECORD (NTFS_LAST_RESERVED_FILE_RECORD + 1)
/* Records 16-23 stay free for $MFT extension records, which must lie in the first $MFT run. */
#define MFT_FIRST_ALLOCATABLE_FILE_RECORD 24

/*
 * Reserve $MFT data in coarse chunks so its records stay in long runs
 * instead of interleaving one mapping pair per newly touched cluster.
 */
#define MFT_ALLOCATION_GROWTH_CLUSTERS 256
#define NTFS_MAX_SIGNED_OFFSET \
    ((ULONGLONG)0x7fffffffffffffffULL)

static NTSTATUS
InitializeFileRecordBuffer(
    _In_ PVolume DiskVolume,
    _In_ ULONG FileRecordSize,
    _In_ ULONG FileRecordNumber,
    _In_ USHORT SequenceNumber,
    _In_ ULONGLONG BaseFileReference,
    _In_ BOOLEAN InUse,
    _Inout_ PFileRecord File)
{
    ULONG AttributeOffset;
    ULONG UsaBytes;
    ULONG UsaCount;

    if (!DiskVolume || !File || !File->Data ||
        FileRecordSize < sizeof(FileRecordHeader) ||
        DiskVolume->BytesPerSector == 0 ||
        FileRecordSize % DiskVolume->BytesPerSector != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    UsaCount =
        FileRecordSize /
            (DiskVolume->FixupStride ? DiskVolume->FixupStride : DiskVolume->BytesPerSector) +
        1;
    if (UsaCount > MAXUSHORT ||
        UsaCount >
            (MAXULONG -
             FIELD_OFFSET(FileRecordHeader,
                          MFTRecordNumber) -
             sizeof(ULONG)) /
                sizeof(USHORT))
    {
        return STATUS_FILE_TOO_LARGE;
    }
    UsaBytes = UsaCount * sizeof(USHORT);
    AttributeOffset = ALIGN_UP_BY(
        FIELD_OFFSET(FileRecordHeader,
                     MFTRecordNumber) +
            sizeof(ULONG) + UsaBytes,
        sizeof(ULONGLONG));
    if (AttributeOffset > MAXUSHORT ||
        AttributeOffset >
            FileRecordSize - 2 * sizeof(ULONG))
    {
        return STATUS_FILE_TOO_LARGE;
    }

    RtlZeroMemory(File->Data, FileRecordSize);
    File->Header =
        reinterpret_cast<PFileRecordHeader>(
            File->Data);
    RtlCopyMemory(File->Header->Header.TypeID,
                  "FILE",
                  sizeof(File->Header->Header.TypeID));
    File->Header->Header.UpdateSequenceOffset =
        (USHORT)(FIELD_OFFSET(FileRecordHeader,
                             MFTRecordNumber) +
                 sizeof(ULONG));
    File->Header->Header.SizeOfUpdateSequence =
        (USHORT)UsaCount;
    File->Header->SequenceNumber =
        SequenceNumber != 0 ? SequenceNumber : 1;
    File->Header->HardLinkCount = 0;
    File->Header->AttributeOffset =
        (USHORT)AttributeOffset;
    File->Header->Flags =
        InUse ? FR_IN_USE : 0;
    File->Header->ActualSize =
        AttributeOffset + 2 * sizeof(ULONG);
    File->Header->AllocatedSize =
        FileRecordSize;
    File->Header->BaseFileRecord =
        InUse ? BaseFileReference : 0;
    File->Header->NextAttributeID = 0;
    File->Header->MFTRecordNumber =
        FileRecordNumber;
    File->RecordNumber = FileRecordNumber;

    *reinterpret_cast<PULONG>(
        File->Data + AttributeOffset) =
            TypeAttributeEndMarker;
    return STATUS_SUCCESS;
}

static NTSTATUS
ReadMftBitmapByte(
    _In_ PFileRecord MftFile,
    _In_ PAttribute BitmapAttribute,
    _In_ ULONGLONG ByteOffset,
    _Out_ PUCHAR Value)
{
    ULONG Length = 1;
    NTSTATUS Status;

    if (!MftFile || !BitmapAttribute || !Value)
        return STATUS_INVALID_PARAMETER;

    Status = MftFile->CopyData(BitmapAttribute,
                               Value,
                               &Length,
                               ByteOffset);
    if (!NT_SUCCESS(Status))
        return Status;
    return Length == 0
        ? STATUS_SUCCESS
        : STATUS_END_OF_FILE;
}

static NTSTATUS
WriteMftBitmapByte(
    _In_ PFileRecord MftFile,
    _In_ ULONGLONG ByteOffset,
    _In_ UCHAR Value)
{
    LARGE_INTEGER Offset;
    ULONG Length = 1;

    if (!MftFile ||
        ByteOffset > NTFS_MAX_SIGNED_OFFSET)
        return STATUS_INVALID_PARAMETER;
    Offset.QuadPart = (LONGLONG)ByteOffset;
    return MftFile->WriteFileData(TypeBitmap,
                                  NULL,
                                  &Value,
                                  &Length,
                                  &Offset);
}

/* Writing a record through any other kind of attribute would write a record again, without an end */
static BOOLEAN
IsPlainNonResident(_In_ PAttribute Attribute)
{
    return Attribute->IsNonResident &&
           !(Attribute->Flags & (ATTR_COMPRESSION_MASK | ATTR_SPARSE | ATTR_ENCRYPTED));
}

MasterFileTable::MasterFileTable(_In_ PVolume TargetVolume,
                                 _In_ UINT64 MFTLCN,
                                 _In_ UINT64 MFTMirrLCN,
                                 _In_ INT8   ClustersPerFileRecord)
{
    NTSTATUS Status;

    DiskVolume = TargetVolume;
    this->MFTLCN = MFTLCN;
    this->MFTMirrLCN = MFTMirrLCN;

    /* Set the file record size, in bytes.
     * If clusters per file record is less than 0, the file record size is 2^(-ClustersPerFileRecord).
     * Otherwise, the file record size is ClustersPerFileRecord * SectorsPerCluster * BytesPerSector.
     */
    FileRecordSize = ClustersPerFileRecord < 0 ?
                     1 << (-(ClustersPerFileRecord))
                     : ClustersPerFileRecord * BytesPerCluster(DiskVolume);

    // Initialize $MFT
    Status = GetFileRecord(_MFT, &MFTFile);
    if (!NT_SUCCESS(Status))
        DPRINT1("Failed to get $MFT!\n");

    /*
     * Bootstrap the main runlist before loading record 1. $MFTMirr starts
     * with a copy of MFT record 0; it is not the file record describing
     * $MFTMirr. That descriptor is MFT record 1 in the main $MFT stream.
     */
    if (MFTFile)
    {
        MFTDataAttr = MFTFile->GetAttribute(TypeData, NULL);
        (void)NtfsGetFixupStride(MFTFile->Header->Header.SizeOfUpdateSequence,
                                 MFTFile->Header->AllocatedSize,
                                 DiskVolume->BytesPerSector,
                                 &DiskVolume->FixupStride);
        if (MFTDataAttr && !IsPlainNonResident(MFTDataAttr))
            MFTDataAttr = NULL;
        if (MFTDataAttr)
        {
            PDataRun Tail = MFTFile->GetCachedDataRuns(MFTDataAttr);

            while (Tail && Tail->NextRun)
                Tail = Tail->NextRun;
            if (Tail && !Tail->IsSparse &&
                Tail->LCN <= ~(ULONGLONG)0 - Tail->Length)
            {
                DiskVolume->SetMftZone(Tail->LCN + Tail->Length);
            }
        }
    }

    // Initialize $MFTMirr
    if (MFTDataAttr)
    {
        Status = GetFileRecord(_MFTMirr, &MFTMirrFile);
        if (!NT_SUCCESS(Status))
            DPRINT1("Failed to get $MFTMirr!\n");
    }

    /* Cache the $DATA attributes so GetFileRecord() doesn't re-walk the
     * attribute list on every call. The persistent records memoize their
     * own decoded run lists.
     */
    if (MFTMirrFile)
    {
        MFTMirrDataAttr = MFTMirrFile->GetAttribute(TypeData, NULL);
        if (!MFTMirrDataAttr || !IsPlainNonResident(MFTMirrDataAttr))
        {
            delete MFTMirrFile;
            MFTMirrFile = NULL;
            MFTMirrDataAttr = NULL;
        }
    }
}

MasterFileTable::~MasterFileTable()
{
    delete[] AllocationScanBuffer;
    AllocationScanBuffer = NULL;

    delete MFTFile;
    delete MFTMirrFile;
}

NTSTATUS
MasterFileTable::QueryVolumeInformation(
    _Out_ PNtfsVolumeInformation Information)
{
    if (!Information)
        return STATUS_INVALID_PARAMETER;
    if (!MFTFile || !MFTDataAttr ||
        !MFTDataAttr->IsNonResident ||
        FileRecordSize == 0)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }

    Information->BytesPerFileRecordSegment =
        FileRecordSize;
    Information->MftValidDataLength =
        MFTDataAttr->NonResident.DataSize;
    Information->MftStartLcn = MFTLCN;
    Information->Mft2StartLcn = MFTMirrLCN;
    Information->MftZoneStart = DiskVolume->MftZoneStart;
    Information->MftZoneEnd = DiskVolume->MftZoneEnd;
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::GetFileRecordDiskOffset(_In_ ULONGLONG RecordNumber,
                                         _Out_ PULONGLONG DiskOffset)
{
    ULONGLONG Offset;
    PDataRun Run;

    if (!MFTFile || !MFTDataAttr || !FileRecordSize ||
        RecordNumber > ~(ULONGLONG)0 / FileRecordSize)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Offset = RecordNumber * FileRecordSize;
    for (Run = MFTFile->GetCachedDataRuns(MFTDataAttr); Run; Run = Run->NextRun)
    {
        ULONGLONG RunSize = GetRunSize(Run);

        if (Offset < RunSize)
        {
            if (Run->IsSparse || RunSize - Offset < FileRecordSize)
                return STATUS_NOT_IMPLEMENTED;
            *DiskOffset = GetOffset(Run->LCN) + Offset;
            return STATUS_SUCCESS;
        }
        Offset -= RunSize;
    }
    return STATUS_NOT_FOUND;
}

NTSTATUS
MasterFileTable::ReplaceVolumeFlags(_In_ USHORT Set,
                                    _In_ USHORT Clear,
                                    _Out_ PUSHORT Previous)
{
    PUCHAR Record;
    PFileRecordHeader Header;
    PVolumeInformationEx Info = NULL;
    PDataRun MirrorRun;
    ULONGLONG DiskOffset;
    ULONG Offset;
    NTSTATUS Status;

    Status = GetFileRecordDiskOffset(_Volume, &DiskOffset);
    if (!NT_SUCCESS(Status))
        return Status;
    Record = new(PagedPool, TAG_MFT) UCHAR[FileRecordSize];
    if (!Record)
        return STATUS_INSUFFICIENT_RESOURCES;
    Header = reinterpret_cast<PFileRecordHeader>(Record);

    Status = DiskVolume->ReadVolume(DiskOffset, FileRecordSize, Record);
    if (NT_SUCCESS(Status) && RtlCompareMemory(Header->Header.TypeID, "FILE", 4) != 4)
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (NT_SUCCESS(Status))
        Status = NtfsApplyFixup(&Header->Header, FileRecordSize, DiskVolume->BytesPerSector);
    if (!NT_SUCCESS(Status))
        goto Done;

    for (Offset = Header->AttributeOffset;
         Offset <= FileRecordSize - FIELD_OFFSET(Attribute, Resident) - sizeof(((PAttribute)0)->Resident);)
    {
        PAttribute Attr = reinterpret_cast<PAttribute>(Record + Offset);

        if (Attr->AttributeType == TypeAttributeEndMarker || Attr->Length == 0 ||
            Attr->Length > FileRecordSize - Offset)
        {
            break;
        }
        if (Attr->AttributeType == TypeVolumeInformation)
        {
            if (!Attr->IsNonResident &&
                Attr->Resident.DataLength >= FIELD_OFFSET(VolumeInformationEx, Reserved2) &&
                Attr->Resident.DataOffset <= Attr->Length &&
                Attr->Resident.DataLength <= Attr->Length - Attr->Resident.DataOffset)
            {
                Info = reinterpret_cast<PVolumeInformationEx>(GetResidentDataPointer(Attr));
            }
            break;
        }
        Offset += Attr->Length;
    }
    if (!Info)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    *Previous = Info->Flags;
    Info->Flags = (USHORT)((Info->Flags & ~Clear) | Set);
    if (Info->Flags == *Previous)
        goto Done;
    Status = NtfsCommitFixup(&Header->Header, FileRecordSize, DiskVolume->BytesPerSector);
    if (NT_SUCCESS(Status))
        Status = NtfsWriteVolumeContext(DiskVolume->IoContext, DiskVolume->BytesPerSector, DiskOffset, FileRecordSize, Record);
    if (NT_SUCCESS(Status) && MFTMirrFile)
    {
        MirrorRun = MFTMirrFile->GetCachedDataRuns(MFTMirrDataAttr);
        if (MirrorRun && !MirrorRun->IsSparse && GetRunSize(MirrorRun) >= FileRecordOffset(_Volume + 1))
        {
            Status = NtfsWriteVolumeContext(DiskVolume->IoContext, DiskVolume->BytesPerSector,
                                            GetOffset(MirrorRun->LCN) + FileRecordOffset(_Volume), FileRecordSize, Record);
        }
    }

Done:
    delete[] Record;
    return Status;
}

NTSTATUS
MasterFileTable::WriteFileRecordToMFT(_In_ PFileRecord File)
{
    PUCHAR CommittedImage = NULL;
    PUCHAR SourceImage;
    NTSTATUS Status, WriteStatus;
    LARGE_INTEGER FileRecordOffset;
    BOOLEAN SelfReferential;

    // TODO: Add logging here

    if (!File || !File->Data || !File->Header ||
        FileRecordSize == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = File->CheckDurableState();
    if (!NT_SUCCESS(Status))
        return Status;

    /* This record carries the mark, and the copy to be written can be older than the mark. */
    if (File->RecordNumber == _Volume && DiskVolume->TracksUse)
    {
        PAttribute InfoAttr;

        Status = DiskVolume->BeginUse();
        if (!NT_SUCCESS(Status))
            return Status;
        InfoAttr = File->GetAttribute(TypeVolumeInformation, NULL);
        if (!InfoAttr || InfoAttr->IsNonResident ||
            InfoAttr->Resident.DataLength < FIELD_OFFSET(VolumeInformationEx, Reserved2))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        PVolumeInformationEx Info = reinterpret_cast<PVolumeInformationEx>(GetResidentDataPointer(InfoAttr));
        Info->Flags = (USHORT)((Info->Flags & ~VOL_ONLINE_SCAN) | VOL_DIRTY);
    }

    /* A record is rewritten for every change it holds, an index entry as
     * much as a descriptor, so drop the cached descriptor only when the
     * attribute carrying it is no longer the one the cache was taken from. */
    if (File->DiskVolume)
    {
        File->DiskVolume->ReviseRecordDescriptor(File->RecordNumber,
                                                 File->SecurityAttributeStamp());
    }

    Status = File->CommitFixup();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Unable to commit fixup! (Status: 0x%X)\n", Status);
        return Status;
    }

    /*
     * The write routes through the $MFT/$MFTMirr attribute walkers. When
     * the record being persisted IS one of those metadata records, the
     * walk would read its own buffer with update-sequence bytes spliced
     * over live attribute bytes, so that one case serializes into a private
     * snapshot and restores the live record before writing. Every ordinary
     * record shares no buffer with the walker and writes its committed
     * buffer directly, reverting the fixup afterward.
     */
    SelfReferential =
        (File == MFTFile || File == MFTMirrFile);
    if (SelfReferential)
    {
        CommittedImage =
            new(PagedPool, TAG_MFT) UCHAR[FileRecordSize];
        if (!CommittedImage)
        {
            (void)File->ApplyFixup();
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlCopyMemory(CommittedImage,
                      File->Data,
                      FileRecordSize);
        Status = File->ApplyFixup();
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Unable to revert fixup! (Status: 0x%X)\n", Status);
            delete[] CommittedImage;
            return Status;
        }
        SourceImage = CommittedImage;
    }
    else
    {
        SourceImage = File->Data;
    }

    ULONG FRSize = FileRecordSize;
    ASSERT(File->RecordNumber != MAXULONG);
    FileRecordOffset.QuadPart =
        (LONGLONG)((ULONGLONG)
            File->RecordNumber *
            FileRecordSize);

    // Write file record to $MFT.
    WriteStatus = MFTFile->WriteFileData(TypeData,
                                         NULL,
                                         SourceImage,
                                         &FRSize,
                                         &FileRecordOffset);

    if (!NT_SUCCESS(WriteStatus))
    {
        DPRINT1("Unable to write file record %lu! (Status: 0x%X)\n",
                File->RecordNumber,
                WriteStatus);
    }

    if (NT_SUCCESS(WriteStatus) &&
        MFTMirrFile &&
        (IsFileRecordInMFTMirr(File->RecordNumber)))
    {
        FRSize = FileRecordSize;

        // Write file record to $MFTMirr.
        WriteStatus = MFTMirrFile->WriteFileData(TypeData,
                                                 NULL,
                                                 SourceImage,
                                                 &FRSize,
                                                 &FileRecordOffset);

        if (!NT_SUCCESS(WriteStatus))
        {
            DPRINT1("Unable to write to MFT Mirror! (Status: 0x%X)\n",
                    WriteStatus);
        }
    }

    if (SelfReferential)
    {
        delete[] CommittedImage;
    }
    else
    {
        Status = File->ApplyFixup();
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Unable to revert fixup! (Status: 0x%X)\n", Status);
            return Status;
        }
    }

    /*
     * User-visible mutation paths prepare their applicable timestamps in the
     * same record commit. This low-level writer also persists NTFS metadata
     * records and therefore must not invent semantic timestamp updates.
     */

    if (NT_SUCCESS(WriteStatus))
        File->SettleAttributeList(TRUE);
    return WriteStatus;
}

NTSTATUS
MasterFileTable::IsFileRecordNumberInUse(_In_  ULONG FileRecordNumber,
                                         _Out_ PBOOLEAN InUse)
{
    NTSTATUS Status;
    UCHAR Bitmask;
    UCHAR BitmapSection;
    ULONG Size;

    if (!MFTFile)
        return STATUS_INVALID_DEVICE_STATE;

    Size = 1;
    Status = MFTFile->CopyData(TypeBitmap,
                               NULL,
                               &BitmapSection,
                               &Size,
                               FileRecordNumber >> 3);

    Bitmask = 1 << (FileRecordNumber % 8);

    if (!NT_SUCCESS(Status) || Size != 0)
    {
        DPRINT1("Failed to get bitmap!\n");
        return NT_SUCCESS(Status) ? STATUS_END_OF_FILE : Status;
    }

    *InUse = !!(BitmapSection & Bitmask);
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::AllocateExtensionFileRecord(
    _In_ ULONGLONG BaseFileReference,
    _Out_ PFileRecord* File)
{
    if (!File)
        return STATUS_INVALID_PARAMETER;
    *File = NULL;
    if (GetSequenceFromFileRef(
            BaseFileReference) == 0 ||
        GetFRNFromFileRef(
            BaseFileReference) == _MFT ||
        GetFRNFromFileRef(
            BaseFileReference) > MAXULONG)
    {
        return STATUS_INVALID_PARAMETER;
    }

    return AllocateFileRecord(
        BaseFileReference,
        FALSE,
        File);
}

NTSTATUS
MasterFileTable::AllocateBaseFileRecord(
    _In_ BOOLEAN IsDirectory,
    _Out_ PFileRecord* File)
{
    if (!File)
        return STATUS_INVALID_PARAMETER;
    *File = NULL;
    return AllocateFileRecord(
        0,
        IsDirectory,
        File);
}

NTSTATUS
MasterFileTable::GetFileRecordInDirectory(
    _In_  PFileRecord ParentDirectory,
    _In_  PWCHAR Name,
    _Out_ PFileRecord* File,
    _In_  BOOLEAN CanonicalizeName)
{
    Directory ParentIndex(DiskVolume);
    PFileRecord FoundFile;
    ULONGLONG FileReference;
    NTSTATUS Status;

    if (!ParentDirectory || !Name || !File)
        return STATUS_INVALID_PARAMETER;
    *File = NULL;

    Status = ParentIndex.FindNextFile(ParentDirectory,
                                      Name,
                                      &FileReference,
                                      CanonicalizeName);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The high 16 bits are the sequence number, not part of the ordinal. */
    if (GetFRNFromFileRef(FileReference) > MAXULONG)
        return STATUS_NOT_IMPLEMENTED;
    Status = GetFileRecord(
        (ULONG)(FileReference & 0xFFFFFFFFFFFFULL),
        &FoundFile);
    if (!NT_SUCCESS(Status))
        return Status;
    if (GetSequenceFromFileRef(FileReference) != 0 &&
        FoundFile->Header->SequenceNumber !=
            GetSequenceFromFileRef(FileReference))
    {
        delete FoundFile;
        return STATUS_FILE_CORRUPT_ERROR;
    }

    *File = FoundFile;
    return STATUS_SUCCESS;
}

static NTSTATUS
ExtendMftDataToAllocation(
    _In_ PFileRecord MFTFile,
    _In_ ULONG FileRecordSize)
{
    static const UCHAR Zeroes[
        MFT_ALLOCATION_BITMAP_CHUNK_SIZE] = {};
    PAttribute DataAttribute;
    PAttribute BitmapAttribute;
    ULONGLONG Position;
    ULONGLONG RecordBytes;
    ULONGLONG RequiredBitmapLength;
    NTSTATUS Status;

    DataAttribute =
        MFTFile->GetAttribute(TypeData, NULL);
    if (!DataAttribute ||
        !DataAttribute->IsNonResident)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Position =
        DataAttribute->NonResident.DataSize;
    RecordBytes =
        DataAttribute->NonResident.AllocatedSize -
        DataAttribute->NonResident.AllocatedSize %
            FileRecordSize;

    while (Position < RecordBytes)
    {
        LARGE_INTEGER Offset;
        ULONG Length = (ULONG)min(
            RecordBytes - Position,
            (ULONGLONG)sizeof(Zeroes));

        if (Position > NTFS_MAX_SIGNED_OFFSET)
            return STATUS_FILE_TOO_LARGE;
        Offset.QuadPart = (LONGLONG)Position;
        Status = MFTFile->WriteFileData(
            TypeData,
            NULL,
            const_cast<PUCHAR>(Zeroes),
            &Length,
            &Offset);
        if (!NT_SUCCESS(Status))
            return Status;
        Position += Length;
    }

    BitmapAttribute =
        MFTFile->GetAttribute(TypeBitmap, NULL);
    if (!BitmapAttribute)
        return STATUS_FILE_CORRUPT_ERROR;
    Position = GetAttributeDataSize(BitmapAttribute);
    RequiredBitmapLength = ALIGN_UP_BY(
        (RecordBytes / FileRecordSize + 7) / 8,
        sizeof(ULONGLONG));

    while (Position < RequiredBitmapLength)
    {
        LARGE_INTEGER Offset;
        ULONG Length = (ULONG)min(
            RequiredBitmapLength - Position,
            (ULONGLONG)sizeof(Zeroes));

        Offset.QuadPart = (LONGLONG)Position;
        Status = MFTFile->WriteFileData(
            TypeBitmap,
            NULL,
            const_cast<PUCHAR>(Zeroes),
            &Length,
            &Offset);
        if (!NT_SUCCESS(Status))
            return Status;
        Position += Length;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::FindAllocationCandidate(_Out_ PULONGLONG Number)
{
    PAttribute BitmapAttribute;
    PUCHAR BitmapBuffer;
    ULONGLONG BitmapDataLength, BitmapByteCount, ByteOffset, Candidate = 0;
    ULONG ChunkLength, ReadLength;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;

    if (!MFTFile || !MFTDataAttr || !MFTDataAttr->IsNonResident || !FileRecordSize)
        return STATUS_INVALID_DEVICE_STATE;
    if (MFTDataAttr->NonResident.DataSize <
            FileRecordSize ||
        MFTDataAttr->NonResident.DataSize %
            FileRecordSize != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    const ULONGLONG RecordCount =
        MFTDataAttr->NonResident.DataSize /
        FileRecordSize;
    if (RecordCount <
        MFT_FIRST_ALLOCATABLE_FILE_RECORD)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    BitmapAttribute =
        MFTFile->GetAttribute(TypeBitmap, NULL);
    if (!BitmapAttribute)
        return STATUS_FILE_CORRUPT_ERROR;
    BitmapDataLength =
        GetAttributeDataSize(BitmapAttribute);
    BitmapByteCount =
        (RecordCount + 7) / 8;
    if (BitmapDataLength < BitmapByteCount)
        return STATUS_FILE_CORRUPT_ERROR;
    if (!AllocationScanBuffer)
    {
        AllocationScanBuffer =
            new(PagedPool, TAG_MFT)
                UCHAR[NTFS_METADATA_BLOCK_SIZE];
    }
    BitmapBuffer = AllocationScanBuffer;
    if (!BitmapBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    /*
     * Start where the last allocation left off. If that finds nothing, the
     * second pass covers the skipped region, so a full bitmap is still
     * detected and freed records are still reused.
     */
    ULONGLONG ScanStart = MFT_FIRST_ALLOCATABLE_FILE_RECORD / 8;
    ULONGLONG ScanLimit = BitmapByteCount;
    BOOLEAN SecondPass = FALSE;

    if (FreeRecordHint / 8 > ScanStart &&
        FreeRecordHint / 8 < BitmapByteCount)
    {
        ScanStart = FreeRecordHint / 8;
    }

ScanAgain:
    ByteOffset = ScanStart;
    while (ByteOffset < ScanLimit)
    {
        ChunkLength = (ULONG)min(
            BitmapByteCount - ByteOffset,
            NTFS_METADATA_BLOCK_SIZE - ByteOffset % NTFS_METADATA_BLOCK_SIZE);
        ReadLength = ChunkLength;
        Status = MFTFile->CopyData(
            BitmapAttribute,
            BitmapBuffer,
            &ReadLength,
            ByteOffset);
        if (!NT_SUCCESS(Status) || ReadLength != 0)
        {
            if (NT_SUCCESS(Status))
                Status = STATUS_END_OF_FILE;
            return Status;
        }

        for (ULONG Index = 0;
             Index < ChunkLength;
             Index++)
        {
            UCHAR ValidMask = 0xff;
            ULONGLONG FirstRecord =
                (ByteOffset + Index) * 8;

            if (FirstRecord + 8 > RecordCount)
            {
                ULONG ValidBits =
                    (ULONG)(RecordCount -
                            FirstRecord);
                ValidMask = (UCHAR)(
                    (1u << ValidBits) - 1u);
            }
            if ((BitmapBuffer[Index] &
                 ValidMask) != ValidMask)
            {
                for (ULONG Bit = 0;
                     Bit < 8;
                     Bit++)
                {
                    if ((ValidMask & (1u << Bit)) &&
                        !(BitmapBuffer[Index] &
                          (1u << Bit)) &&
                        FirstRecord + Bit >=
                            MFT_FIRST_ALLOCATABLE_FILE_RECORD)
                    {
                        Candidate =
                            FirstRecord + Bit;
                        Found = TRUE;
                        break;
                    }
                }
            }
            if (Found)
                break;
        }
        if (Found)
            break;
        ByteOffset += ChunkLength;
    }

    if (!Found && !SecondPass &&
        ScanStart > MFT_FIRST_ALLOCATABLE_FILE_RECORD / 8)
    {
        /* Cover the region the hint skipped over. */
        SecondPass = TRUE;
        ScanLimit = ScanStart;
        ScanStart = MFT_FIRST_ALLOCATABLE_FILE_RECORD / 8;
        goto ScanAgain;
    }

    *Number = Found ? Candidate : RecordCount;
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::AllocateFileRecord(
    _In_ ULONGLONG BaseFileReference,
    _In_ BOOLEAN IsDirectory,
    _Out_ PFileRecord* File)
{
    PAttribute BitmapAttribute;
    PFileRecord NewFile = NULL;
    ULONGLONG BitmapDataLength;
    ULONGLONG ByteOffset;
    ULONGLONG Candidate = 0;
    ULONGLONG RecordCount;
    ULONGLONG RequiredBitmapLength;
    ULONG ReadLength;
    USHORT SequenceNumber = 1;
    BOOLEAN RecordWritten = FALSE;
    UCHAR BitmapByte;
    UCHAR BitMask;
    NTSTATUS Status;

    if (!File)
        return STATUS_INVALID_PARAMETER;
    *File = NULL;
    if (!DiskVolume || DiskVolume->IsReadOnly ||
        !MFTFile || !MFTDataAttr ||
        !MFTDataAttr->IsNonResident ||
        FileRecordSize == 0)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }
    if (BaseFileReference != 0 &&
        (GetSequenceFromFileRef(
             BaseFileReference) == 0 ||
         GetFRNFromFileRef(
             BaseFileReference) == _MFT ||
         GetFRNFromFileRef(
             BaseFileReference) > MAXULONG))
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = FindAllocationCandidate(&Candidate);
    if (!NT_SUCCESS(Status))
        return Status;
    RecordCount = MFTDataAttr->NonResident.DataSize / FileRecordSize;
    BitmapAttribute = MFTFile->GetAttribute(TypeBitmap, NULL);
    ASSERT(BitmapAttribute != NULL);
    BitmapDataLength = GetAttributeDataSize(BitmapAttribute);
    if (Candidate < RecordCount)
        FreeRecordHint = Candidate + 1;

    else
    {
        if (Candidate > MAXULONG ||
            Candidate >
                NTFS_MAX_SIGNED_OFFSET /
                    FileRecordSize)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }
    }

    RequiredBitmapLength =
        ALIGN_UP_BY((Candidate + 8) / 8,
                    sizeof(ULONGLONG));
    if (RequiredBitmapLength > BitmapDataLength)
    {
        static const UCHAR Zeroes[
            MFT_ALLOCATION_BITMAP_CHUNK_SIZE] = {};
        ULONGLONG Position = BitmapDataLength;

        while (Position < RequiredBitmapLength)
        {
            LARGE_INTEGER Offset;
            ULONG Length = (ULONG)min(
                RequiredBitmapLength - Position,
                (ULONGLONG)sizeof(Zeroes));

            if (Position >
                NTFS_MAX_SIGNED_OFFSET)
            {
                Status = STATUS_FILE_TOO_LARGE;
                goto Done;
            }
            Offset.QuadPart = (LONGLONG)Position;
            Status = MFTFile->WriteFileData(
                TypeBitmap,
                NULL,
                const_cast<PUCHAR>(Zeroes),
                &Length,
                &Offset);
            if (!NT_SUCCESS(Status))
                goto Done;
            Position += Length;
        }
        BitmapAttribute =
            MFTFile->GetAttribute(TypeBitmap,
                                  NULL);
        if (!BitmapAttribute ||
            GetAttributeDataSize(BitmapAttribute) <
                RequiredBitmapLength)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
    }

    if (Candidate < RecordCount)
    {
        PUCHAR RawRecord = NULL;

        /* Record-sized scratch comes from the volume's free list; a pool
         * round trip per create costs more than the sequence check. */
        NtfsAcquireMutex(&DiskVolume->RecordPoolMutex);
        if (DiskVolume->RecordPoolHead &&
            DiskVolume->RecordPoolBufferSize == FileRecordSize)
        {
            RawRecord = DiskVolume->RecordPoolHead;
            DiskVolume->RecordPoolHead = *(PUCHAR*)RawRecord;
            DiskVolume->RecordPoolCount--;
        }
        NtfsReleaseMutex(&DiskVolume->RecordPoolMutex);
        if (!RawRecord)
        {
            RawRecord = new(PagedPool, TAG_MFT) UCHAR[FileRecordSize];
        }
        if (!RawRecord)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        ReadLength = FileRecordSize;
        Status = MFTFile->CopyData(
            MFTDataAttr,
            RawRecord,
            &ReadLength,
            Candidate * FileRecordSize);
        if (NT_SUCCESS(Status) &&
            ReadLength == 0 &&
            RtlCompareMemory(RawRecord,
                             "FILE",
                             4) == 4)
        {
            PFileRecordHeader OldHeader =
                reinterpret_cast<PFileRecordHeader>(
                    RawRecord);
            if ((!FileRecordHeaderHasNumber(OldHeader) ||
                 OldHeader->MFTRecordNumber ==
                    Candidate) &&
                OldHeader->SequenceNumber != 0)
            {
                SequenceNumber =
                    OldHeader->SequenceNumber;
            }
        }
        {
            BOOLEAN Pooled = FALSE;

            NtfsAcquireMutex(&DiskVolume->RecordPoolMutex);
            if (DiskVolume->RecordPoolCount < 512 &&
                (DiskVolume->RecordPoolCount == 0 ||
                 DiskVolume->RecordPoolBufferSize == FileRecordSize))
            {
                *(PUCHAR*)RawRecord = DiskVolume->RecordPoolHead;
                DiskVolume->RecordPoolHead = RawRecord;
                DiskVolume->RecordPoolBufferSize = FileRecordSize;
                DiskVolume->RecordPoolCount++;
                Pooled = TRUE;
            }
            NtfsReleaseMutex(&DiskVolume->RecordPoolMutex);
            if (!Pooled)
                delete[] RawRecord;
        }
        if (!NT_SUCCESS(Status) ||
            ReadLength != 0)
        {
            if (NT_SUCCESS(Status))
                Status = STATUS_END_OF_FILE;
            goto Done;
        }
    }

    NewFile = new(PagedPool, TAG_MFT)
        FileRecord(DiskVolume, FileRecordSize);
    if (!NewFile)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    Status = InitializeFileRecordBuffer(
        DiskVolume,
        FileRecordSize,
        (ULONG)Candidate,
        SequenceNumber,
        BaseFileReference,
        TRUE,
        NewFile);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (IsDirectory)
        NewFile->Header->Flags |= FR_IS_DIRECTORY;

    /*
     * Growing $MFT one record at a time interleaves its clusters with
     * ordinary allocations and floods record 0 with mapping pairs.
     * Reserve allocation in coarse chunks so the stream stays in long
     * runs; the record write below then never extends on its own.
     */
    {
        const ULONGLONG GrowthChunk =
            (ULONGLONG)MFT_ALLOCATION_GROWTH_CLUSTERS *
            BytesPerCluster(DiskVolume);
        ULONGLONG RecordEnd =
            ((ULONGLONG)Candidate + 1) *
            FileRecordSize;
        PAttribute CurrentDataAttr =
            MFTFile->GetAttribute(TypeData,
                                  NULL);

        if (CurrentDataAttr &&
            CurrentDataAttr->IsNonResident &&
            RecordEnd >
                CurrentDataAttr->
                    NonResident.AllocatedSize &&
            RecordEnd <=
                ~(ULONGLONG)0 - GrowthChunk)
        {
            NTSTATUS GrowthStatus =
                MFTFile->SetFileAllocationSize(
                    TypeData,
                    NULL,
                    ALIGN_UP_BY(RecordEnd,
                                GrowthChunk));
            if (!NT_SUCCESS(GrowthStatus))
            {
                DPRINT1(
                    "Chunked $MFT preallocation "
                    "failed: 0x%lx.\n",
                    GrowthStatus);
            }
            else
            {
                Status = ExtendMftDataToAllocation(
                    MFTFile,
                    FileRecordSize);
                if (!NT_SUCCESS(Status))
                    goto Done;
            }
        }
    }

    Status = WriteFileRecordToMFT(NewFile);
    if (!NT_SUCCESS(Status))
        goto Done;
    RecordWritten = TRUE;

    BitmapAttribute =
        MFTFile->GetAttribute(TypeBitmap, NULL);
    if (!BitmapAttribute)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    ByteOffset = Candidate >> 3;
    Status = ReadMftBitmapByte(
        MFTFile,
        BitmapAttribute,
        ByteOffset,
        &BitmapByte);
    if (!NT_SUCCESS(Status))
        goto Done;
    BitMask = (UCHAR)(1u << (Candidate & 7));
    if (BitmapByte & BitMask)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    Status = WriteMftBitmapByte(
        MFTFile,
        ByteOffset,
        (UCHAR)(BitmapByte | BitMask));
    if (!NT_SUCCESS(Status))
        goto Done;

    *File = NewFile;
    NewFile = NULL;
    Status = STATUS_SUCCESS;

Done:
    if (!NT_SUCCESS(Status) &&
        RecordWritten && NewFile)
    {
        (void)InitializeFileRecordBuffer(
            DiskVolume,
            FileRecordSize,
            NewFile->RecordNumber,
            NewFile->Header->SequenceNumber,
            0,
            FALSE,
            NewFile);
        (void)WriteFileRecordToMFT(NewFile);
    }
    delete NewFile;
    return Status;
}

NTSTATUS
MasterFileTable::DeallocateExtensionFileRecord(
    _Inout_ PFileRecord File)
{
    if (!File || !File->Header ||
        File->Header->BaseFileRecord == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    return DeallocateFileRecord(File);
}

NTSTATUS
MasterFileTable::DeallocateBaseFileRecord(
    _Inout_ PFileRecord File)
{
    if (!File || !File->Header ||
        File->Header->BaseFileRecord != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    return DeallocateFileRecord(File);
}

NTSTATUS
MasterFileTable::DeallocateFileRecord(
    _Inout_ PFileRecord File)
{
    PAttribute BitmapAttribute;
    ULONG FileRecordNumber;
    USHORT SequenceNumber;
    ULONGLONG ByteOffset;
    UCHAR BitmapByte;
    UCHAR BitMask;
    NTSTATUS Status;

    if (!DiskVolume || DiskVolume->IsReadOnly ||
        !MFTFile || !File || !File->Header ||
        !(File->Header->Flags & FR_IN_USE) ||
        File->RecordNumber <
            MFT_FIRST_ORDINARY_FILE_RECORD)
    {
        return STATUS_INVALID_PARAMETER;
    }

    FileRecordNumber =
        File->RecordNumber;

    /* The slot is free again, so let the next allocation see it. */
    if (File->RecordNumber < FreeRecordHint)
        FreeRecordHint = File->RecordNumber;
    BitmapAttribute =
        MFTFile->GetAttribute(TypeBitmap, NULL);
    if (!BitmapAttribute)
        return STATUS_FILE_CORRUPT_ERROR;
    ByteOffset = FileRecordNumber >> 3;
    Status = ReadMftBitmapByte(
        MFTFile,
        BitmapAttribute,
        ByteOffset,
        &BitmapByte);
    if (!NT_SUCCESS(Status))
        return Status;

    BitMask =
        (UCHAR)(1u << (FileRecordNumber & 7));
    if (!(BitmapByte & BitMask))
        return STATUS_NOT_FOUND;

    SequenceNumber =
        File->Header->SequenceNumber + 1;
    if (SequenceNumber == 0)
        SequenceNumber = 1;
    Status = InitializeFileRecordBuffer(
        DiskVolume,
        FileRecordSize,
        FileRecordNumber,
        SequenceNumber,
        0,
        FALSE,
        File);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WriteFileRecordToMFT(File);
    if (!NT_SUCCESS(Status))
        return Status;

    /*
     * Publish the record as free only after its in-use contents are gone.
     * A bitmap write failure therefore leaks a blank record rather than
     * allowing a later allocation to reuse a still-live extension record.
     */
    return WriteMftBitmapByte(
        MFTFile,
        ByteOffset,
        (UCHAR)(BitmapByte & ~BitMask));
}
