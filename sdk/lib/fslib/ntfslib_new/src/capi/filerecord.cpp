/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     C interface for FileRecord class
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

PNtfsFileRecord
NtfsFileRecordCreate(
    _In_ PNtfsVolume DiskVolume,
    _In_ ULONG FileRecordSize)
{
    PVolume Vol = reinterpret_cast<PVolume>(DiskVolume);

    if (!Vol)
        return nullptr;

    if (FileRecordSize == 0)
        return reinterpret_cast<PNtfsFileRecord>(new(NonPagedPool, TAG_FILE_RECORD) FileRecord(Vol));

    return reinterpret_cast<PNtfsFileRecord>(new(NonPagedPool, TAG_FILE_RECORD) FileRecord(Vol, FileRecordSize));
}

void
NtfsFileRecordDestroy(
    _In_opt_ PNtfsFileRecord Fr)
{
    if (!Fr)
        return;
    delete reinterpret_cast<PFileRecord>(Fr);
}

PFileRecordHeader
NtfsFileRecordGetHeader(
    _In_ PNtfsFileRecord Fr)
{
    return reinterpret_cast<PFileRecord>(Fr)->Header;
}

ULONG
NtfsFileRecordGetNumber(
    _In_ PNtfsFileRecord Fr)
{
    ASSERT(reinterpret_cast<PFileRecord>(Fr)->RecordNumber != MAXULONG);
    return reinterpret_cast<PFileRecord>(Fr)->RecordNumber;
}

ULONGLONG
NtfsFileRecordGetReference(
    _In_ PNtfsFileRecord Fr)
{
    PFileRecord Record = reinterpret_cast<PFileRecord>(Fr);

    ASSERT(Record->RecordNumber != MAXULONG);
    return ((ULONGLONG)Record->Header->SequenceNumber << 48) | Record->RecordNumber;
}

NTSTATUS
NtfsFileRecordCheckDurableState(
    _In_ PNtfsFileRecord Fr)
{
    PFileRecord Record = reinterpret_cast<PFileRecord>(Fr);

    return Record ? Record->CheckDurableState() : STATUS_INVALID_PARAMETER;
}

USHORT
NtfsFileRecordGetLinkCount(
    _In_ PNtfsFileRecord Fr)
{
    PFileRecord Record = reinterpret_cast<PFileRecord>(Fr);
    PFileRecordHeader Header = Record->Header;
    ULONG Offset = Header->AttributeOffset;
    USHORT Links = Header->HardLinkCount;

    while (Offset + 0x18 <= Header->ActualSize &&
           Header->ActualSize <= Header->AllocatedSize)
    {
        PAttribute Attribute = reinterpret_cast<PAttribute>(Record->Data + Offset);

        if (Attribute->AttributeType == TypeAttributeEndMarker ||
            Attribute->AttributeType > (ULONG)TypeFileName ||
            Attribute->Length < 0x18 ||
            Attribute->Length > Header->ActualSize - Offset)
        {
            break;
        }
        if (Attribute->AttributeType == (ULONG)TypeFileName &&
            !Attribute->IsNonResident &&
            Attribute->Resident.DataLength >= FIELD_OFFSET(FileNameEx, Name) &&
            reinterpret_cast<PFileNameEx>(GetResidentDataPointer(Attribute))->NameType == NAME_TYPE_DOS &&
            Links > 1)
        {
            Links--;
        }
        Offset += Attribute->Length;
    }
    return Links;
}

NTSTATUS
NtfsFileRecordRefresh(
    _Inout_ PNtfsFileRecord Fr,
    _In_ PNtfsFileRecord Refreshed)
{
    if (!Fr || !Refreshed)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(Fr);
    NTFS_FILE_RECORD_OPERATION(Refreshed);
    return reinterpret_cast<PFileRecord>(Fr)->RefreshFrom(
        *reinterpret_cast<PFileRecord>(Refreshed));
}

PAttribute
NtfsFileRecordGetAttribute(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType Type,
    _In_opt_ PWSTR Name)
{
    return reinterpret_cast<PFileRecord>(Fr)->GetAttribute(Type, Name);
}

UINT64
NtfsAttributeGetPhysicalAllocationSize(
    _In_opt_ PAttribute Attribute)
{
    if (!Attribute || !Attribute->IsNonResident)
        return 0;
    if ((Attribute->Flags &
         (ATTR_COMPRESSION_MASK | ATTR_SPARSE)) &&
        Attribute->Length >= 0x48)
    {
        return Attribute->
            NonResident.CompressedDataSize;
    }
    return Attribute->NonResident.AllocatedSize;
}

NTSTATUS
NtfsFileRecordGetAttributeData(
    _In_     PNtfsFileRecord Fr,
    _In_     AttributeType Type,
    _In_opt_ PWSTR Name,
    _Out_    PUCHAR *Data)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->GetAttributeData(Type, Name, Data);
}

NTSTATUS
NtfsFileRecordQueryDataStreams(
    _In_ PNtfsFileRecord FileRecord,
    _Out_opt_ PNtfsDataStreamInformation Streams,
    _Inout_ PULONG StreamCount)
{
    NTFS_FILE_RECORD_OPERATION(FileRecord);
    return reinterpret_cast<PFileRecord>(FileRecord)->
        QueryDataStreams(Streams, StreamCount);
}

NTSTATUS
NtfsFileRecordCopyData(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType Type,
    _In_opt_ PWSTR Name,
    _In_ PUCHAR Buffer,
    _Inout_ PULONG Length,
    _In_ ULONGLONG Offset)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->CopyData(Type, Name, Buffer, Length, Offset);
}

NTSTATUS
NtfsFileRecordGetBasicInformation(
    _In_ PNtfsFileRecord Fr,
    _Out_ PNtfsFileBasicInformation Information)
{
    if (!Information)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        GetBasicInformation(Information);
}

NTSTATUS
NtfsFileRecordSetBasicInformation(
    _In_ PNtfsFileRecord Fr,
    _In_ const NtfsFileBasicInformation* Information)
{
    if (!Information)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        SetBasicInformation(Information);
}

BOOLEAN
NtfsFileRecordIsCaseSensitiveDirectory(
    _In_ PNtfsFileRecord Fr)
{
    if (!Fr)
        return FALSE;
    return reinterpret_cast<PFileRecord>(Fr)->
        IsCaseSensitiveDirectory();
}

NTSTATUS
NtfsFileRecordSetCaseSensitiveDirectory(
    _In_ PNtfsFileRecord Fr,
    _In_ BOOLEAN CaseSensitive)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        SetCaseSensitiveDirectory(CaseSensitive);
}

NTSTATUS
NtfsFileRecordSetAutomaticTimestampMask(
    _In_ PNtfsFileRecord Fr,
    _In_ UINT32 Fields)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        SetAutomaticTimestampMask(Fields);
}

NTSTATUS
NtfsFileRecordDeferDirectoryTimes(
    _In_ PNtfsFileRecord Fr,
    _In_ BOOLEAN Defer)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    reinterpret_cast<PFileRecord>(Fr)->DeferDirectoryTimes(Defer);
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsFileRecordDeferFileNameUpdates(
    _In_ PNtfsFileRecord Fr,
    _In_ BOOLEAN Defer)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->DeferFileNameUpdates(Defer);
}

NTSTATUS
NtfsFileRecordFlushFileNameUpdates(
    _In_ PNtfsFileRecord Fr)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->FlushFileNameUpdates();
}

BOOLEAN
NtfsFileRecordNamesAreOutdated(
    _In_ PNtfsFileRecord Fr)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->NamesAreOutdated();
}

NTSTATUS
NtfsFileRecordRefreshNames(
    _In_ PNtfsFileRecord Fr)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->RefreshNames();
}

UINT32
NtfsFileRecordGetAutomaticTimestampMask(
    _In_ PNtfsFileRecord Fr)
{
    if (!Fr)
        return 0;
    return reinterpret_cast<PFileRecord>(Fr)->
        GetAutomaticTimestampMask();
}

NTSTATUS
NtfsFileRecordUpdateAutomaticTimestamps(
    _In_ PNtfsFileRecord Fr,
    _In_ UINT32 Fields)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        UpdateAutomaticTimestamps(Fields);
}

BOOLEAN
NtfsFileRecordIsWofBacked(
    _In_ PNtfsFileRecord Fr)
{
    return Fr && reinterpret_cast<PFileRecord>(Fr)->IsWofBacked();
}

NTSTATUS
NtfsFileRecordReadReparsePoint(
    _In_ PNtfsFileRecord Fr,
    _In_opt_ PUCHAR Buffer,
    _Inout_ PULONG BufferLength)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->ReadReparsePoint(
        Buffer,
        BufferLength);
}

NTSTATUS
NtfsFileRecordSetReparsePoint(
    _In_ PNtfsFileRecord Fr,
    _In_reads_bytes_(BufferLength)
        const UCHAR* Buffer,
    _In_ ULONG BufferLength)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        SetReparsePoint(Buffer, BufferLength);
}

NTSTATUS
NtfsFileRecordDeleteReparsePoint(
    _In_ PNtfsFileRecord Fr,
    _In_reads_bytes_(BufferLength)
        const UCHAR* Buffer,
    _In_ ULONG BufferLength)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        DeleteReparsePoint(Buffer, BufferLength);
}

NTSTATUS
NtfsFileRecordDeleteExternalBacking(
    _In_ PNtfsFileRecord Fr)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        DeleteExternalBacking();
}

NTSTATUS
NtfsFileRecordReadObjectId(
    _In_ PNtfsFileRecord Fr,
    _Out_ PObjectIdEx ObjectId)
{
    if (!ObjectId)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->ReadObjectId(ObjectId);
}

NTSTATUS
NtfsFileRecordSetObjectId(
    _In_ PNtfsFileRecord Fr,
    _In_ const ObjectIdEx* ObjectId)
{
    if (!ObjectId)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->SetObjectId(ObjectId);
}

NTSTATUS
NtfsFileRecordSetObjectIdExtended(
    _In_ PNtfsFileRecord Fr,
    _In_reads_bytes_(48) const UCHAR* ExtendedInfo)
{
    if (!ExtendedInfo)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->SetObjectIdExtended(ExtendedInfo);
}

NTSTATUS
NtfsFileRecordDeleteObjectId(
    _In_ PNtfsFileRecord Fr)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->DeleteObjectId();
}

NTSTATUS
NtfsFileRecordRenameDataStream(
    _In_ PNtfsFileRecord Fr,
    _In_opt_ PWSTR OldName,
    _In_opt_ PWSTR NewName,
    _In_ BOOLEAN ReplaceIfExists)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->RenameDataStream(OldName, NewName, ReplaceIfExists);
}

NTSTATUS
NtfsFileRecordReadExtendedAttributes(
    _In_ PNtfsFileRecord Fr,
    _In_opt_ PUCHAR Buffer,
    _Inout_ PULONG BufferLength,
    _Out_opt_ PEAInformationEx Information)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->ReadExtendedAttributes(
        Buffer,
        BufferLength,
        Information);
}

NTSTATUS
NtfsFileRecordUpdateExtendedAttributes(
    _In_ PNtfsFileRecord Fr,
    _In_reads_(UpdateCount)
        const NtfsExtendedAttributeUpdate* Updates,
    _In_ ULONG UpdateCount)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        UpdateExtendedAttributes(Updates,
                                 UpdateCount);
}

NTSTATUS
NtfsFileRecordReadSecurityDescriptor(
    _In_ PNtfsFileRecord Fr,
    _In_opt_ PUCHAR Buffer,
    _Inout_ PULONG BufferLength)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->ReadSecurityDescriptor(
        Buffer,
        BufferLength);
}

NTSTATUS
NtfsFileRecordReadCachedSecurityDescriptor(
    _In_ PNtfsFileRecord Fr,
    _In_opt_ PUCHAR Buffer,
    _Inout_ PULONG BufferLength)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->ReadCachedSecurityDescriptor(
        Buffer,
        BufferLength);
}

BOOLEAN
NtfsFileRecordHasAttributeList(
    _In_ PNtfsFileRecord Fr)
{
    return Fr && reinterpret_cast<PFileRecord>(Fr)->HasAttributeList();
}

NTSTATUS
NtfsFileRecordSetSecurityDescriptor(
    _In_ PNtfsFileRecord Fr,
    _In_reads_bytes_(BufferLength) const UCHAR* Buffer,
    _In_ ULONG BufferLength)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->SetSecurityDescriptor(
        Buffer,
        BufferLength);
}

NTSTATUS
NtfsFileRecordWriteFileData(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ PUCHAR Buffer,
    _Inout_ PULONG Length,
    _In_ PLARGE_INTEGER Offset)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->WriteFileData(AttrType, StreamName, Buffer, Length, Offset);
}

NTSTATUS
NtfsFileRecordCreateNamedDataStream(
    _In_ PNtfsFileRecord Fr,
    _In_ PWSTR StreamName)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->CreateNamedDataStream(StreamName);
}

NTSTATUS
NtfsFileRecordDeleteNamedDataStream(
    _In_ PNtfsFileRecord Fr,
    _In_ PWSTR StreamName)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->DeleteNamedDataStream(StreamName);
}

NTSTATUS
NtfsFileRecordSetFileDataSize(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ ULONGLONG NewSize)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->SetFileDataSize(
        AttrType,
        StreamName,
        NewSize);
}

NTSTATUS
NtfsFileRecordSetWriteSize(_In_ PNtfsFileRecord File, _In_ AttributeType Type,
                           _In_opt_ PWSTR Name, _In_ ULONGLONG EndOffset, _In_ ULONGLONG AllocationFloor)
{
    NTFS_FILE_RECORD_OPERATION(File);
    return reinterpret_cast<PFileRecord>(File)->SetFileDataSize(Type, Name, EndOffset, AllocationFloor);
}

ULONGLONG
NtfsFileRecordGetAllocationSignature(
    _In_ PNtfsFileRecord Fr)
{
    if (!Fr)
        return 0;
    return reinterpret_cast<PFileRecord>(Fr)->GetAllocationSignature();
}

NTSTATUS
NtfsGetAttributeRecordRange(_In_ PNtfsFileRecord File, _In_ PAttribute Attribute,
                            _Out_ PULONGLONG Offset, _Out_ PULONG Length)
{
    NTFS_FILE_RECORD_OPERATION(File);
    return reinterpret_cast<PFileRecord>(File)->GetRecordDiskRange(Offset, Length, Attribute);
}

NTSTATUS
NtfsFileRecordGetDiskRange(
    _In_ PNtfsFileRecord Fr,
    _Out_ PULONGLONG Offset,
    _Out_ PULONG Length)
{
    if (!Offset || !Length)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->GetRecordDiskRange(Offset, Length);
}

NTSTATUS NtfsFileRecordSetFileValidDataLength(_In_ PNtfsFileRecord Fr, _In_ AttributeType AttrType, _In_opt_ PWSTR StreamName, _In_ ULONGLONG NewValidDataLength)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->SetFileValidDataLength(AttrType, StreamName, NewValidDataLength);
}

NTSTATUS
NtfsFileRecordSetFileAllocationSize(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ ULONGLONG NewAllocationSize)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        SetFileAllocationSize(
            AttrType,
            StreamName,
        NewAllocationSize);
}

NTSTATUS
NtfsFileRecordSetSparse(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ BOOLEAN SetSparse)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->SetSparse(
        AttrType,
        StreamName,
        SetSparse);
}

NTSTATUS
NtfsFileRecordSetCompression(
    _In_ PNtfsFileRecord Fr,
    _In_opt_ PWSTR StreamName,
    _In_ BOOLEAN Compress)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->SetCompression(
        StreamName,
        Compress);
}

NTSTATUS
NtfsFileRecordMoveClusters(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ ULONGLONG StartingVcn,
    _In_ ULONGLONG StartingLcn,
    _In_ ULONG ClusterCount)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->MoveClusters(
        AttrType,
        StreamName,
        StartingVcn,
        StartingLcn,
        ClusterCount);
}

NTSTATUS
NtfsFileRecordGetCompression(
    _In_ PNtfsFileRecord Fr,
    _In_opt_ PWSTR StreamName,
    _Out_ PBOOLEAN Compressed)
{
    PFileRecord File = reinterpret_cast<PFileRecord>(Fr);
    PAttribute Attribute;

    if (!Compressed)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(Fr);
    *Compressed = FALSE;
    Attribute = (File->Header->Flags & FR_IS_DIRECTORY)
        ? File->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(NtfsI30Name))
        : File->GetAttribute(TypeData,
                             StreamName && StreamName[0] ? StreamName : NULL);
    if (!Attribute)
        return STATUS_NOT_FOUND;
    *Compressed = (Attribute->Flags & ATTR_COMPRESSION_MASK) != 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsFileRecordSetZeroData(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ ULONGLONG FileOffset,
    _In_ ULONGLONG BeyondFinalZero)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->SetZeroData(
        AttrType,
        StreamName,
        FileOffset,
        BeyondFinalZero);
}

NTSTATUS
NtfsFileRecordQueryAllocatedRanges(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ ULONGLONG FileOffset,
    _In_ ULONGLONG Length,
    _Out_opt_ PNtfsAllocatedRange Ranges,
    _Inout_ PULONG RangeCount)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        QueryAllocatedRanges(
            AttrType,
            StreamName,
            FileOffset,
            Length,
            Ranges,
            RangeCount);
}

NTSTATUS
NtfsFileRecordQueryRetrievalPointers(
    _In_ PNtfsFileRecord Fr,
    _In_ AttributeType AttrType,
    _In_opt_ PWSTR StreamName,
    _In_ ULONGLONG StartingVcn,
    _Out_ PULONGLONG ReturnedStartingVcn,
    _Out_opt_ PNtfsRetrievalExtent Extents,
    _Inout_ PULONG ExtentCount)
{
    NTFS_FILE_RECORD_OPERATION(Fr);
    return reinterpret_cast<PFileRecord>(Fr)->
        QueryRetrievalPointers(
            AttrType,
            StreamName,
            StartingVcn,
            ReturnedStartingVcn,
            Extents,
            ExtentCount);
}

#ifdef __cplusplus
}
#endif
