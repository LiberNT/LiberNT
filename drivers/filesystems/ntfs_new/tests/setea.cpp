/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Snapshot mutable set-EA input before validating and applying it
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <ntfs_linux.h>

#define _NTFSPROCS_
#define NTAPI
#define _Function_class_(x)
#define DRIVER_DISPATCH
#define IRP_MJ_QUERY_EA 7
#define IRP_MJ_SET_EA 8
#define IRP_MN_KERNEL_CALL 0x04
#define IO_DISK_INCREMENT 1
#define SL_INDEX_SPECIFIED 0x4
#define SL_RESTART_SCAN 0x1
#define SL_RETURN_SINGLE_ENTRY 0x2
#define FILE_READ_EA 0x8
#define FILE_WRITE_EA 0x10
#define FILE_NEED_EA 0x80
#define FO_FILE_MODIFIED 0x00001000
#define LX_FILE_METADATA_HAS_UID 0x1
#define LX_FILE_METADATA_HAS_GID 0x2
#define LX_FILE_METADATA_HAS_MODE 0x4
#define LX_FILE_METADATA_HAS_DEVICE_ID 0x8
#define LX_FILE_CASE_SENSITIVE_DIR 0x10
#define LX_FILE_METADATA_UID_EA_NAME "$LXUID"
#define LX_FILE_METADATA_GID_EA_NAME "$LXGID"
#define LX_FILE_METADATA_MODE_EA_NAME "$LXMOD"
#define LX_FILE_METADATA_DEVICE_ID_EA_NAME "$LXDEV"
#define UserMode 1
#define KernelMode 0
#define TAG_NTFS 0x4e544653u
#define POOL_QUOTA_FAIL_INSTEAD_OF_RAISE 0x8
#define EXCEPTION_EXECUTE_HANDLER 1
#define STATUS_EA_LIST_INCONSISTENT ((NTSTATUS)0x80000014)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xc0000001)
#define STATUS_INVALID_USER_BUFFER ((NTSTATUS)0xc00000e8)
#define STATUS_NONEXISTENT_EA_ENTRY ((NTSTATUS)0xc0000051)
#define PAGED_CODE() ((void)0)
#define ASSERT(x) ((void)0)
#define DPRINT1(...) ((void)0)
#define ANSI_NULL '\0'
#define _SEH2_TRY if (true) {
#define _SEH2_EXCEPT(x) } else {
#define _SEH2_END }
#define GetBuffer(Irp) ((Irp)->UserBuffer)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define _In_reads_bytes_opt_(x)
#define _Out_writes_bytes_to_(x,y)
#define _Out_writes_bytes_to_opt_(x,y)
#define _Out_writes_opt_(x)
#define _Outptr_result_buffer_(x)
#define _When_(x,y)
#define _Inout_updates_(x)
#define _Inout_updates_bytes_(x)
#define _Inexpressible_(x)
#define _Ret_maybenull_
#define _Reserved_
#define _Unreferenced_parameter_
#define _Inout_opt_

typedef char CHAR;
typedef CHAR* PCHAR;
typedef const CHAR* PCSTR;
typedef ULONG ACCESS_MASK;

typedef struct _FILE_FULL_EA_INFORMATION
{
    ULONG NextEntryOffset;
    UCHAR Flags;
    UCHAR EaNameLength;
    USHORT EaValueLength;
    CHAR EaName[1];
} FILE_FULL_EA_INFORMATION, *PFILE_FULL_EA_INFORMATION;

typedef struct _FILE_GET_EA_INFORMATION
{
    ULONG NextEntryOffset;
    UCHAR EaNameLength;
    CHAR EaName[1];
} FILE_GET_EA_INFORMATION, *PFILE_GET_EA_INFORMATION;

typedef struct _FILE_STAT_LX_INFORMATION
{
    LARGE_INTEGER FileId;
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    ULONG FileAttributes;
    ULONG ReparseTag;
    ULONG NumberOfLinks;
    ACCESS_MASK EffectiveAccess;
    ULONG LxFlags;
    ULONG LxUid;
    ULONG LxGid;
    ULONG LxMode;
    ULONG LxDeviceIdMajor;
    ULONG LxDeviceIdMinor;
} FILE_STAT_LX_INFORMATION, *PFILE_STAT_LX_INFORMATION;

typedef struct _IO_STATUS_BLOCK
{
    NTSTATUS Status;
    ULONG_PTR Information;
} IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;

typedef struct _FILE_OBJECT
{
    void* FsContext;
    void* FsContext2;
    ULONG Flags;
} FILE_OBJECT, *PFILE_OBJECT;

typedef struct _IO_STACK_LOCATION
{
    UCHAR MajorFunction;
    UCHAR MinorFunction;
    UCHAR Flags;
    PFILE_OBJECT FileObject;
    union
    {
        struct
        {
            ULONG Length;
            PVOID EaList;
            ULONG EaListLength;
            ULONG EaIndex;
        } QueryEa;
        struct
        {
            ULONG Length;
            PVOID EaBuffer;
            PVOID MdlAddress;
        } SetEa;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

typedef struct _IRP
{
    ULONG Flags;
    PVOID MdlAddress;
    PVOID UserBuffer;
    union
    {
        PVOID SystemBuffer;
    } AssociatedIrp;
    IO_STATUS_BLOCK IoStatus;
    int RequestorMode;
    IO_STACK_LOCATION Current;
    unsigned Completions;
} IRP, *PIRP;

typedef struct _DEVICE_OBJECT
{
    void* DeviceExtension;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef struct _FileContextBlock
{
    PNtfsFileRecord FileRec;
    ACCESS_MASK DesiredAccess;
    ULONG EaIndex;
} FileContextBlock, *PFileContextBlock;

typedef struct _VolumeContextBlock
{
    PNtfsVolume DiskVolume;
    LONG DirGeneration;
} VolumeContextBlock, *PVolumeContextBlock;

static PIO_STACK_LOCATION
IoGetCurrentIrpStackLocation(PIRP Irp)
{
    return &Irp->Current;
}

static void
IoCompleteRequest(PIRP Irp, int)
{
    ++Irp->Completions;
}

static void
KeEnterCriticalRegion()
{
}

static void
KeLeaveCriticalRegion()
{
}

static unsigned AllocationOrdinal;
static unsigned FailAllocationAt;
static unsigned LiveAllocations;

static void*
AllocatePool(SIZE_T Size)
{
    void* Block;

    ++AllocationOrdinal;
    if (AllocationOrdinal == FailAllocationAt)
        return NULL;
    Block = std::malloc(Size ? Size : 1);
    if (Block)
        ++LiveAllocations;
    return Block;
}

static void*
ExAllocatePoolWithTag(POOL_TYPE, SIZE_T Size, ULONG)
{
    return AllocatePool(Size);
}

static void*
ExAllocatePoolWithQuotaTag(POOL_TYPE, SIZE_T Size, ULONG)
{
    return AllocatePool(Size);
}

static void
ExFreePoolWithTag(void* Block, ULONG)
{
    if (Block)
        --LiveAllocations;
    std::free(Block);
}

static void
RtlZeroMemory(void* Buffer, SIZE_T Length)
{
    std::memset(Buffer, 0, Length);
}

static void
RtlCopyMemory(void* Destination, const void* Source, SIZE_T Length)
{
    std::memmove(Destination, Source, Length);
}

static BOOLEAN MutateAfterValidation;
static PFILE_FULL_EA_INFORMATION MutableInput;
static bool ValidationMutated;
static std::string StoredName;
static std::string StoredValue;

static NTSTATUS
IoCheckEaBufferValidity(PFILE_FULL_EA_INFORMATION EaBuffer,
                        ULONG EaLength,
                        PULONG ErrorOffset)
{
    PFILE_FULL_EA_INFORMATION Entry;
    ULONG Minimum;

    if (!EaBuffer || EaLength < FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName))
    {
        *ErrorOffset = 0;
        return STATUS_EA_LIST_INCONSISTENT;
    }
    Entry = EaBuffer;
    Minimum = FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) +
              Entry->EaNameLength + 1 + Entry->EaValueLength;
    if (EaLength < Minimum || Entry->EaNameLength == 0)
    {
        *ErrorOffset = 0;
        return STATUS_EA_LIST_INCONSISTENT;
    }
    if (MutateAfterValidation && MutableInput && !ValidationMutated)
    {
        PUCHAR MutableBytes = reinterpret_cast<PUCHAR>(MutableInput);

        MutableBytes[FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName)] = 'B';
        std::memcpy(MutableBytes + FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) +
                    MutableInput->EaNameLength + 1, "evil", 4);
        ValidationMutated = true;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
_SEH2_GetExceptionCode()
{
    return STATUS_UNSUCCESSFUL;
}

static FileContextBlock*
NtfsGetFileContext(PFILE_OBJECT Object)
{
    if (!Object)
        return NULL;
    return static_cast<FileContextBlock*>(Object->FsContext2 ? Object->FsContext2 : Object->FsContext);
}

static FileContextBlock*
NtfsGetMainResource(FileContextBlock* FileCB)
{
    return FileCB;
}

static BOOLEAN
ExAcquireResourceExclusiveLite(FileContextBlock*, BOOLEAN)
{
    return TRUE;
}

static void
ExReleaseResourceLite(FileContextBlock*)
{
}

static void
NtfsAcquireMetadata(VolumeContextBlock*)
{
}

static void
NtfsReleaseMetadata(VolumeContextBlock*)
{
}

static NTSTATUS
NtfsRefreshDirectoryRecord(VolumeContextBlock*, FileContextBlock*)
{
    return STATUS_SUCCESS;
}

static LONG
InterlockedIncrement(volatile LONG* Value)
{
    return ++*Value;
}

static void
InterlockedOr(volatile LONG* Value, LONG Bits)
{
    *Value |= Bits;
}

extern "C" NTSTATUS
NtfsFileRecordUpdateExtendedAttributes(PNtfsFileRecord,
                                       const NtfsExtendedAttributeUpdate* Updates,
                                       ULONG UpdateCount)
{
    if (UpdateCount != 1)
        return STATUS_INVALID_PARAMETER;
    StoredName.assign(reinterpret_cast<const char*>(Updates[0].Name), Updates[0].NameLength);
    StoredValue.assign(reinterpret_cast<const char*>(Updates[0].Value), Updates[0].ValueLength);
    return STATUS_SUCCESS;
}

extern "C" NTSTATUS
NtfsFileRecordReadExtendedAttributes(PNtfsFileRecord, PUCHAR, PULONG Length, PEAInformationEx)
{
    *Length = 0;
    return STATUS_NO_EAS_ON_FILE;
}

extern "C" BOOLEAN
NtfsFileRecordIsCaseSensitiveDirectory(PNtfsFileRecord)
{
    return FALSE;
}

extern "C" BOOLEAN
NtfsVolumeIsReadOnly(PNtfsVolume)
{
    return FALSE;
}

extern "C" NTSTATUS
NtfsGetNextExtendedAttribute(const UCHAR*, ULONG, PULONG, PNtfsExtendedAttributeView)
{
    return STATUS_NO_MORE_EAS;
}

#include "../ea.c"

static void
Check(bool Condition, const char* Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "setea: %s\n", Message);
        std::exit(1);
    }
}

struct SetEaResult
{
    NTSTATUS Status;
    NTSTATUS IoStatus;
    ULONG_PTR Information;
    unsigned Completions;
    ULONG ObjectFlags;
};

static SetEaResult
RunSetEa(bool Mutate, unsigned FailAllocation, ULONG InputLength, bool HaveInput)
{
    union
    {
        FILE_FULL_EA_INFORMATION Entry;
        UCHAR Bytes[64];
    } Buffer = {};
    FileContextBlock File = {};
    VolumeContextBlock Volume = {};
    FILE_OBJECT Object = {};
    DEVICE_OBJECT Device = {};
    IRP Irp = {};
    SetEaResult Result = {};

    PUCHAR EaBytes = Buffer.Bytes + FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName);

    std::strcpy(reinterpret_cast<char*>(EaBytes), "Alpha");
    Buffer.Entry.EaNameLength = 5;
    Buffer.Entry.EaValueLength = 4;
    std::memcpy(EaBytes + Buffer.Entry.EaNameLength + 1, "good", 4);
    File.FileRec = reinterpret_cast<PNtfsFileRecord>(&File);
    File.DesiredAccess = FILE_WRITE_EA;
    Volume.DiskVolume = reinterpret_cast<PNtfsVolume>(&Volume);
    Object.FsContext = &File;
    Device.DeviceExtension = &Volume;
    Irp.RequestorMode = UserMode;
    Irp.UserBuffer = HaveInput ? &Buffer : nullptr;
    Irp.Current.FileObject = &Object;
    Irp.Current.Parameters.SetEa.Length = InputLength;

    MutateAfterValidation = Mutate ? TRUE : FALSE;
    MutableInput = &Buffer.Entry;
    ValidationMutated = false;
    StoredName.clear();
    StoredValue.clear();
    AllocationOrdinal = 0;
    FailAllocationAt = FailAllocation;
    Result.Status = NtfsFsdSetEa(&Device, &Irp);
    Result.IoStatus = Irp.IoStatus.Status;
    Result.Information = Irp.IoStatus.Information;
    Result.Completions = Irp.Completions;
    Result.ObjectFlags = Object.Flags;
    Check(LiveAllocations == 0, "set-EA pool allocation leak");
    return Result;
}

int main()
{
    constexpr ULONG ExactInputLength =
        FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + 5 + 1 + 4;
    SetEaResult Result;

    Result = RunSetEa(false, 0, ExactInputLength, true);
    Check(Result.Status == STATUS_SUCCESS &&
          Result.IoStatus == STATUS_SUCCESS &&
          Result.Completions == 1,
          "unmutated set-EA completion state");
    Check(StoredName == "Alpha" && StoredValue == "good",
          "unmutated input was not applied");
    Check((Result.ObjectFlags & FO_FILE_MODIFIED) != 0,
          "file modification flag");

    Result = RunSetEa(true, 0, ExactInputLength, true);
    Check(Result.Status == STATUS_SUCCESS &&
          Result.IoStatus == STATUS_SUCCESS &&
          Result.Completions == 1,
          "mutated set-EA completion state");
    Check(ValidationMutated, "validation mutation hook did not run");
    Check(StoredName == "Alpha",
          "post-validation name mutation reached the EA update");
    Check(StoredValue == "good",
          "post-validation value mutation reached the EA update");

    Result = RunSetEa(false, 1, ExactInputLength, true);
    Check(Result.Status == STATUS_INSUFFICIENT_RESOURCES &&
          Result.IoStatus == STATUS_INSUFFICIENT_RESOURCES &&
          Result.Completions == 1 &&
          Result.Information == 0,
          "input-capture allocation failure state");
    Check(StoredName.empty() && StoredValue.empty(),
          "input-capture allocation failure still applied an update");

    Result = RunSetEa(false, 2, ExactInputLength, true);
    Check(Result.Status == STATUS_INSUFFICIENT_RESOURCES &&
          Result.IoStatus == STATUS_INSUFFICIENT_RESOURCES &&
          Result.Completions == 1 &&
          Result.Information == 0,
          "update-list allocation failure state");
    Check(StoredName.empty() && StoredValue.empty(),
          "update-list allocation failure still applied an update");

    Result = RunSetEa(false, 0, 0, true);
    Check(Result.Status == STATUS_EA_LIST_INCONSISTENT &&
          Result.Completions == 1 &&
          Result.Information == 0,
          "zero-length input boundary state");

    Result = RunSetEa(false, 0, ExactInputLength, false);
    Check(Result.Status == STATUS_INVALID_USER_BUFFER &&
          Result.Completions == 1 &&
          Result.Information == 0,
          "missing-input boundary state");

    std::printf("Set-EA input remains stable after validation; allocation and input boundaries are clean.\n");
    return 0;
}
