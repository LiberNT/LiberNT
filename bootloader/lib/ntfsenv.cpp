/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     NTFS library environment and file writes on boot devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <ntfslib_new.h>
#include <ntfslib_new_internal.h>
#include <ntfsbl.h>
#include <ntfsformat.h>

#define NTFS_BL_PATH_CHARS 520
#define NTFS_BL_WRITE_CHUNK 0x100000
#define NTFS_BL_SECTOR_SIZE 512
#define NTFS_BL_CLUSTER_SIZE 4096

typedef struct _NTFS_BL_FORMAT_TARGET
{
    PUCHAR Base;
    ULONGLONG Size;
} NTFS_BL_FORMAT_TARGET, *PNTFS_BL_FORMAT_TARGET;

extern "C" {

BOOLEAN
DkRead(
    _In_ struct _DK_DEVICE* Device,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _Out_writes_bytes_(Length) PVOID Buffer);

BOOLEAN
DkWrite(
    _In_ struct _DK_DEVICE* Device,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_reads_bytes_(Length) const VOID* Buffer);

BOOLEAN
DkFlush(
    _In_ struct _DK_DEVICE* Device);

PVOID
FwAllocate(
    _In_ SIZE_T Size);

VOID
FwFree(
    _In_ PVOID Memory);

BOOLEAN
FwGetTime(
    _Out_ PTIME_FIELDS Time);

}

BOOLEAN
NtfsIsNameInExpressionFallback(
    _In_ PUNICODE_STRING Expression,
    _In_ PUNICODE_STRING Name,
    _In_ BOOLEAN IgnoreCase,
    _In_opt_ PWCHAR UpcaseTable);

static struct _DK_DEVICE* NtfsBlDevice;
static PNtfsVolume NtfsBlVolume;

extern "C" {

void*
NtfsAllocatePoolWithTag(POOL_TYPE PoolType, size_t Size, ULONG Tag)
{
    UNREFERENCED_PARAMETER(PoolType);
    UNREFERENCED_PARAMETER(Tag);
    return FwAllocate(Size);
}

void
NtfsFreePool(void* pObject)
{
    if (pObject)
        FwFree(pObject);
}

void
NtfsInitializeMutex(_Out_ PFAST_MUTEX Mutex)
{
    UNREFERENCED_PARAMETER(Mutex);
}

void
NtfsAcquireMutex(_Inout_ PFAST_MUTEX Mutex)
{
    UNREFERENCED_PARAMETER(Mutex);
}

void
NtfsReleaseMutex(_Inout_ PFAST_MUTEX Mutex)
{
    UNREFERENCED_PARAMETER(Mutex);
}

void*
NtfsReadPointerAcquire(_In_ void* const volatile* Source)
{
    return *Source;
}

void
NtfsWritePointerRelease(_Out_ void* volatile* Destination, _In_opt_ void* Value)
{
    *Destination = Value;
}

NTSTATUS
NtfsQuerySystemTime(_Out_ PULONGLONG NtfsTime)
{
    TIME_FIELDS Fields;
    LARGE_INTEGER Time;

    /* Firmware without a clock, such as U-Boot on a board with no RTC driver, fails GetTime */
    if (!FwGetTime(&Fields) || !RtlTimeFieldsToTime(&Fields, &Time))
        Time.QuadPart = 0;

    *NtfsTime = (ULONGLONG)Time.QuadPart;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsGenerate8dot3Name(_In_ PCUNICODE_STRING Name,
                      _Inout_ PGENERATE_NAME_CONTEXT Context,
                      _Inout_ PUNICODE_STRING ShortName)
{
    return NtfsGenerate8dot3NameFallback(Name, Context, ShortName);
}

BOOLEAN
NtfsIsNameInExpression(_In_ PUNICODE_STRING Expression,
                       _In_ PUNICODE_STRING Name,
                       _In_ BOOLEAN IgnoreCase,
                       _In_opt_ PWCHAR UpcaseTable)
{
    return NtfsIsNameInExpressionFallback(Expression, Name, IgnoreCase, UpcaseTable);
}

NTSTATUS
NtfsReadVolumeContext(_In_opt_ void* Context,
                      _In_ ULONG BytesPerSector,
                      _In_ ULONGLONG Offset,
                      _In_ ULONG Length,
                      _Inout_ PUCHAR Buffer)
{
    UNREFERENCED_PARAMETER(BytesPerSector);
    return DkRead(static_cast<struct _DK_DEVICE*>(Context), Offset, Length, Buffer)
        ? STATUS_SUCCESS : STATUS_UNEXPECTED_IO_ERROR;
}

NTSTATUS
NtfsWriteVolumeContext(_In_opt_ void* Context,
                       _In_ ULONG BytesPerSector,
                       _In_ ULONGLONG Offset,
                       _In_ ULONG Length,
                       _Inout_ PUCHAR Buffer)
{
    UNREFERENCED_PARAMETER(BytesPerSector);
    return DkWrite(static_cast<struct _DK_DEVICE*>(Context), Offset, Length, Buffer)
        ? STATUS_SUCCESS : STATUS_UNEXPECTED_IO_ERROR;
}

NTSTATUS
NtfsFlushVolumeContext(_In_opt_ void* Context)
{
    return DkFlush(static_cast<struct _DK_DEVICE*>(Context)) ? STATUS_SUCCESS : STATUS_UNEXPECTED_IO_ERROR;
}

NTSTATUS
NtfsReadVolume(_In_ ULONGLONG Offset,
               _In_ ULONG Length,
               _Inout_ PUCHAR Buffer)
{
    return NtfsReadVolumeContext(NtfsBlDevice, 0, Offset, Length, Buffer);
}

NTSTATUS
NtfsWriteVolume(_In_ ULONGLONG Offset,
                _In_ ULONG Length,
                _Inout_ PUCHAR Buffer)
{
    return NtfsWriteVolumeContext(NtfsBlDevice, 0, Offset, Length, Buffer);
}

}

static
NTSTATUS
NtfsBlPath(
    _In_ PCSTR Path,
    _Out_writes_(NTFS_BL_PATH_CHARS) PWCHAR Output,
    _Out_ PULONG Chars)
{
    const UCHAR* Cursor = reinterpret_cast<const UCHAR*>(Path);
    ULONG CodePoint, Needed, Index, Count = 0;

    Output[Count++] = L'\\';
    while (*Cursor)
    {
        if (*Cursor < 0x80)
        {
            CodePoint = *Cursor++;
            Needed = 0;
        }
        else if ((*Cursor & 0xE0) == 0xC0)
        {
            CodePoint = *Cursor++ & 0x1F;
            Needed = 1;
        }
        else if ((*Cursor & 0xF0) == 0xE0)
        {
            CodePoint = *Cursor++ & 0x0F;
            Needed = 2;
        }
        else if ((*Cursor & 0xF8) == 0xF0)
        {
            CodePoint = *Cursor++ & 0x07;
            Needed = 3;
        }
        else
        {
            return STATUS_OBJECT_NAME_INVALID;
        }

        for (Index = 0; Index < Needed; Index++)
        {
            if ((Cursor[Index] & 0xC0) != 0x80)
                return STATUS_OBJECT_NAME_INVALID;
            CodePoint = (CodePoint << 6) | (Cursor[Index] & 0x3F);
        }
        Cursor += Needed;

        if (CodePoint == '/' || CodePoint == '\\')
        {
            if (Output[Count - 1] == L'\\')
                return STATUS_OBJECT_NAME_INVALID;
            CodePoint = '\\';
        }

        if (Count + 3 > NTFS_BL_PATH_CHARS)
            return STATUS_NAME_TOO_LONG;

        if (CodePoint >= 0x10000)
        {
            CodePoint -= 0x10000;
            Output[Count++] = static_cast<WCHAR>(0xD800 + (CodePoint >> 10));
            Output[Count++] = static_cast<WCHAR>(0xDC00 + (CodePoint & 0x3FF));
        }
        else
        {
            Output[Count++] = static_cast<WCHAR>(CodePoint);
        }
    }

    if (Count > 1 && Output[Count - 1] == L'\\')
        Count--;

    Output[Count] = UNICODE_NULL;
    *Chars = Count;
    return Count > 1 ? STATUS_SUCCESS : STATUS_OBJECT_NAME_INVALID;
}

static
NTSTATUS
NtfsBlCreate(
    _Inout_updates_(Chars + 1) PWCHAR Path,
    _In_ ULONG Chars,
    _In_ BOOLEAN IsDirectory)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(NtfsBlVolume);
    PNtfsFileRecord File = NULL;
    NTSTATUS Status;
    WCHAR Saved;
    ULONG End;

    for (End = 1; End <= Chars; End++)
    {
        if (End != Chars && Path[End] != L'\\')
            continue;

        Saved = Path[End];
        Path[End] = UNICODE_NULL;
        Status = NtfsMasterFileTableGetFileRecordFromQuery(Mft, Path, &File);
        if (NT_SUCCESS(Status))
        {
            if (End != Chars || IsDirectory)
            {
                Status = (NtfsFileRecordGetHeader(File)->Flags & FR_IS_DIRECTORY)
                    ? STATUS_SUCCESS : STATUS_NOT_A_DIRECTORY;
            }
            else
            {
                Status = (NtfsFileRecordGetHeader(File)->Flags & FR_IS_DIRECTORY)
                    ? STATUS_FILE_IS_A_DIRECTORY
                    : NtfsFileRecordSetFileDataSize(File, TypeData, NULL, 0);
            }
        }
        else if (Status == STATUS_NOT_FOUND)
        {
            Status = NtfsMasterFileTableCreateFile(Mft,
                                                   Path,
                                                   End,
                                                   (End != Chars || IsDirectory) ? TRUE : FALSE,
                                                   0,
                                                   &File);
        }
        NtfsFileRecordDestroy(File);
        File = NULL;
        Path[End] = Saved;

        if (!NT_SUCCESS(Status))
            return Status;
    }

    return STATUS_SUCCESS;
}

extern "C" {

NTSTATUS
NtfsBlMount(
    _In_ struct _DK_DEVICE* Device)
{
    NTSTATUS Status;

    NtfsBlUnmount();
    NtfsBlDevice = Device;
    NtfsSetReadOnlyMode(FALSE);
    Status = NtfsProbePartitionAndOpenVolumeEx(512, Device, &NtfsBlVolume);
    if (!NT_SUCCESS(Status))
    {
        NtfsBlVolume = NULL;
        NtfsBlDevice = NULL;
    }
    return Status;
}

NTSTATUS
NtfsBlUnmount(VOID)
{
    BOOLEAN Flushed = TRUE;

    if (NtfsBlVolume)
    {
        NtfsVolumeDestroy(NtfsBlVolume);
        NtfsBlVolume = NULL;
        Flushed = DkFlush(NtfsBlDevice);
    }
    NtfsBlDevice = NULL;
    return Flushed ? STATUS_SUCCESS : STATUS_UNEXPECTED_IO_ERROR;
}

NTSTATUS
NtfsBlReadFile(
    _In_ PCSTR Path,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Read)
{
    WCHAR Name[NTFS_BL_PATH_CHARS];
    PNtfsFileRecord File = NULL;
    NTSTATUS Status;
    ULONG Chars;

    *Read = 0;
    if (!NtfsBlVolume)
        return STATUS_DEVICE_NOT_READY;

    Status = NtfsBlPath(Path, Name, &Chars);
    if (NT_SUCCESS(Status))
        Status = NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(NtfsBlVolume), Name, &File);
    if (NT_SUCCESS(Status))
    {
        Chars = Length;
        Status = NtfsFileRecordCopyData(File, TypeData, NULL, static_cast<PUCHAR>(Buffer), &Chars, 0);
        if (NT_SUCCESS(Status))
            *Read = Length - Chars;
    }
    NtfsFileRecordDestroy(File);
    return Status;
}

NTSTATUS
NtfsBlWriteFile(
    _In_ PCSTR Path,
    _In_reads_bytes_(Size) const VOID* Data,
    _In_ ULONG Size)
{
    WCHAR Name[NTFS_BL_PATH_CHARS];
    PNtfsFileRecord File = NULL;
    PAttribute Attribute;
    LARGE_INTEGER Offset;
    NTSTATUS Status;
    ULONG Chars, Length;

    if (!NtfsBlVolume)
        return STATUS_DEVICE_NOT_READY;

    Status = NtfsBlPath(Path, Name, &Chars);
    if (NT_SUCCESS(Status))
        Status = NtfsBlCreate(Name, Chars, FALSE);
    if (NT_SUCCESS(Status))
        Status = NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(NtfsBlVolume), Name, &File);

    for (Offset.QuadPart = 0; NT_SUCCESS(Status) && (ULONG)Offset.QuadPart < Size; Offset.QuadPart += Length)
    {
        Length = Size - (ULONG)Offset.QuadPart;
        if (Length > NTFS_BL_WRITE_CHUNK)
            Length = NTFS_BL_WRITE_CHUNK;
        Chars = Length;
        Status = NtfsFileRecordWriteFileData(File,
                                             TypeData,
                                             NULL,
                                             const_cast<PUCHAR>(static_cast<const UCHAR*>(Data)) + Offset.QuadPart,
                                             &Length,
                                             &Offset);
        if (NT_SUCCESS(Status) && Length != Chars)
            Status = STATUS_END_OF_FILE;
    }

    if (NT_SUCCESS(Status))
    {
        Attribute = NtfsFileRecordGetAttribute(File, TypeData, NULL);
        if (Attribute && Attribute->IsNonResident)
            Status = NtfsFileRecordSetFileAllocationSize(File, TypeData, NULL, Size);
    }

    NtfsFileRecordDestroy(File);
    return Status;
}

NTSTATUS
NtfsBlCreateDirectory(
    _In_ PCSTR Path)
{
    WCHAR Name[NTFS_BL_PATH_CHARS];
    NTSTATUS Status;
    ULONG Chars;

    if (!NtfsBlVolume)
        return STATUS_DEVICE_NOT_READY;

    Status = NtfsBlPath(Path, Name, &Chars);
    return NT_SUCCESS(Status) ? NtfsBlCreate(Name, Chars, TRUE) : Status;
}

NTSTATUS
NtfsBlOpenFile(
    _In_ PCSTR Path,
    _Out_ PVOID* Handle,
    _Out_opt_ PULONGLONG Size,
    _Out_opt_ PBOOLEAN IsDirectory)
{
    WCHAR Name[NTFS_BL_PATH_CHARS];
    PNtfsFileRecord File = NULL;
    PAttribute Attribute;
    NTSTATUS Status;
    ULONG Chars;

    *Handle = NULL;
    if (!NtfsBlVolume)
        return STATUS_DEVICE_NOT_READY;

    Status = NtfsBlPath(Path, Name, &Chars);
    if (NT_SUCCESS(Status))
        Status = NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(NtfsBlVolume), Name, &File);
    if (!NT_SUCCESS(Status))
        return Status;

    if (IsDirectory)
        *IsDirectory = (NtfsFileRecordGetHeader(File)->Flags & FR_IS_DIRECTORY) ? TRUE : FALSE;
    if (Size)
    {
        Attribute = NtfsFileRecordGetAttribute(File, TypeData, NULL);
        *Size = Attribute ? GetAttributeDataSize(Attribute) : 0;
    }
    *Handle = File;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsBlReadFileAt(
    _In_ PVOID Handle,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Read)
{
    ULONG Remaining = Length;
    NTSTATUS Status;

    *Read = 0;
    Status = NtfsFileRecordCopyData(static_cast<PNtfsFileRecord>(Handle),
                                    TypeData,
                                    NULL,
                                    static_cast<PUCHAR>(Buffer),
                                    &Remaining,
                                    Offset);
    if (NT_SUCCESS(Status))
        *Read = Length - Remaining;
    return Status;
}

VOID
NtfsBlCloseFile(
    _In_opt_ PVOID Handle)
{
    NtfsFileRecordDestroy(static_cast<PNtfsFileRecord>(Handle));
}

NTSTATUS
NtfsBlDeleteFile(
    _In_ PCSTR Path,
    _In_ BOOLEAN IsDirectory)
{
    WCHAR Name[NTFS_BL_PATH_CHARS];
    NTSTATUS Status;
    ULONG Chars;

    if (!NtfsBlVolume)
        return STATUS_DEVICE_NOT_READY;

    Status = NtfsBlPath(Path, Name, &Chars);
    return NT_SUCCESS(Status)
        ? NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(NtfsBlVolume), Name, Chars, IsDirectory)
        : Status;
}

static
NTSTATUS
NtfsBlFormatWrite(
    _In_ void* Context,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ const void* Buffer)
{
    PNTFS_BL_FORMAT_TARGET Target = static_cast<PNTFS_BL_FORMAT_TARGET>(Context);

    if (Offset > Target->Size || Length > Target->Size - Offset)
        return STATUS_INVALID_PARAMETER;

    RtlCopyMemory(Target->Base + Offset, Buffer, Length);
    return STATUS_SUCCESS;
}

static
void*
NtfsBlFormatAllocate(
    _In_ void* Context,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(Context);
    return FwAllocate(Length);
}

static
void
NtfsBlFormatFree(
    _In_ void* Context,
    _In_ void* Buffer)
{
    UNREFERENCED_PARAMETER(Context);
    FwFree(Buffer);
}

NTSTATUS
NtfsBlFormatMemory(
    _Out_writes_bytes_all_(Size) PVOID Volume,
    _In_ ULONGLONG Size,
    _In_ ULONG HiddenSectors,
    _In_ PCWSTR Label)
{
    NtfsFormatParameters Parameters;
    NTFS_BL_FORMAT_TARGET Target;
    NTSTATUS Status;

    if (Size == 0 || Size % NTFS_BL_CLUSTER_SIZE != 0)
        return STATUS_INVALID_PARAMETER;

    Target.Base = static_cast<PUCHAR>(Volume);
    Target.Size = Size;
    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Status = NtfsQuerySystemTime(&Parameters.CurrentTime);
    if (!NT_SUCCESS(Status))
        return Status;

    Parameters.TotalSectors = Size / NTFS_BL_SECTOR_SIZE;
    Parameters.BytesPerSector = NTFS_BL_SECTOR_SIZE;
    Parameters.SectorsPerCluster = NTFS_BL_CLUSTER_SIZE / NTFS_BL_SECTOR_SIZE;
    Parameters.SectorsPerTrack = 63;
    Parameters.NumberOfHeads = 255;
    Parameters.HiddenSectors = HiddenSectors;
    Parameters.MediaDescriptor = 0xF8;
    Parameters.VolumeLabel = Label;
    Parameters.QuickFormat = TRUE;
    Parameters.IoContext = &Target;
    Parameters.Write = NtfsBlFormatWrite;
    Parameters.Allocate = NtfsBlFormatAllocate;
    Parameters.Free = NtfsBlFormatFree;
    return NtfsVolumeFormat(&Parameters);
}

NTSTATUS
NtfsBlWriteFileAt(
    _In_ PVOID Handle,
    _In_ ULONGLONG Offset,
    _In_reads_bytes_(Length) const VOID* Buffer,
    _In_ ULONG Length)
{
    LARGE_INTEGER Position;
    ULONG Written = Length;
    NTSTATUS Status;

    Position.QuadPart = static_cast<LONGLONG>(Offset);
    Status = NtfsFileRecordWriteFileData(static_cast<PNtfsFileRecord>(Handle),
                                         TypeData,
                                         NULL,
                                         const_cast<PUCHAR>(static_cast<const UCHAR*>(Buffer)),
                                         &Written,
                                         &Position);
    if (NT_SUCCESS(Status) && Written != Length)
        Status = STATUS_END_OF_FILE;
    return Status;
}

NTSTATUS
NtfsBlCreateWimFile(
    _In_ PCSTR Path,
    _In_ ULONG FileAttributes,
    _In_ ULONGLONG Size,
    _In_reads_bytes_opt_(ReparseLength) const UCHAR* Reparse,
    _In_ ULONG ReparseLength)
{
    WCHAR Name[NTFS_BL_PATH_CHARS];
    PNtfsFileRecord File = NULL;
    NTSTATUS Status;
    ULONG Chars;

    if (!NtfsBlVolume)
        return STATUS_DEVICE_NOT_READY;

    FileAttributes &= FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
    Status = NtfsBlPath(Path, Name, &Chars);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Size != 0)
    {
        return NtfsMasterFileTableCreateWofFile(NtfsVolumeGetMft(NtfsBlVolume),
                                                Name,
                                                Chars,
                                                FileAttributes,
                                                Size,
                                                Reparse,
                                                ReparseLength);
    }

    Status = NtfsMasterFileTableCreateFile(NtfsVolumeGetMft(NtfsBlVolume), Name, Chars, FALSE, FileAttributes, &File);
    NtfsFileRecordDestroy(File);
    return Status;
}

NTSTATUS
NtfsBlQuerySpace(
    _Out_ PULONGLONG FreeBytes,
    _Out_ PULONG ClusterSize)
{
    NtfsVolumeInformation Information;
    NTSTATUS Status;

    *FreeBytes = 0;
    *ClusterSize = 0;
    if (!NtfsBlVolume)
        return STATUS_DEVICE_NOT_READY;

    Status = NtfsVolumeQueryInformation(NtfsBlVolume, &Information);
    if (NT_SUCCESS(Status))
    {
        *FreeBytes = Information.FreeClusters * Information.BytesPerCluster;
        *ClusterSize = Information.BytesPerCluster;
    }
    return Status;
}

NTSTATUS
NtfsBlSetDirty(
    _In_ BOOLEAN Dirty)
{
    NTSTATUS Status;

    if (!NtfsBlVolume)
        return STATUS_DEVICE_NOT_READY;

    Status = NtfsVolumeSetFlags(NtfsBlVolume, Dirty ? VOL_DIRTY : 0, Dirty ? 0 : VOL_DIRTY);
    if (NT_SUCCESS(Status) && !DkFlush(NtfsBlDevice))
        Status = STATUS_UNEXPECTED_IO_ERROR;
    return Status;
}

}
