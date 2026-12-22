/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exercise file-size queries with a poisoned file record
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ntfs_linux.h>

#define _NTFSPROCS_
#define NTAPI
#define FORCEINLINE inline
#define C_ASSERT(x) static_assert(x, #x)
#define DECLSPEC_ALIGN(x)
#define MEMORY_ALLOCATION_ALIGNMENT 16
#define TAG_NTFS 0x4e544653u
#define PAGE_SIZE 4096
#define MAXLONGLONG ((LONGLONG)0x7fffffffffffffffll)
#define MAXULONG_PTR ((ULONG_PTR)~(ULONG_PTR)0)
#define UNICODE_NULL ((WCHAR)0)
#define COMPRESSION_FORMAT_LZNT1 ((USHORT)2)
#define FILE_ATTRIBUTE_READONLY 0x1u
#define FILE_ATTRIBUTE_NORMAL 0x80u
#define FILE_ATTRIBUTE_REPARSE_POINT 0x400u
#define FILE_ATTRIBUTE_SPARSE_FILE 0x200u
#define FILE_OPEN_BY_FILE_ID 0x2000u
#define FILE_OPEN_FOR_BACKUP_INTENT 0x4000u
#define FILE_WRITE_DATA 0x2u
#define FILE_WRITE_ATTRIBUTES 0x100u
#define FILE_ADD_FILE 0x2u
#define FILE_ADD_SUBDIRECTORY 0x4u
#define FILE_DELETE_CHILD 0x40u
#define DELETE 0x10000u
#define FO_FILE_MODIFIED 0x2u
#define FO_FILE_SIZE_CHANGED 0x4u
#define FO_NO_INTERMEDIATE_BUFFERING 0x8u
#define FO_OPENED_CASE_SENSITIVE 0x10u
#define IRP_MJ_QUERY_INFORMATION 5
#define IRP_MJ_SET_INFORMATION 6
#define IRP_MJ_DIRECTORY_CONTROL 12
#define IRP_MN_QUERY_DIRECTORY 1
#define IRP_MN_NOTIFY_CHANGE_DIRECTORY 2
#define SL_RESTART_SCAN 0x1
#define SL_RETURN_SINGLE_ENTRY 0x2
#define SL_WATCH_TREE 0x4
#define IO_DISK_INCREMENT 1
#define FILE_ACTION_ADDED 1
#define FILE_ACTION_REMOVED 2
#define FILE_ACTION_RENAMED_OLD_NAME 4
#define FILE_ACTION_RENAMED_NEW_NAME 5
#define FILE_NOTIFY_CHANGE_FILE_NAME 0x1
#define FILE_NOTIFY_CHANGE_DIR_NAME 0x2
#define FILE_NOTIFY_CHANGE_ATTRIBUTES 0x4
#define FILE_NOTIFY_CHANGE_SIZE 0x8
#define FILE_NOTIFY_CHANGE_LAST_WRITE 0x10
#define FILE_NOTIFY_CHANGE_CREATION 0x100
#define FILE_NOTIFY_CHANGE_LAST_ACCESS 0x20
#define FILE_DELETE_ON_CLOSE 0x1
#define FILE_DISPOSITION_DELETE 0x1
#define FILE_DISPOSITION_POSIX_SEMANTICS 0x2
#define FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK 0x4
#define FILE_DISPOSITION_ON_CLOSE 0x8
#define FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE 0x10
#define FILE_RENAME_REPLACE_IF_EXISTS 0x1
#define FILE_RENAME_POSIX_SEMANTICS 0x2
#define FILE_RENAME_SUPPRESS_PIN_STATE_INHERITANCE 0x4
#define FILE_RENAME_SUPPRESS_STORAGE_RESERVE_INHERITANCE 0x8
#define FILE_RENAME_PRESERVE_AVAILABLE_SPACE 0x30
#define FILE_RENAME_IGNORE_READONLY_ATTRIBUTE 0x40
#define FILE_RENAME_FORCE_RESIZE_SR 0x180
#define FILE_CS_FLAG_CASE_SENSITIVE_DIR 0x1
#define FILE_BYTE_ALIGNMENT 0x0
#define LX_FILE_METADATA_HAS_MODE 0x4
#define STATUS_PENDING ((NTSTATUS)0x00000103)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_NO_MORE_FILES ((NTSTATUS)0x80000006)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NOT_IMPLEMENTED ((NTSTATUS)0xC0000002)
#define STATUS_INVALID_INFO_CLASS ((NTSTATUS)0xC0000003)
#define STATUS_INFO_LENGTH_MISMATCH ((NTSTATUS)0xC0000004)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NO_SUCH_FILE ((NTSTATUS)0xC000000F)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_END_OF_FILE ((NTSTATUS)0xC0000011)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_INVALID_USER_BUFFER ((NTSTATUS)0xC00000E8)
#define STATUS_OBJECT_TYPE_MISMATCH ((NTSTATUS)0xC0000024)
#define STATUS_OBJECT_NAME_INVALID ((NTSTATUS)0xC0000033)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035)
#define STATUS_OBJECT_PATH_INVALID ((NTSTATUS)0xC0000039)
#define STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)0xC000003A)
#define STATUS_PRIVILEGE_NOT_HELD ((NTSTATUS)0xC0000061)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_MEDIA_WRITE_PROTECTED ((NTSTATUS)0xC00000A2)
#define STATUS_FILE_IS_A_DIRECTORY ((NTSTATUS)0xC00000BA)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_VOLUME_DISMOUNTED ((NTSTATUS)0xC000026E)
#define STATUS_FILE_CLOSED ((NTSTATUS)0xC0000128)
#define STATUS_NOT_A_DIRECTORY ((NTSTATUS)0xC0000103)
#define STATUS_NAME_TOO_LONG ((NTSTATUS)0xC0000106)
#define STATUS_DIRECTORY_NOT_EMPTY ((NTSTATUS)0xC0000101)
#define STATUS_CANNOT_DELETE ((NTSTATUS)0xC0000121)
#define STATUS_FILE_TOO_LARGE ((NTSTATUS)0xC0000904)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_USER_MAPPED_FILE ((NTSTATUS)0xC0000243)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define STATUS_NO_EAS_ON_FILE ((NTSTATUS)0xC0000052)
#define STATUS_OPERATION_NOT_SUPPORTED_IN_TRANSACTION ((NTSTATUS)0xC019005A)
#define EXCEPTION_EXECUTE_HANDLER 1
#define ASSERT(x) ((void)0)
#define NT_ASSERT(x) ((void)0)
#define DPRINT1(...) ((void)0)
#define BooleanFlagOn(F, SF) ((F) & (SF))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define GetBuffer(Irp) ((Irp)->AssociatedIrp.SystemBuffer)
#define ROUND_TO_PAGES(Size) (((ULONG_PTR)(Size) + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1))
#define CONTAINING_RECORD(Address, Type, Field) ((Type *)((char *)(Address) - FIELD_OFFSET(Type, Field)))
#define RTL_NUMBER_OF_FIELD(Type, Field) (sizeof(((Type*)0)->Field) / sizeof((((Type*)0)->Field)[0]))
#define RTL_CONSTANT_STRING(s) { sizeof(s) - sizeof((s)[0]), sizeof(s), (PWCHAR)(s) }
#define InitializeListHead(Head) ((Head)->Flink = (Head)->Blink = (Head))
#define IsListEmpty(Head) ((Head)->Flink == (Head))
#define InsertTailList(Head, Entry) do { (Entry)->Flink = (Head); (Entry)->Blink = (Head)->Blink; (Head)->Blink->Flink = (Entry); (Head)->Blink = (Entry); } while (0)
#define RemoveEntryList(Entry) do { (Entry)->Blink->Flink = (Entry)->Flink; (Entry)->Flink->Blink = (Entry)->Blink; } while (0)
#define _Function_class_(x)
#define _Inout_updates_(x)
#define _Out_writes_opt_(x)
#define _Outptr_result_buffer_(x)
#define _Outptr_result_maybenull_
#define _Field_size_(x)
#define _Field_size_bytes_(x)
#define _When_(x,y)
#define _Inexpressible_(x)
#define _Ret_maybenull_
#define _Out_writes_to_(x,y)
#define _Out_writes_bytes_to_(x,y)
#define _Out_writes_bytes_to_opt_(x,y)
#define _Inout_updates_bytes_to_(x,y)
#define _Inout_updates_opt_(x)
#define _Inout_updates_bytes_opt_(x)
#define _Out_writes_to_opt_(x,y)
#define _Inoutptr_
#define _Inout_opt_
#define _Reserved_
#define _In_reads_bytes_opt_(x)
#define _Unreferenced_parameter_
#define _Out_writes_(x)
#define _SEH2_TRY if (true) {
#define _SEH2_EXCEPT(x) } else {
#define _SEH2_END }
#define NOTHING
#define KernelMode 0
#define MmFlushForDelete 0

using VOID = void;
using PBOOLEAN = BOOLEAN*;
using PLIST_ENTRY = struct _LIST_ENTRY*;
struct _LIST_ENTRY { _LIST_ENTRY *Flink, *Blink; };
using LIST_ENTRY = _LIST_ENTRY;
struct _SLIST_ENTRY { _SLIST_ENTRY *Next; };
using SLIST_ENTRY = _SLIST_ENTRY;
using PSLIST_ENTRY = SLIST_ENTRY*;
union SLIST_HEADER { struct { SLIST_ENTRY *Next; ULONG Depth; ULONG Sequence; } s; unsigned long long Alignment; };
using PSLIST_HEADER = SLIST_HEADER*;
struct ERESOURCE { unsigned Acquisitions; };
using PERESOURCE = ERESOURCE*;
struct IO_CSQ {};
using PVPB = struct _VPB*;
using KSPIN_LOCK = ULONG_PTR;
struct EX_PUSH_LOCK { ULONG_PTR Value; };
struct EX_RUNDOWN_REF { ULONG_PTR Count; };
struct SHARE_ACCESS { int Unused; ULONG OpenCount; };
struct FILE_LOCK { int Unused; };
using PFILE_LOCK = FILE_LOCK*;
struct OPLOCK { int Unused; };
struct SECTION_OBJECT_POINTERS { void *DataSectionObject; void *SharedCacheMap; };
struct CC_FILE_SIZES { LARGE_INTEGER AllocationSize; LARGE_INTEGER FileSize; LARGE_INTEGER ValidDataLength; };
using PCC_FILE_SIZES = CC_FILE_SIZES*;
struct FSRTL_ADVANCED_FCB_HEADER { LARGE_INTEGER AllocationSize; LARGE_INTEGER FileSize; LARGE_INTEGER ValidDataLength; ERESOURCE *Resource; };
using PFSRTL_ADVANCED_FCB_HEADER = FSRTL_ADVANCED_FCB_HEADER*;
struct KEVENT { int Unused; };
using PKEVENT = KEVENT*;
using PETHREAD = void*;
struct NPAGED_LOOKASIDE_LIST { int Unused; };
using PNOTIFY_SYNC = void*;
struct TUNNEL { int Unused; };
using ACCESS_MASK = ULONG;
using PACCESS_MASK = ACCESS_MASK*;
using PNTSTATUS = NTSTATUS*;
struct SECURITY_SUBJECT_CONTEXT { int Unused; };
using PSECURITY_SUBJECT_CONTEXT = SECURITY_SUBJECT_CONTEXT*;
using PPRIVILEGE_SET = void*;
using PSECURITY_DESCRIPTOR = void*;
using KPROCESSOR_MODE = int;
using LOCK_OPERATION = int;
using HANDLE = void*;
using PHANDLE = HANDLE*;
using PMDL = struct MDL*;
struct MDL { MDL *Next; ULONG ByteCount; void *VirtualAddress; };
struct IO_STATUS_BLOCK { NTSTATUS Status; ULONG_PTR Information; };
using PIO_STATUS_BLOCK = IO_STATUS_BLOCK*;
struct FILE_OBJECT;
using PFILE_OBJECT = FILE_OBJECT*;
struct DEVICE_OBJECT { void *DeviceExtension; };
using PDEVICE_OBJECT = DEVICE_OBJECT*;
struct IO_STACK_LOCATION;
using PIO_STACK_LOCATION = IO_STACK_LOCATION*;
struct IRP;
using PIRP = IRP*;
struct FILE_OBJECT
{
    void *FsContext;
    void *FsContext2;
    SECTION_OBJECT_POINTERS *SectionObjectPointer;
    void *PrivateCacheMap;
    ULONG Flags;
    BOOLEAN DeletePending;
    LARGE_INTEGER CurrentByteOffset;
};
struct IO_STACK_LOCATION
{
    UCHAR MajorFunction;
    UCHAR MinorFunction;
    UCHAR Flags;
    UCHAR Control;
    PFILE_OBJECT FileObject;
    union
    {
        struct { ULONG Length; FILE_INFORMATION_CLASS FileInformationClass; } QueryFile;
        struct { ULONG Length; FILE_INFORMATION_CLASS FileInformationClass; PUNICODE_STRING FileName; } QueryDirectory;
        struct { ULONG CompletionFilter; } NotifyDirectory;
        struct { ULONG Length; FILE_INFORMATION_CLASS FileInformationClass; PFILE_OBJECT FileObject; BOOLEAN ReplaceIfExists; BOOLEAN AdvanceOnly; } SetFile;
    } Parameters;
};
struct IRP
{
    ULONG Flags;
    PMDL MdlAddress;
    void *UserBuffer;
    union { void *SystemBuffer; } AssociatedIrp;
    IO_STATUS_BLOCK IoStatus;
    int RequestorMode;
    IO_STACK_LOCATION Current;
};
using STRING = UNICODE_STRING;
using PSTRING = STRING*;
using PSIZE_T = SIZE_T*;
struct FILE_REPARSE_POINT_INFORMATION { LONGLONG FileReference; ULONG Tag; };
using PFILE_REPARSE_POINT_INFORMATION = FILE_REPARSE_POINT_INFORMATION*;

/* The portable header carries only the directory entries needed by ntfslib. */
struct FILE_BASIC_INFORMATION
{
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    ULONG FileAttributes;
};
using PFILE_BASIC_INFORMATION = FILE_BASIC_INFORMATION*;
struct FILE_STANDARD_INFORMATION
{
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    ULONG NumberOfLinks;
    BOOLEAN DeletePending;
    BOOLEAN Directory;
};
using PFILE_STANDARD_INFORMATION = FILE_STANDARD_INFORMATION*;
struct FILE_INTERNAL_INFORMATION { LARGE_INTEGER IndexNumber; };
using PFILE_INTERNAL_INFORMATION = FILE_INTERNAL_INFORMATION*;
struct FILE_EA_INFORMATION { ULONG EaSize; };
using PFILE_EA_INFORMATION = FILE_EA_INFORMATION*;
struct FILE_NAME_INFORMATION { ULONG FileNameLength; WCHAR FileName[1]; };
using PFILE_NAME_INFORMATION = FILE_NAME_INFORMATION*;
struct FILE_POSITION_INFORMATION { LARGE_INTEGER CurrentByteOffset; };
using PFILE_POSITION_INFORMATION = FILE_POSITION_INFORMATION*;
struct FILE_ACCESS_INFORMATION { ACCESS_MASK AccessFlags; };
struct FILE_MODE_INFORMATION { ULONG Mode; };
struct FILE_ALIGNMENT_INFORMATION { ULONG AlignmentRequirement; };
struct FILE_ID_128 { UCHAR Identifier[16]; };
struct FILE_ID_INFORMATION { ULONGLONG VolumeSerialNumber; FILE_ID_128 FileId; };
using PFILE_ID_INFORMATION = FILE_ID_INFORMATION*;
struct FILE_NETWORK_OPEN_INFORMATION
{
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    ULONG FileAttributes;
};
using PFILE_NETWORK_OPEN_INFORMATION = FILE_NETWORK_OPEN_INFORMATION*;
struct FILE_STREAM_INFORMATION
{
    ULONG NextEntryOffset;
    ULONG StreamNameLength;
    LARGE_INTEGER StreamSize;
    LARGE_INTEGER StreamAllocationSize;
    WCHAR StreamName[1];
};
using PFILE_STREAM_INFORMATION = FILE_STREAM_INFORMATION*;
struct FILE_COMPRESSION_INFORMATION
{
    LARGE_INTEGER CompressedFileSize;
    USHORT CompressionFormat;
    UCHAR CompressionUnitShift;
    UCHAR ChunkShift;
    UCHAR ClusterShift;
    UCHAR Reserved[3];
};
using PFILE_COMPRESSION_INFORMATION = FILE_COMPRESSION_INFORMATION*;
struct FILE_ATTRIBUTE_TAG_INFORMATION { ULONG FileAttributes; ULONG ReparseTag; };
using PFILE_ATTRIBUTE_TAG_INFORMATION = FILE_ATTRIBUTE_TAG_INFORMATION*;
struct FILE_CASE_SENSITIVE_INFORMATION { ULONG Flags; };
using PFILE_CASE_SENSITIVE_INFORMATION = FILE_CASE_SENSITIVE_INFORMATION*;
struct FILE_STAT_INFORMATION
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
};
struct FILE_STAT_LX_INFORMATION : FILE_STAT_INFORMATION
{
    ULONG LxFlags;
    ULONG LxUid;
    ULONG LxGid;
    ULONG LxMode;
    ULONG LxDeviceIdMajor;
    ULONG LxDeviceIdMinor;
};
using PFILE_STAT_LX_INFORMATION = FILE_STAT_LX_INFORMATION*;
struct FILE_ALL_INFORMATION
{
    FILE_BASIC_INFORMATION BasicInformation;
    FILE_STANDARD_INFORMATION StandardInformation;
    FILE_INTERNAL_INFORMATION InternalInformation;
    FILE_EA_INFORMATION EaInformation;
    FILE_ACCESS_INFORMATION AccessInformation;
    FILE_POSITION_INFORMATION PositionInformation;
    FILE_MODE_INFORMATION ModeInformation;
    FILE_ALIGNMENT_INFORMATION AlignmentInformation;
    FILE_NAME_INFORMATION NameInformation;
};
using PFILE_ALL_INFORMATION = FILE_ALL_INFORMATION*;
struct FILE_LINK_ENTRY_INFORMATION
{
    ULONG NextEntryOffset;
    LONGLONG ParentFileId;
    ULONG FileNameLength;
    WCHAR FileName[1];
};
using PFILE_LINK_ENTRY_INFORMATION = FILE_LINK_ENTRY_INFORMATION*;
struct FILE_LINKS_INFORMATION
{
    ULONG BytesNeeded;
    ULONG EntriesReturned;
    FILE_LINK_ENTRY_INFORMATION Entry;
};
using PFILE_LINKS_INFORMATION = FILE_LINKS_INFORMATION*;
struct FILE_RENAME_INFORMATION
{
    union { BOOLEAN ReplaceIfExists; ULONG Flags; };
    HANDLE RootDirectory;
    ULONG FileNameLength;
    WCHAR FileName[1];
};
using PFILE_RENAME_INFORMATION = FILE_RENAME_INFORMATION*;
struct FILE_LINK_INFORMATION
{
    union { BOOLEAN ReplaceIfExists; ULONG Flags; };
    HANDLE RootDirectory;
    ULONG FileNameLength;
    WCHAR FileName[1];
};
using PFILE_LINK_INFORMATION = FILE_LINK_INFORMATION*;
struct FILE_DISPOSITION_INFORMATION { BOOLEAN DeleteFile; };
using PFILE_DISPOSITION_INFORMATION = FILE_DISPOSITION_INFORMATION*;
struct FILE_DISPOSITION_INFORMATION_EX { ULONG Flags; };
using PFILE_DISPOSITION_INFORMATION_EX = FILE_DISPOSITION_INFORMATION_EX*;
struct FILE_END_OF_FILE_INFORMATION { LARGE_INTEGER EndOfFile; };
using PFILE_END_OF_FILE_INFORMATION = FILE_END_OF_FILE_INFORMATION*;
struct FILE_ALLOCATION_INFORMATION { LARGE_INTEGER AllocationSize; };
using PFILE_ALLOCATION_INFORMATION = FILE_ALLOCATION_INFORMATION*;
struct FILE_VALID_DATA_LENGTH_INFORMATION { LARGE_INTEGER ValidDataLength; };
using PFILE_VALID_DATA_LENGTH_INFORMATION = FILE_VALID_DATA_LENGTH_INFORMATION*;

#define FileBasicInformation ((FILE_INFORMATION_CLASS)4)
#define FileStandardInformation ((FILE_INFORMATION_CLASS)5)
#define FileInternalInformation ((FILE_INFORMATION_CLASS)6)
#define FileEaInformation ((FILE_INFORMATION_CLASS)7)
#define FileNameInformation ((FILE_INFORMATION_CLASS)9)
#define FileRenameInformation ((FILE_INFORMATION_CLASS)10)
#define FileLinkInformation ((FILE_INFORMATION_CLASS)11)
#define FileDispositionInformation ((FILE_INFORMATION_CLASS)13)
#define FilePositionInformation ((FILE_INFORMATION_CLASS)14)
#define FileAllInformation ((FILE_INFORMATION_CLASS)18)
#define FileAllocationInformation ((FILE_INFORMATION_CLASS)19)
#define FileEndOfFileInformation ((FILE_INFORMATION_CLASS)20)
#define FileAlternateNameInformation ((FILE_INFORMATION_CLASS)21)
#define FileStreamInformation ((FILE_INFORMATION_CLASS)22)
#define FileCompressionInformation ((FILE_INFORMATION_CLASS)28)
#define FileObjectIdInformation ((FILE_INFORMATION_CLASS)29)
#define FileReparsePointInformation ((FILE_INFORMATION_CLASS)33)
#define FileNetworkOpenInformation ((FILE_INFORMATION_CLASS)34)
#define FileAttributeTagInformation ((FILE_INFORMATION_CLASS)35)
#define FileValidDataLengthInformation ((FILE_INFORMATION_CLASS)39)
#define FileHardLinkInformation ((FILE_INFORMATION_CLASS)46)
#define FileNormalizedNameInformation ((FILE_INFORMATION_CLASS)48)
#define FileIdInformation ((FILE_INFORMATION_CLASS)59)
#define FileDispositionInformationEx ((FILE_INFORMATION_CLASS)64)
#define FileRenameInformationEx ((FILE_INFORMATION_CLASS)65)
#define FileStatInformation ((FILE_INFORMATION_CLASS)68)
#define FileStatLxInformation ((FILE_INFORMATION_CLASS)70)
#define FileCaseSensitiveInformation ((FILE_INFORMATION_CLASS)71)

#define Owner Unused
static inline WCHAR RtlUpcaseUnicodeChar(WCHAR C) { return C; }
static inline void *KeGetCurrentThread() { return nullptr; }
static inline BOOLEAN ReadBooleanAcquire(BOOLEAN volatile *Value) { return *Value; }
static inline void *ReadPointerAcquire(void *volatile *Value) { return (void*)*Value; }
static inline LONG ReadAcquire(LONG volatile *Value) { return *Value; }
static inline LONG InterlockedCompareExchange(LONG volatile *Target, LONG Exchange, LONG Comparand) { LONG Old=*Target; if(Old==Comparand)*Target=Exchange; return Old; }
static inline LONG InterlockedIncrement(LONG volatile *Target) { return ++*Target; }
static inline void *InterlockedCompareExchangePointer(void *volatile *Target, void *Exchange, void *Comparand) { void *Old=(void*)*Target; if(Old==Comparand)*Target=Exchange; return Old; }
static inline void *InterlockedExchangePointer(void *volatile *Target, void *Exchange) { void *Old=(void*)*Target; *Target=Exchange; return Old; }
static inline BOOLEAN KeAreApcsDisabled() { return TRUE; }
static inline BOOLEAN ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return Resource->Acquisitions != 0; }
static inline ULONG ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return Resource->Acquisitions; }
static inline void ExfAcquirePushLockExclusive(EX_PUSH_LOCK*) {}
static inline void ExfReleasePushLockExclusive(EX_PUSH_LOCK*) {}
static inline void ExfAcquirePushLockShared(EX_PUSH_LOCK*) {}
static inline void ExfReleasePushLockShared(EX_PUSH_LOCK*) {}
static inline BOOLEAN ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN) { ++Resource->Acquisitions; return TRUE; }
static inline BOOLEAN ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN) { ++Resource->Acquisitions; return TRUE; }
static inline void ExReleaseResourceLite(PERESOURCE Resource) { --Resource->Acquisitions; }
#include <ntfs_km.h>
#include "../include/ctxblks.h"
#include "../include/usn.h"
#define USN_REASON_RENAME_OLD_NAME 0x00001000u
#define USN_REASON_RENAME_NEW_NAME 0x00002000u
#define USN_REASON_BASIC_INFO_CHANGE 0x00008000u
#define USN_REASON_HARD_LINK_CHANGE 0x00010000u
#define USN_REASON_STREAM_CHANGE 0x00200000u
#undef Owner

static int GetAttributeCalls;
static NTSTATUS DurableStatus = STATUS_SUCCESS;
static FileRecordHeader RecordHeader = {};
static Attribute DataAttribute = {};

static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Current; }
static void IoCompleteRequest(PIRP Irp, int) { ++Irp->Flags; }
static void KeEnterCriticalRegion() {}
static void KeLeaveCriticalRegion() {}
static void *ExAllocatePoolWithTag(int, SIZE_T Size, ULONG) { return std::malloc(Size); }
static void *ExAllocatePoolZero(int, SIZE_T Size, ULONG) { return std::calloc(1, Size); }
static void *ExAllocatePoolUninitialized(int, SIZE_T Size, ULONG) { return std::malloc(Size); }
static void ExFreePoolWithTag(void *Block, ULONG) { std::free(Block); }
static void ExFreePool(void *Block) { std::free(Block); }
static void RtlZeroMemory(void *Buffer, SIZE_T Length) { std::memset(Buffer, 0, Length); }
static void RtlCopyMemory(void *Dest, const void *Source, SIZE_T Length) { std::memmove(Dest, Source, Length); }
static void RtlMoveMemory(void *Dest, const void *Source, SIZE_T Length) { std::memmove(Dest, Source, Length); }
static int RtlCompareMemory(const void *A, const void *B, SIZE_T Length) { return std::memcmp(A, B, Length) == 0 ? (int)Length : 0; }
static SIZE_T HostWcsLen(PCWSTR Source)
{
    SIZE_T Length = 0;
    while (Source && Source[Length])
        ++Length;
    return Length;
}
static void RtlInitUnicodeString(PUNICODE_STRING Destination, PCWSTR Source)
{
    Destination->Buffer = const_cast<PWCHAR>(Source);
    Destination->Length = Source ? (USHORT)(HostWcsLen(Source) * sizeof(WCHAR)) : 0;
    Destination->MaximumLength = Destination->Length;
}
static BOOLEAN RtlEqualUnicodeString(PCUNICODE_STRING A, PCUNICODE_STRING B, BOOLEAN) { return A->Length == B->Length && std::memcmp(A->Buffer, B->Buffer, A->Length) == 0; }
static BOOLEAN RtlPrefixUnicodeString(PCUNICODE_STRING Prefix, PCUNICODE_STRING Value, BOOLEAN) { return Prefix->Length <= Value->Length && std::memcmp(Prefix->Buffer, Value->Buffer, Prefix->Length) == 0; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock, PFileContextBlock) { return STATUS_SUCCESS; }
NTSTATUS NtfsTxfNormalizedName(PVolumeContextBlock, PFileContextBlock, PWCHAR, ULONG, PULONG) { return STATUS_OBJECT_NAME_NOT_FOUND; }
NTSTATUS NtfsReferenceNameParent(PVolumeContextBlock, PUNICODE_STRING, PStreamContextBlock*, PUNICODE_STRING) { return STATUS_OBJECT_NAME_NOT_FOUND; }
VOID NtfsDereferenceStreamContext(PVolumeContextBlock, PStreamContextBlock) {}
NTSTATUS NtfsQueryLxMetadata(PFileContextBlock, PFILE_STAT_LX_INFORMATION) { return STATUS_SUCCESS; }
PCUNICODE_STRING NtfsTxfDisplayName(PFileContextBlock FileCB) { return &FileCB->FileName; }

#ifndef NTFS_ROLLBACK_DRIVER
extern "C" UINT64 NtfsAttributeGetPhysicalAllocationSize(PAttribute Attribute) { return Attribute && Attribute->IsNonResident ? Attribute->NonResident.AllocatedSize : 0; }


extern "C" PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume) { return nullptr; }
extern "C" NTSTATUS NtfsMasterFileTableGetLinkShortName(PNtfsMasterFileTable, PNtfsFileRecord, ULONGLONG, PUNICODE_STRING, PUNICODE_STRING) { return STATUS_OBJECT_NAME_NOT_FOUND; }
extern "C" NTSTATUS NtfsMasterFileTableGetPathFromFileReference(PNtfsMasterFileTable, ULONGLONG, PWCHAR, ULONG, PULONG) { return STATUS_OBJECT_NAME_NOT_FOUND; }
extern "C" NTSTATUS NtfsMasterFileTableGetLinkName(PNtfsMasterFileTable, PNtfsFileRecord, ULONGLONG, PUNICODE_STRING, PUNICODE_STRING) { return STATUS_OBJECT_NAME_NOT_FOUND; }
extern "C" NTSTATUS NtfsFileRecordReadReparsePoint(PNtfsFileRecord, PUCHAR, PULONG) { return STATUS_NOT_FOUND; }
extern "C" NTSTATUS NtfsVolumeQueryInformation(PNtfsVolume, PNtfsVolumeInformation Information)
{
    Information->VolumeSerialNumber = 0x12345678;
    return STATUS_SUCCESS;
}
extern "C" NTSTATUS NtfsFileRecordReadExtendedAttributes(PNtfsFileRecord, PUCHAR, PULONG, PEAInformationEx) { return STATUS_NO_EAS_ON_FILE; }
extern "C" NTSTATUS NtfsMasterFileTableEnumerateLinks(PNtfsMasterFileTable, PNtfsFileRecord, PULONG, PULONGLONG, PUNICODE_STRING) { return STATUS_NO_MORE_ENTRIES; }
extern "C" NTSTATUS NtfsFileRecordQueryDataStreams(PNtfsFileRecord, PNtfsDataStreamInformation Streams, PULONG StreamCount)
{
    if (!StreamCount || *StreamCount == 0)
        return STATUS_BUFFER_TOO_SMALL;
    *StreamCount = 0;
    (void)Streams;
    return STATUS_SUCCESS;
}
extern "C" NTSTATUS NtfsFileRecordGetCompression(PNtfsFileRecord, PWSTR, PBOOLEAN Compressed)
{
    *Compressed = FALSE;
    return STATUS_SUCCESS;
}
extern "C" UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume) { return 1; }
extern "C" BOOLEAN NtfsFileRecordIsCaseSensitiveDirectory(PNtfsFileRecord) { return FALSE; }
extern "C" NTSTATUS NtfsFileRecordCheckDurableState(PNtfsFileRecord) { return DurableStatus; }
extern "C" NTSTATUS NtfsFileRecordGetBasicInformation(PNtfsFileRecord, PNtfsFileBasicInformation Information)
{
    std::memset(Information, 0, sizeof(*Information));
    Information->FileAttributes = FILE_ATTRIBUTE_NORMAL;
    return STATUS_SUCCESS;
}
extern "C" PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord) { return &RecordHeader; }
extern "C" PAttribute NtfsFileRecordGetAttribute(PNtfsFileRecord, AttributeType, PWSTR)
{
    ++GetAttributeCalls;
    return &DataAttribute;
}
extern "C" USHORT NtfsFileRecordGetLinkCount(PNtfsFileRecord) { return 1; }
extern "C" ULONGLONG NtfsFileRecordGetReference(PNtfsFileRecord) { return 0x1000000000001ULL; }
extern "C" ULONG NtfsFileRecordGetNumber(PNtfsFileRecord) { return 1; }
#endif

static NTSTATUS FsRtlCheckOplock(...) { return STATUS_SUCCESS; }
static void FsRtlNotifyFullChangeDirectory(...) {}
static BOOLEAN MmCanFileBeTruncated(SECTION_OBJECT_POINTERS*, PLARGE_INTEGER) { return TRUE; }
static void CcFlushCache(SECTION_OBJECT_POINTERS*, PLARGE_INTEGER, ULONG, PIO_STATUS_BLOCK IoStatus) { IoStatus->Status = STATUS_SUCCESS; IoStatus->Information = 0; }
static NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock, PFileContextBlock, BOOLEAN) { return STATUS_SUCCESS; }
static NTSTATUS NtfsApplyPendingArchive(PVolumeContextBlock, PFileContextBlock) { return STATUS_SUCCESS; }
static LONG InterlockedExchange(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target = Value; return Old; }
static int _wcsicmp(PCWSTR A, PCWSTR B)
{
    while (*A && *B && (*A == *B || (*A >= L'a' && *A <= L'z' && *A - L'a' + L'A' == *B) || (*B >= L'a' && *B <= L'z' && *B - L'a' + L'A' == *A)))
    {
        ++A;
        ++B;
    }
    return (int)*A - (int)*B;
}
static NTSTATUS _SEH2_GetExceptionCode() { return STATUS_SUCCESS; }
static BOOLEAN FsRtlIsNameInExpression(PUNICODE_STRING, PUNICODE_STRING, BOOLEAN, void*) { return TRUE; }
static void FsRtlNotifyFullReportChange(void*, void*, void*, ULONG, ULONG, void*, void*, ULONG, void*) {}
static void InterlockedOr(volatile LONG *Target, LONG Value) { *Target |= Value; }
static void SeCaptureSubjectContext(PSECURITY_SUBJECT_CONTEXT) {}
static void SeReleaseSubjectContext(PSECURITY_SUBJECT_CONTEXT) {}
static void SeFreePrivileges(void*) {}
static BOOLEAN MmFlushImageSection(SECTION_OBJECT_POINTERS*, int) { return TRUE; }
static BOOLEAN CcIsFileCached(PFILE_OBJECT) { return TRUE; }
static void CcSetFileSizes(PFILE_OBJECT, PCC_FILE_SIZES) {}
static BOOLEAN CcPurgeCacheSection(SECTION_OBJECT_POINTERS*, PLARGE_INTEGER, ULONG, BOOLEAN) { return TRUE; }
#include "../fileinfo.c"

static void Check(bool Condition, const char *Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "%s\n", Message);
        std::exit(1);
    }
}

static void InitializeEmptyLists(VolumeContextBlock& Volume)
{
    for (ULONG Index = 0; Index < RTL_NUMBER_OF(Volume.StreamHash); Index++)
        InitializeListHead(&Volume.StreamHash[Index]);
    for (ULONG Index = 0; Index < RTL_NUMBER_OF(Volume.LinkHash); Index++)
        InitializeListHead(&Volume.LinkHash[Index]);
}

static NTSTATUS QueryStandard(VolumeContextBlock& Volume,
                              FileContextBlock& File,
                              FILE_OBJECT& Object,
                              FILE_STANDARD_INFORMATION& Standard,
                              ULONG& Length)
{
    DEVICE_OBJECT Device = {};
    IRP Irp = {};

    Device.DeviceExtension = &Volume;
    Irp.AssociatedIrp.SystemBuffer = &Standard;
    Irp.Current.FileObject = &Object;
    Irp.Current.Parameters.QueryFile.Length = Length;
    Irp.Current.Parameters.QueryFile.FileInformationClass = FileStandardInformation;
    const NTSTATUS Status = NtfsFsdQueryInformation(&Device, &Irp);
    Length = Irp.IoStatus.Information;
    return Status;
}

#ifdef NTFS_ROLLBACK_DRIVER
#define DBG_UNREFERENCED_PARAMETER(x) ((void)(x))
#define FSRTL_CACHE_TOP_LEVEL_IRP 1
static void FsRtlEnterFileSystem() {}
static void FsRtlExitFileSystem() {}
static void IoSetTopLevelIrp(PIRP) {}
static BOOLEAN FsRtlAreThereCurrentFileLocks(PFILE_LOCK) { return FALSE; }
static BOOLEAN FsRtlOplockIsFastIoPossible(OPLOCK*) { return TRUE; }
static BOOLEAN NtfsQueryOpen(PDEVICE_OBJECT, PIRP, PFILE_NETWORK_OPEN_INFORMATION) { return FALSE; }

static unsigned CopyReadCalls;
static BOOLEAN FsRtlCopyRead(PFILE_OBJECT, PLARGE_INTEGER, ULONG Length, BOOLEAN, ULONG,
                             void *Buffer, PIO_STATUS_BLOCK IoStatus, PDEVICE_OBJECT)
{
    ++CopyReadCalls;
    std::memset(Buffer, 'x', Length);
    IoStatus->Status = STATUS_SUCCESS;
    IoStatus->Information = Length;
    return TRUE;
}
#include "../fastio.c"

// Each process injects one failure. Keep the same open object and cache across it.
void CheckRollbackDriver(PNtfsVolume Disk, PNtfsFileRecord Record, LONGLONG Size, bool Failed)
{
    static VolumeContextBlock Volume = {};
    static StreamContextBlock Stream = {};
    static FileContextBlock File = {};
    static FILE_OBJECT Object = {};
    static DEVICE_OBJECT Device = {};
    if (!Failed)
    {
        InitializeEmptyLists(Volume);
        Volume.DiskVolume = Disk;
        Volume.BytesPerSector = 512;
        Stream.FileReference = NtfsFileRecordGetReference(Record);
        InitializeListHead(&Stream.HashEntry);
        InitializeListHead(&Stream.NativeScb.CcbList);
        File.FileRec = Record;
        File.StreamCB = &Stream;
        File.RequestedType = TypeData;
        Object.FsContext = &Stream;
        Object.FsContext2 = &File;
        Device.DeviceExtension = &Volume;
    }
    Check(File.FileRec == Record && Volume.DiskVolume == Disk, "rollback changed the open record");

    FILE_STANDARD_INFORMATION Standard = {};
    ULONG Length = sizeof(Standard);
    NTSTATUS Expected = Failed ? STATUS_FILE_CORRUPT_ERROR : STATUS_SUCCESS;
    NTSTATUS Status = QueryStandard(Volume, File, Object, Standard, Length);
    Check(Status == Expected && Length == (Failed ? 0 : sizeof(Standard)) &&
          Standard.EndOfFile.QuadPart == (Failed ? 0 : Size), "unexpected size query across rollback");

    LARGE_INTEGER Offset = {};
    IO_STATUS_BLOCK IoStatus = {};
    UCHAR Byte = 0;
    Check(NtfsFastIoRead(&Object, &Offset, 1, TRUE, 0, &Byte, &IoStatus, &Device),
          "fast read did not complete across rollback");
    Check(CopyReadCalls == 1 && Byte == (Failed ? 0 : 'x') &&
          IoStatus.Status == Expected && IoStatus.Information == (Failed ? 0 : 1),
          "unexpected cache access across rollback");
}
#else
int main()
{
    VolumeContextBlock Volume = {};
    StreamContextBlock Stream = {};
    FileContextBlock File = {};
    FILE_OBJECT Object = {};
    FILE_STANDARD_INFORMATION Standard = {};
    ULONG Length = sizeof(Standard);
    int RecordOwner = 0;
    int VolumeOwner = 0;

    InitializeEmptyLists(Volume);
    Volume.DiskVolume = reinterpret_cast<PNtfsVolume>(&VolumeOwner);
    Volume.BytesPerSector = 512;
    Stream.FileReference = 1;
    InitializeListHead(&Stream.HashEntry);
    InitializeListHead(&Stream.NativeScb.CcbList);
    File.FileRec = reinterpret_cast<PNtfsFileRecord>(&RecordOwner);
    File.StreamCB = &Stream;
    File.RequestedType = TypeData;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;

    RecordHeader.Flags = 0;
    DataAttribute.IsNonResident = FALSE;
    DataAttribute.Resident.DataLength = 4;

    NTSTATUS Status = QueryStandard(Volume, File, Object, Standard, Length);
    Check(Status == STATUS_SUCCESS, "unpoisoned size query fails");
    Check(GetAttributeCalls == 1, "unpoisoned size query does not inspect its data stream");
    Check(Standard.EndOfFile.QuadPart == 4, "unpoisoned size query returns the wrong stream size");
    Check(Stream.MainResource.Acquisitions == 0, "unpoisoned size query leaks its stream resource");

    Standard = {};
    Length = sizeof(Standard);
    GetAttributeCalls = 0;
    DurableStatus = STATUS_FILE_CORRUPT_ERROR;
    Status = QueryStandard(Volume, File, Object, Standard, Length);
    Check(GetAttributeCalls == 0, "poisoned size query consumes a stale raw attribute");
    Check(Status == STATUS_FILE_CORRUPT_ERROR, "poisoned size query returns the wrong status");
    Check(Standard.EndOfFile.QuadPart == 0, "poisoned size query reports a stale stream size");
    Check(Stream.MainResource.Acquisitions == 0, "poisoned size query leaks its stream resource");
    return 0;
}
#endif
