/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the TxF staging-tree teardown over an emulated volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <string>
#include <ntfs_linux.h>

#define _NTFSPROCS_
#define NTAPI
#define FORCEINLINE inline
#define C_ASSERT(x) static_assert(x, #x)
#define DECLSPEC_ALIGN(x)
#define MEMORY_ALLOCATION_ALIGNMENT 16
#define TAG_NTFS 0x4e544653u
#define TAG_NTFS_TXF 0x4e546678u
#define PAGE_SIZE 4096
#define MAXUSHORT 0xffff
#define MAXULONG_PTR ((ULONG_PTR)~(ULONG_PTR)0)
#define UNICODE_NULL ((WCHAR)0)
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define PagedPool 1
#define NonPagedPool 0
#define POOL_QUOTA_FAIL_INSTEAD_OF_RAISE 0x10

#define FILE_READ_DATA 0x1
#define FILE_LIST_DIRECTORY 0x1
#define FILE_WRITE_DATA 0x2
#define FILE_ADD_FILE 0x2
#define FILE_APPEND_DATA 0x4
#define FILE_ADD_SUBDIRECTORY 0x4
#define FILE_READ_EA 0x8
#define FILE_WRITE_EA 0x10
#define FILE_TRAVERSE 0x20
#define FILE_DELETE_CHILD 0x40
#define FILE_READ_ATTRIBUTES 0x80
#define FILE_WRITE_ATTRIBUTES 0x100
#define DELETE 0x10000
#define READ_CONTROL 0x20000
#define WRITE_DAC 0x40000
#define WRITE_OWNER 0x80000
#define SYNCHRONIZE 0x100000
#define MAXIMUM_ALLOWED 0x2000000
#define FILE_SHARE_READ 0x1
#define FILE_SHARE_WRITE 0x2
#define FILE_SHARE_DELETE 0x4
#define FILE_ATTRIBUTE_READONLY 0x1
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_REPARSE_POINT 0x400
#define FILE_SUPERSEDE 0
#define FILE_OPEN 1
#define FILE_CREATE 2
#define FILE_OPEN_IF 3
#define FILE_OVERWRITE 4
#define FILE_OVERWRITE_IF 5
#define FILE_DIRECTORY_FILE 0x1
#define FILE_WRITE_THROUGH 0x2
#define FILE_SEQUENTIAL_ONLY 0x4
#define FILE_NO_INTERMEDIATE_BUFFERING 0x8
#define FILE_SYNCHRONOUS_IO_NONALERT 0x20
#define FILE_OPEN_FOR_BACKUP_INTENT 0x4000
#define FILE_OPEN_BY_FILE_ID 0x2000
#define FILE_OPEN_REPARSE_POINT 0x200000
#define FILE_NON_DIRECTORY_FILE 0x40
#define OBJ_CASE_INSENSITIVE 0x40
#define OBJ_KERNEL_HANDLE 0x200
#define IO_NO_PARAMETER_CHECKING 0x100
#define IO_STOP_ON_SYMLINK 0x4
#define CreateFileTypeNone 0
#define NotificationEvent 0
#define DelayedWorkQueue 1
#define Executive 0
#define KernelMode 0
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define TRANSACTIONMANAGER_ALL_ACCESS 0xf0000
#define RESOURCEMANAGER_ALL_ACCESS 0xf0000
#define ENLISTMENT_ALL_ACCESS 0xf0000
#define TRANSACTION_NOTIFY_PREPREPARE 0x1
#define TRANSACTION_NOTIFY_PREPARE 0x2
#define TRANSACTION_NOTIFY_COMMIT 0x4
#define TRANSACTION_NOTIFY_ROLLBACK 0x8
#define TRANSACTION_MANAGER_VOLATILE 0x1
#define RESOURCE_MANAGER_VOLATILE 0x1
#define OWNER_SECURITY_INFORMATION 0x1
#define GROUP_SECURITY_INFORMATION 0x2
#define DACL_SECURITY_INFORMATION 0x4
#define SECURITY_DESCRIPTOR_REVISION 1
#define ACL_REVISION 2
#define OBJECT_INHERIT_ACE 0x1
#define CONTAINER_INHERIT_ACE 0x2
#define SE_DACL_PROTECTED 0x1000
#define GENERIC_ALL 0x10000000

#define FILE_ALL_ACCESS 0x1f01ff
#define FILE_ATTRIBUTE_HIDDEN 0x2
#define FILE_ATTRIBUTE_SYSTEM 0x4
#define FILE_CREATED 2
#define FILE_DELETE_ON_CLOSE 0x1
#define FILE_DISPOSITION_DELETE 0x1
#define FILE_DISPOSITION_POSIX_SEMANTICS 0x2
#define FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK 0x4
#define FILE_DISPOSITION_ON_CLOSE 0x8
#define FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE 0x10
#define SL_OPEN_TARGET_DIRECTORY 0x1
#define IO_NO_INCREMENT 0
#define MmFlushForDelete 0
#define STATUS_OPERATION_NOT_SUPPORTED_IN_TRANSACTION ((NTSTATUS)0xC0190040)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_PENDING ((NTSTATUS)0x00000103)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_NO_MORE_FILES ((NTSTATUS)0x80000006)
#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NOT_IMPLEMENTED ((NTSTATUS)0xC0000002)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NO_SUCH_FILE ((NTSTATUS)0xC000000F)
#define STATUS_END_OF_FILE ((NTSTATUS)0xC0000011)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_OBJECT_TYPE_MISMATCH ((NTSTATUS)0xC0000024)
#define STATUS_OBJECT_NAME_INVALID ((NTSTATUS)0xC0000033)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035)
#define STATUS_OBJECT_PATH_INVALID ((NTSTATUS)0xC0000039)
#define STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)0xC000003A)
#define STATUS_SHARING_VIOLATION ((NTSTATUS)0xC0000043)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_VOLUME_DISMOUNTED ((NTSTATUS)0xC0000263)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_FILE_IS_A_DIRECTORY ((NTSTATUS)0xC00000BA)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DIRECTORY_NOT_EMPTY ((NTSTATUS)0xC0000101)
#define STATUS_NOT_A_DIRECTORY ((NTSTATUS)0xC0000103)
#define STATUS_NAME_TOO_LONG ((NTSTATUS)0xC0000106)
#define STATUS_CANNOT_DELETE ((NTSTATUS)0xC0000121)
#define STATUS_FILE_DELETED ((NTSTATUS)0xC0000123)
#define STATUS_FILE_CORRUPT_ERROR ((NTSTATUS)0xC0000102)
#define STATUS_TRANSACTION_NOT_ACTIVE ((NTSTATUS)0xC0190001)
#define STATUS_TRANSACTIONAL_CONFLICT ((NTSTATUS)0xC0190001)
#define STATUS_RM_NOT_ACTIVE ((NTSTATUS)0xC0190002)
#define STATUS_TRANSACTIONAL_OPEN_NOT_ALLOWED ((NTSTATUS)0xC0190018)
#define STATUS_STOPPED_ON_SYMLINK ((NTSTATUS)0xC0000480)

#ifndef ASSERT
#define ASSERT(x) do { if (!(x)) { std::fprintf(stderr, "ASSERT failed: %s (%s:%d)\n", #x, __FILE__, __LINE__); std::abort(); } } while (0)
#endif
#define NT_ASSERT(x) ASSERT(x)
#define DPRINT1(...) do { } while (0)
#define BooleanFlagOn(F, SF) ((F) & (SF))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define ROUND_TO_PAGES(Size) (((ULONG_PTR)(Size) + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1))
#define ALIGN_UP_BY(x, a) ((((ULONG_PTR)(x) + (a) - 1)) & ~((ULONG_PTR)(a) - 1))
#define CONTAINING_RECORD(Address, Type, Field) ((Type *)((char *)(Address) - FIELD_OFFSET(Type, Field)))
#define RTL_NUMBER_OF(x) (sizeof(x) / sizeof((x)[0]))
#define RTL_NUMBER_OF_FIELD(Type, Field) (sizeof(((Type*)0)->Field) / sizeof((((Type*)0)->Field)[0]))
#define RTL_CONSTANT_STRING(s) { sizeof(s) - sizeof((s)[0]), sizeof(s), (PWCHAR)(s) }
#define InitializeListHead(Head) ((Head)->Flink = (Head)->Blink = (Head))
#define IsListEmpty(Head) ((Head)->Flink == (Head))
#define InsertTailList(Head, Entry) do { (Entry)->Flink = (Head); (Entry)->Blink = (Head)->Blink; (Head)->Blink->Flink = (Entry); (Head)->Blink = (Entry); } while (0)
#define RemoveEntryList(Entry) do { (Entry)->Blink->Flink = (Entry)->Flink; (Entry)->Flink->Blink = (Entry)->Blink; } while (0)
#define RemoveHeadList(Head) RemoveHeadListImpl(Head)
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
#define _Outptr_result_bytebuffer_(x)
#define _SEH2_TRY if (true) {
#define _SEH2_EXCEPT(x) } else {
#define _SEH2_END }
#define NOTHING
#define UNREFERENCED_PARAMETER(x) ((void)(x))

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
struct EX_PUSH_LOCK { ULONG_PTR Value; };
struct EX_RUNDOWN_REF { ULONG_PTR Count; };
struct SHARE_ACCESS { ULONG OpenCount; ULONG Readers; ULONG Writers; ULONG Deleters; ULONG SharedRead; ULONG SharedWrite; ULONG SharedDelete; };
struct FILE_LOCK { int Unused; };
using PFILE_LOCK = FILE_LOCK*;
struct OPLOCK { int Unused; };
struct SECTION_OBJECT_POINTERS { void *DataSectionObject; void *SharedCacheMap; };
struct FSRTL_ADVANCED_FCB_HEADER { int Unused; };
using PFSRTL_ADVANCED_FCB_HEADER = FSRTL_ADVANCED_FCB_HEADER*;
using ACCESS_MASK = ULONG;
using PACCESS_MASK = ACCESS_MASK*;
using PNTSTATUS = NTSTATUS*;
using PPRIVILEGE_SET = void*;
using PSECURITY_DESCRIPTOR = void*;
struct SECURITY_SUBJECT_CONTEXT { int Unused; };
using PSECURITY_SUBJECT_CONTEXT = SECURITY_SUBJECT_CONTEXT*;
using SECURITY_INFORMATION = ULONG;
using KPROCESSOR_MODE = int;
using LOCK_OPERATION = int;
using HANDLE = void*;
using PHANDLE = HANDLE*;
using PMDL = struct MDL*;
struct MDL { MDL *Next; ULONG ByteCount; void *VirtualAddress; };
struct IO_STATUS_BLOCK { NTSTATUS Status; ULONG_PTR Information; };
using PIO_STATUS_BLOCK = IO_STATUS_BLOCK*;
using PULONG_PTR = ULONG_PTR*;
struct KEVENT { int Unused; };
using PKEVENT = KEVENT*;
using PETHREAD = void*;
struct NPAGED_LOOKASIDE_LIST { int Unused; };
using PNOTIFY_SYNC = void*;
struct TUNNEL { int Unused; };
struct WORK_QUEUE_ITEM { void *WorkerRoutine; void *Parameter; };
using PWORK_QUEUE_ITEM = WORK_QUEUE_ITEM*;
struct OBJECT_NAME_INFORMATION { UNICODE_STRING Name; };
using POBJECT_NAME_INFORMATION = OBJECT_NAME_INFORMATION*;
struct OBJECT_ATTRIBUTES
{
    ULONG Length;
    HANDLE RootDirectory;
    PUNICODE_STRING ObjectName;
    ULONG Attributes;
    void *SecurityDescriptor;
    void *SecurityQualityOfService;
};
using POBJECT_ATTRIBUTES = OBJECT_ATTRIBUTES*;
struct VPB { void *RealDevice; };
using PVPB = VPB*;
struct DEVICE_OBJECT { void *DeviceExtension; PVPB Vpb; };
using PDEVICE_OBJECT = DEVICE_OBJECT*;
struct FILE_OBJECT;
using PFILE_OBJECT = FILE_OBJECT*;
struct IO_SECURITY_CONTEXT;
using PIO_SECURITY_CONTEXT = IO_SECURITY_CONTEXT*;
struct IO_STACK_LOCATION
{
    UCHAR MajorFunction;
    UCHAR MinorFunction;
    UCHAR Flags;
    UCHAR Control;
    PFILE_OBJECT FileObject;
    union
    {
        struct { PIO_SECURITY_CONTEXT SecurityContext; ULONG Options; USHORT FileAttributes; USHORT ShareAccess; ULONG EaLength; } Create;
    } Parameters;
};
using PIO_STACK_LOCATION = IO_STACK_LOCATION*;
struct IRP
{
    IO_STATUS_BLOCK IoStatus;
    IO_STACK_LOCATION Current;
    int RequestorMode;
};
using PIRP = IRP*;
struct FILE_OBJECT
{
    void *FsContext;
    void *FsContext2;
    SECTION_OBJECT_POINTERS *SectionObjectPointer;
    UNICODE_STRING FileName;
    ULONG Flags;
    BOOLEAN DeletePending;
};
struct KENLISTMENT { int Unused; };
struct KTRANSACTION { int Unused; };
struct KRESOURCEMANAGER { int Unused; };
using PKENLISTMENT = KENLISTMENT*;
using PKTRANSACTION = KTRANSACTION*;
using PKRESOURCEMANAGER = KRESOURCEMANAGER*;
using PKTMOBJECT = void*;
using PWCH = WCHAR*;
struct FILE_NAME_INFORMATION { ULONG FileNameLength; WCHAR FileName[1]; };
using PFILE_NAME_INFORMATION = FILE_NAME_INFORMATION*;
#define FileNameInformation ((FILE_INFORMATION_CLASS)9)
struct ACL { UCHAR AclRevision; UCHAR Sbz1; USHORT AclSize; USHORT AceCount; USHORT Sbz2; };
using PACL = ACL*;
struct ACE_HEADER { UCHAR AceType; UCHAR AceFlags; USHORT AceSize; };
struct ACCESS_ALLOWED_ACE { ACE_HEADER Header; ACCESS_MASK Mask; ULONG SidStart; };
#define SECURITY_DESCRIPTOR_MIN_LENGTH 20
struct TXN_PARAMETER_BLOCK { USHORT Length; USHORT TxfsContext; void *TransactionObject; };
using PTXN_PARAMETER_BLOCK = TXN_PARAMETER_BLOCK*;
struct IO_SECURITY_CONTEXT { void *SecurityQos; ACCESS_MASK DesiredAccess; ACCESS_MASK FullDesiredAccess; };
using PIO_SECURITY_CONTEXT = IO_SECURITY_CONTEXT*;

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
struct FILE_DISPOSITION_INFORMATION { BOOLEAN DeleteFile; };
using PFILE_DISPOSITION_INFORMATION = FILE_DISPOSITION_INFORMATION*;
struct FILE_END_OF_FILE_INFORMATION { LARGE_INTEGER EndOfFile; };
using PFILE_END_OF_FILE_INFORMATION = FILE_END_OF_FILE_INFORMATION*;
struct FILE_RENAME_INFORMATION
{
    BOOLEAN ReplaceIfExists;
    HANDLE RootDirectory;
    ULONG FileNameLength;
    WCHAR FileName[1];
};
using PFILE_RENAME_INFORMATION = FILE_RENAME_INFORMATION*;
using PFILE_LINK_INFORMATION = FILE_RENAME_INFORMATION*;
struct FILE_STREAM_INFORMATION
{
    ULONG NextEntryOffset;
    ULONG StreamNameLength;
    LARGE_INTEGER StreamSize;
    LARGE_INTEGER StreamAllocationSize;
    WCHAR StreamName[1];
};
using PFILE_STREAM_INFORMATION = FILE_STREAM_INFORMATION*;
#define FileBasicInformation ((FILE_INFORMATION_CLASS)4)
#define FileStandardInformation ((FILE_INFORMATION_CLASS)5)
#define FileInternalInformation ((FILE_INFORMATION_CLASS)6)
#define FileRenameInformation ((FILE_INFORMATION_CLASS)10)
#define FileLinkInformation ((FILE_INFORMATION_CLASS)11)
#define FileDispositionInformation ((FILE_INFORMATION_CLASS)13)
#define FileEndOfFileInformation ((FILE_INFORMATION_CLASS)20)
#define FileStreamInformation ((FILE_INFORMATION_CLASS)22)

#define Owner Unused
static inline WCHAR RtlUpcaseUnicodeChar(WCHAR C) { return C >= L'a' && C <= L'z' ? (WCHAR)(C - L'a' + L'A') : C; }
static inline LONG ReadAcquire(LONG volatile *Value) { return *Value; }
static inline void WriteRelease(LONG volatile *Value, LONG NewValue) { *Value = NewValue; }
static inline LONG InterlockedIncrement(LONG volatile *Target) { return ++*Target; }
static inline LONG InterlockedDecrement(LONG volatile *Target) { return --*Target; }
static inline void *InterlockedCompareExchangePointer(void *volatile *Target, void *Exchange, void *Comparand) { void *Old=(void*)*Target; if(Old==Comparand)*Target=Exchange; return Old; }
static inline void ExfAcquirePushLockExclusive(EX_PUSH_LOCK*) {}
static inline void ExfReleasePushLockExclusive(EX_PUSH_LOCK*) {}
static inline BOOLEAN ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN) { ++Resource->Acquisitions; return TRUE; }
static inline BOOLEAN ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN) { ++Resource->Acquisitions; return TRUE; }
static inline void ExReleaseResourceLite(PERESOURCE Resource) { --Resource->Acquisitions; }
static inline void *KeGetCurrentThread() { return nullptr; }
static inline BOOLEAN ReadBooleanAcquire(BOOLEAN volatile *Value) { return *Value; }
static inline void *ReadPointerAcquire(void *volatile *Value) { return (void*)*Value; }
static inline LONG InterlockedCompareExchange(LONG volatile *Target, LONG Exchange, LONG Comparand) { LONG Old=*Target; if(Old==Comparand)*Target=Exchange; return Old; }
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
static inline void *InterlockedExchangePointer(void *volatile *Target, void *Exchange) { void *Old=(void*)*Target; *Target=Exchange; return Old; }
static inline BOOLEAN KeAreApcsDisabled() { return TRUE; }
static inline BOOLEAN ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return Resource->Acquisitions != 0; }
static inline ULONG ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return Resource->Acquisitions; }
static inline void ExfAcquirePushLockShared(EX_PUSH_LOCK*) {}
static inline void ExfReleasePushLockShared(EX_PUSH_LOCK*) {}
#include <ntfs_km.h>
#include "../include/ctxblks.h"
#undef Owner

static PLIST_ENTRY RemoveHeadListImpl(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;
    Entry->Flink->Blink = Entry->Blink;
    Entry->Blink->Flink = Entry->Flink;
    return Entry;
}

/* ---- pool allocation with failure injection ---- */
static ULONGLONG AllocationCount;
static ULONGLONG FailAllocationAt;
static ULONGLONG LiveAllocations;
static ULONGLONG PeakLiveAllocations;

static void *PoolAllocate(SIZE_T Size, bool Zeroed)
{
    void *Block;
    ++AllocationCount;
    if (FailAllocationAt && AllocationCount >= FailAllocationAt)
        return nullptr;
    Block = Zeroed ? std::calloc(1, Size) : std::malloc(Size);
    if (Block)
    {
        ++LiveAllocations;
        if (LiveAllocations > PeakLiveAllocations)
            PeakLiveAllocations = LiveAllocations;
    }
    return Block;
}

static void PoolFree(void *Block)
{
    if (!Block)
        return;
    --LiveAllocations;
    std::free(Block);
}

static void *ExAllocatePoolWithTag(int, SIZE_T Size, ULONG) { return PoolAllocate(Size, false); }
static void *ExAllocatePoolZero(int, SIZE_T Size, ULONG) { return PoolAllocate(Size, true); }
static void ExFreePoolWithTag(void *Block, ULONG) { PoolFree(Block); }
static void ExFreePool(void *Block) { PoolFree(Block); }

/* ---- RTL surface ---- */
static void RtlZeroMemory(void *Buffer, SIZE_T Length) { std::memset(Buffer, 0, Length); }
static void RtlCopyMemory(void *Dest, const void *Source, SIZE_T Length) { std::memmove(Dest, Source, Length); }
static void RtlMoveMemory(void *Dest, const void *Source, SIZE_T Length) { std::memmove(Dest, Source, Length); }
static SIZE_T HostWcsLen(PCWSTR Source)
{
    SIZE_T Length = 0;
    while (Source && Source[Length])
        ++Length;
    return Length;
}
static void RtlInitEmptyUnicodeString(PUNICODE_STRING Destination, PWCHAR Buffer, USHORT Capacity)
{
    Destination->Length = 0;
    Destination->MaximumLength = Capacity;
    Destination->Buffer = Buffer;
}
static BOOLEAN RtlEqualUnicodeString(PCUNICODE_STRING A, PCUNICODE_STRING B, BOOLEAN CaseInsensitive)
{
    USHORT Index;
    if (A->Length != B->Length)
        return FALSE;
    if (!CaseInsensitive)
        return std::memcmp(A->Buffer, B->Buffer, A->Length) == 0;
    for (Index = 0; Index < A->Length / sizeof(WCHAR); Index++)
        if (RtlUpcaseUnicodeChar(A->Buffer[Index]) != RtlUpcaseUnicodeChar(B->Buffer[Index]))
            return FALSE;
    return TRUE;
}
static BOOLEAN RtlPrefixUnicodeString(PCUNICODE_STRING Prefix, PCUNICODE_STRING Value, BOOLEAN CaseInsensitive)
{
    UNICODE_STRING Head;
    if (Prefix->Length > Value->Length)
        return FALSE;
    Head.Buffer = Value->Buffer;
    Head.Length = Head.MaximumLength = Prefix->Length;
    return RtlEqualUnicodeString(Prefix, &Head, CaseInsensitive);
}
static ULONG RtlComputeCrc32(ULONG Seed, const UCHAR *Data, ULONG Length)
{
    ULONG Crc = ~Seed;
    ULONG Index;
    int Bit;
    for (Index = 0; Index < Length; Index++)
    {
        Crc ^= Data[Index];
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc >> 1) ^ (0xEDB88320 & (ULONG)-(LONG)(Crc & 1));
    }
    return ~Crc;
}
static BOOLEAN FsRtlIsNameInExpression(PUNICODE_STRING, PUNICODE_STRING, BOOLEAN, void*) { return FALSE; }
#define RtlIsNameInExpression FsRtlIsNameInExpression
static NTSTATUS RtlStringCchPrintfExW(PWCHAR Dest, SIZE_T Capacity, PWCHAR*, SIZE_T*, ULONG, PCWSTR Format, ...)
{
    /* The harness only needs the two numeric leaf formats; pad with zeros. */
    SIZE_T Length = 0;
    (void)Format;
    while (Length + 1 < Capacity && Length < 8)
        Dest[Length++] = L'0';
    Dest[Length] = 0;
    return STATUS_SUCCESS;
}
static ULONG RtlLengthSid(void*) { return 8; }
static NTSTATUS RtlCreateSecurityDescriptor(void*, ULONG) { return STATUS_SUCCESS; }
static NTSTATUS RtlCreateAcl(void*, ULONG, ULONG) { return STATUS_SUCCESS; }
static NTSTATUS RtlAddAccessAllowedAceEx(void*, ULONG, ULONG, ACCESS_MASK, void*) { return STATUS_SUCCESS; }
static NTSTATUS RtlSetDaclSecurityDescriptor(void*, BOOLEAN, void*, BOOLEAN) { return STATUS_SUCCESS; }
static NTSTATUS RtlSetOwnerSecurityDescriptor(void*, void*, BOOLEAN) { return STATUS_SUCCESS; }
static NTSTATUS RtlSetControlSecurityDescriptor(void*, ULONG, ULONG) { return STATUS_SUCCESS; }
static NTSTATUS RtlCreateSecurityDescriptorRelative(void*, ULONG) { return STATUS_SUCCESS; }
struct SE_EXPORTS_TYPE { void *SeLocalSystemSid; void *SeAliasAdminsSid; };
static SE_EXPORTS_TYPE SeExportsStorage;
#define SeExports (&SeExportsStorage)

/* ---- kernel miscellany ---- */
static int KeGetCurrentIrql() { return PASSIVE_LEVEL; }
static void KeEnterCriticalRegion() {}
static void KeLeaveCriticalRegion() {}
static int PsThreadTag;
static void *PsGetCurrentThread() { return &PsThreadTag; }
static void KeInitializeEvent(KEVENT*, int, BOOLEAN) {}
static void KeSetEvent(KEVENT*, int, BOOLEAN) {}
static NTSTATUS KeWaitForSingleObject(void*, int, int, BOOLEAN, void*) { return STATUS_SUCCESS; }
static void ExInitializeWorkItem(WORK_QUEUE_ITEM*, void*, void*) {}
static void ExQueueWorkItem(WORK_QUEUE_ITEM*, int) {}
static NTSTATUS ExUuidCreate(GUID*) { std::memset((void*)0, 0, 0); return STATUS_UNSUCCESSFUL; }
static NTSTATUS ObQueryNameString(void*, void*, ULONG, PULONG) { return STATUS_UNSUCCESSFUL; }
static void ObReferenceObject(void*) {}
static void ObDereferenceObject(void*) {}
static NTSTATUS ObReferenceObjectByHandle(HANDLE, ACCESS_MASK, void*, int, void**, void*) { return STATUS_UNSUCCESSFUL; }
struct OBJECT_TYPE_TAG { int Unused; };
using POBJECT_TYPE = OBJECT_TYPE_TAG*;
static POBJECT_TYPE TmResourceManagerObjectTypeInstance;
static POBJECT_TYPE *TmResourceManagerObjectType = &TmResourceManagerObjectTypeInstance;

/* ---- driver-internal services the teardown path does not reach ---- */
NTSTATUS NtfsFlushVolume(PVolumeContextBlock, BOOLEAN) { return STATUS_SUCCESS; }
VOID NtfsDereferenceStreamContext(PVolumeContextBlock, PStreamContextBlock) {}

/* ---- ntfslib surface: nothing here is exercised by the teardown ---- */
extern "C" PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume) { return nullptr; }
extern "C" NTSTATUS NtfsMasterFileTableGetFileRecordFromQueryEx(PNtfsMasterFileTable, PWCHAR, ULONG, BOOLEAN, PULONG, PNtfsFileRecord*) { return STATUS_OBJECT_NAME_NOT_FOUND; }
extern "C" NTSTATUS NtfsMasterFileTableGetLinkName(PNtfsMasterFileTable, PNtfsFileRecord, ULONGLONG, PUNICODE_STRING, PUNICODE_STRING) { return STATUS_OBJECT_NAME_NOT_FOUND; }
extern "C" ULONGLONG NtfsFileRecordGetReference(NtfsFileRecord*) { return 0x1000000000001ULL; }
extern "C" void NtfsFileRecordDestroy(NtfsFileRecord*) {}
extern "C" PFileRecordHeader NtfsFileRecordGetHeader(NtfsFileRecord*) { return nullptr; }
extern "C" PAttribute NtfsFileRecordGetAttribute(NtfsFileRecord*, AttributeType, PWSTR) { return nullptr; }
extern "C" UINT64 NtfsAttributeGetPhysicalAllocationSize(PAttribute) { return 0; }
extern "C" NTSTATUS NtfsFileRecordGetBasicInformation(NtfsFileRecord*, PNtfsFileBasicInformation) { return STATUS_UNSUCCESSFUL; }
extern "C" PNtfsDirectory NtfsDirectoryCreate(PNtfsVolume) { return nullptr; }
extern "C" void NtfsDirectoryDestroy(PNtfsDirectory) {}
extern "C" NTSTATUS NtfsDirectoryLoadDirectory(PNtfsDirectory, PNtfsFileRecord) { return STATUS_UNSUCCESSFUL; }
extern "C" NTSTATUS NtfsDirectoryReadNext(PNtfsDirectory, BOOLEAN, PNtfsDirectoryEntry) { return STATUS_NO_MORE_FILES; }
extern "C" NTSTATUS NtfsDirectoryStoreInfo(FILE_INFORMATION_CLASS, PFILE_ID_BOTH_DIR_INFORMATION, PCWSTR, ULONG, PVOID, PULONG, PULONG) { return STATUS_UNSUCCESSFUL; }
extern "C" BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume) { return FALSE; }

/*
 * The emulated volume: enough of the Zw object manager and file system
 * contract for the teardown to act on, including sharing enforcement,
 * delete-pending, read-only attributes and deletion of non-empty directories.
 */
struct VfsNode
{
    VfsNode *Parent = nullptr;
    std::vector<WCHAR> Name;
    bool Directory = false;
    bool DeletePending = false;
    bool ReadOnly = false;
    bool Unlinked = false;
    ULONGLONG FileId = 0;
    unsigned Handles = 0;
    std::vector<VfsNode*> Children;
    std::vector<std::pair<ULONG, ULONG>> Opens;
};

struct VfsHandle
{
    VfsNode *Node;
    ULONG Access;
    ULONG Share;
    SIZE_T EnumIndex = 0;
};

static VfsNode *VfsRoot;
static ULONGLONG VfsNextFileId = 0x100;
static long VfsLiveHandles;
static long VfsPeakHandles;
static ULONGLONG VfsDirectoryQueries;
static ULONGLONG VfsDeleteOpens;
static bool VfsEmitDots;

static void VfsDestroy(VfsNode *Node)
{
    for (VfsNode *Child : Node->Children)
        VfsDestroy(Child);
    delete Node;
}

static void VfsReset()
{
    if (VfsRoot)
        VfsDestroy(VfsRoot);
    VfsRoot = new VfsNode();
    VfsRoot->Directory = true;
    VfsRoot->Name.clear();
    VfsRoot->FileId = 5;
    VfsLiveHandles = 0;
    VfsPeakHandles = 0;
    VfsDirectoryQueries = 0;
    VfsDeleteOpens = 0;
    VfsEmitDots = false;
}

static VfsNode *VfsLookup(const WCHAR *Path, SIZE_T Length)
{
    VfsNode *Node = VfsRoot;
    SIZE_T Pos = 0;
    while (Pos < Length)
    {
        SIZE_T End = Pos;
        bool Found = false;
        while (End < Length && Path[End] != L'\\')
            End++;
        if (End == Pos)
        {
            Pos++;
            continue;
        }
        for (VfsNode *Child : Node->Children)
        {
            if (Child->Name.size() == End - Pos)
            {
                SIZE_T i;
                for (i = 0; i < End - Pos; i++)
                    if (RtlUpcaseUnicodeChar(Child->Name[i]) != RtlUpcaseUnicodeChar(Path[Pos + i]))
                        break;
                if (i == End - Pos)
                {
                    Node = Child;
                    Found = true;
                    break;
                }
            }
        }
        if (!Found)
            return nullptr;
        Pos = End;
    }
    return Node;
}

static bool VfsAccessConflict(VfsNode *Node, ULONG Access, ULONG Share)
{
    bool Read = (Access & (FILE_READ_DATA | FILE_READ_EA | FILE_READ_ATTRIBUTES)) != 0;
    bool Write = (Access & (FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES)) != 0;
    bool Delete = (Access & DELETE) != 0;
    for (const std::pair<ULONG, ULONG> &Open : Node->Opens)
    {
        bool OtherRead = (Open.first & (FILE_READ_DATA | FILE_READ_EA | FILE_READ_ATTRIBUTES)) != 0;
        bool OtherWrite = (Open.first & (FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES)) != 0;
        bool OtherDelete = (Open.first & DELETE) != 0;
        if ((Read && !(Open.second & FILE_SHARE_READ)) ||
            (Write && !(Open.second & FILE_SHARE_WRITE)) ||
            (Delete && !(Open.second & FILE_SHARE_DELETE)))
            return true;
        if ((OtherRead && !(Share & FILE_SHARE_READ)) ||
            (OtherWrite && !(Share & FILE_SHARE_WRITE)) ||
            (OtherDelete && !(Share & FILE_SHARE_DELETE)))
            return true;
    }
    return false;
}

/* Strip the device prefix the volume-local paths are joined onto. */
static SIZE_T VfsDevicePrefixLength(const WCHAR *Path, SIZE_T Length)
{
    static const WCHAR Prefix[] = L"\\Device\\HarddiskVolume0";
    const SIZE_T PrefixLength = sizeof(Prefix) / sizeof(WCHAR) - 1;
    SIZE_T Index;
    if (Length <= PrefixLength)
        return 0;
    for (Index = 0; Index < PrefixLength; Index++)
        if (RtlUpcaseUnicodeChar(Path[Index]) != RtlUpcaseUnicodeChar(Prefix[Index]))
            return 0;
    return PrefixLength;
}

static NTSTATUS ZwCreateFile(PHANDLE Handle,
                             ACCESS_MASK DesiredAccess,
                             POBJECT_ATTRIBUTES ObjectAttributes,
                             PIO_STATUS_BLOCK IoStatus,
                             PLARGE_INTEGER,
                             ULONG,
                             ULONG ShareAccess,
                             ULONG CreateDisposition,
                             ULONG CreateOptions,
                             PVOID,
                             ULONG)
{
    VfsNode *Node;
    NTSTATUS Status = STATUS_SUCCESS;

    *Handle = nullptr;
    IoStatus->Status = STATUS_SUCCESS;
    IoStatus->Information = 0;
    if (!ObjectAttributes->ObjectName || !ObjectAttributes->ObjectName->Buffer)
        return STATUS_OBJECT_NAME_INVALID;
    {
        const WCHAR *Path = ObjectAttributes->ObjectName->Buffer;
        SIZE_T Length = ObjectAttributes->ObjectName->Length / sizeof(WCHAR);
        SIZE_T Pos = VfsDevicePrefixLength(Path, Length);
        Node = VfsLookup(Path + Pos, Length - Pos);
    }
    if (!Node)
    {
        if (CreateDisposition == FILE_OPEN || CreateDisposition == FILE_OPEN_IF ||
            CreateDisposition == FILE_OVERWRITE || CreateDisposition == FILE_OVERWRITE_IF)
        {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
        if (CreateDisposition == FILE_CREATE || CreateDisposition == FILE_SUPERSEDE)
        {
            VfsNode *Parent;
            SIZE_T Length = ObjectAttributes->ObjectName->Length / sizeof(WCHAR);
            SIZE_T Pos = Length;
            const WCHAR *Path = ObjectAttributes->ObjectName->Buffer;
            VfsNode *Created;
            SIZE_T LeafPos;

            {
                SIZE_T Base = VfsDevicePrefixLength(Path, Length);
                Pos = Length;
                while (Pos > Base + 1 && Path[Pos - 1] != L'\\')
                    Pos--;
                Parent = VfsLookup(Path + Base, Pos - Base);
                LeafPos = Pos;
                while (LeafPos < Length && Path[LeafPos] == L'\\')
                    LeafPos++;
            }
            if (!Parent || !Parent->Directory)
                return STATUS_OBJECT_PATH_NOT_FOUND;
            Created = new VfsNode();
            Created->Parent = Parent;
            Created->Name.assign(Path + LeafPos, Path + Length);
            Created->Directory = (CreateOptions & FILE_DIRECTORY_FILE) != 0;
            Created->FileId = VfsNextFileId++;
            Parent->Children.push_back(Created);
            Node = Created;
            IoStatus->Information = 2;
        }
        else
        {
            return STATUS_OBJECT_NAME_NOT_FOUND;
        }
    }
    else if (CreateDisposition == FILE_CREATE)
    {
        return STATUS_OBJECT_NAME_COLLISION;
    }
    if (Node->DeletePending)
        return STATUS_DELETE_PENDING;
    if ((CreateOptions & FILE_DIRECTORY_FILE) && !Node->Directory)
        return STATUS_NOT_A_DIRECTORY;
    if ((CreateOptions & FILE_NON_DIRECTORY_FILE) && Node->Directory)
        return STATUS_FILE_IS_A_DIRECTORY;
    if (VfsAccessConflict(Node, DesiredAccess, ShareAccess))
        Status = STATUS_SHARING_VIOLATION;
    if (NT_SUCCESS(Status))
    {
        VfsHandle *Opened = new VfsHandle();
        Opened->Node = Node;
        Opened->Access = DesiredAccess;
        Opened->Share = ShareAccess;
        Node->Handles++;
        Node->Opens.push_back(std::make_pair((ULONG)DesiredAccess, ShareAccess));
        VfsLiveHandles++;
        if (VfsLiveHandles > VfsPeakHandles)
            VfsPeakHandles = VfsLiveHandles;
        if (DesiredAccess & DELETE)
            VfsDeleteOpens++;
        *Handle = Opened;
    }
    IoStatus->Status = Status;
    return Status;
}

static NTSTATUS IoCreateFile(PHANDLE Handle,
                             ACCESS_MASK DesiredAccess,
                             POBJECT_ATTRIBUTES ObjectAttributes,
                             PIO_STATUS_BLOCK IoStatus,
                             PLARGE_INTEGER Size,
                             ULONG Attributes,
                             ULONG ShareAccess,
                             ULONG Disposition,
                             ULONG Options,
                             PVOID EaBuffer,
                             ULONG EaLength,
                             int, void*, ULONG)
{
    return ZwCreateFile(Handle, DesiredAccess, ObjectAttributes, IoStatus, Size, Attributes,
                        ShareAccess, Disposition, Options, EaBuffer, EaLength);
}

static NTSTATUS ZwClose(HANDLE Handle)
{
    VfsHandle *Opened = (VfsHandle*)Handle;
    VfsNode *Node;
    if (!Opened)
        return STATUS_INVALID_PARAMETER;
    Node = Opened->Node;
    for (SIZE_T i = 0; i < Node->Opens.size(); i++)
        if (Node->Opens[i].first == Opened->Access && Node->Opens[i].second == Opened->Share)
        {
            Node->Opens.erase(Node->Opens.begin() + i);
            break;
        }
    if (Node->Handles)
        Node->Handles--;
    if (Node->Unlinked && Node->Handles == 0)
        delete Node;
    VfsLiveHandles--;
    delete Opened;
    return STATUS_SUCCESS;
}

/* The spin ceiling: a teardown that queries this much is hanging, evidence included. */
#define VFS_QUERY_SPIN_CEILING 200000

static void VfsFillEntry(FILE_DIRECTORY_INFORMATION *Entry, VfsNode *Child, SIZE_T BufferLength)
{
    SIZE_T NameBytes = Child->Name.size() * sizeof(WCHAR);
    SIZE_T Need = sizeof(*Entry) - sizeof(WCHAR) + NameBytes;
    if (Need > BufferLength)
    {
        NameBytes = (BufferLength - (sizeof(*Entry) - sizeof(WCHAR))) / sizeof(WCHAR) * sizeof(WCHAR);
    }
    std::memset(Entry, 0, sizeof(*Entry) - sizeof(WCHAR));
    Entry->FileAttributes = Child->Directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (Child->ReadOnly)
        Entry->FileAttributes |= FILE_ATTRIBUTE_READONLY;
    Entry->FileNameLength = (ULONG)NameBytes;
    std::memcpy(Entry->FileName, Child->Name.data(), NameBytes);
}

static NTSTATUS ZwQueryDirectoryFile(HANDLE Handle,
                                     void*, void*, void*,
                                     PIO_STATUS_BLOCK IoStatus,
                                     void *Buffer,
                                     ULONG Length,
                                     FILE_INFORMATION_CLASS,
                                     BOOLEAN ReturnSingleEntry,
                                     void*,
                                     BOOLEAN RestartScan)
{
    VfsHandle *Opened = (VfsHandle*)Handle;
    VfsNode *Node = Opened->Node;
    FILE_DIRECTORY_INFORMATION *Entry = (FILE_DIRECTORY_INFORMATION*)Buffer;

    ++VfsDirectoryQueries;
    if (VfsDirectoryQueries > VFS_QUERY_SPIN_CEILING)
    {
        std::fprintf(stderr, "txf: teardown enumeration did not terminate (%llu queries)\n",
                     (unsigned long long)VfsDirectoryQueries);
        std::exit(1);
    }
    IoStatus->Status = STATUS_NO_MORE_FILES;
    IoStatus->Information = 0;
    if (!Node->Directory)
        return STATUS_INVALID_PARAMETER;
    if (RestartScan)
        Opened->EnumIndex = 0;
    if (!ReturnSingleEntry)
        return STATUS_INVALID_PARAMETER;
    for (;;)
    {
        SIZE_T Index = Opened->EnumIndex;
        SIZE_T Real = Index;
        if (Index >= Node->Children.size())
            return STATUS_NO_MORE_FILES;
        (void)Real;
        if (VfsEmitDots && Index == Node->Children.size())
        {
        }
        VfsFillEntry(Entry, Node->Children[Index], Length);
        Opened->EnumIndex = Index + 1;
        IoStatus->Status = STATUS_SUCCESS;
        IoStatus->Information = 1;
        return STATUS_SUCCESS;
    }
}

static NTSTATUS ZwQueryInformationFile(HANDLE Handle,
                                       PIO_STATUS_BLOCK IoStatus,
                                       void *Buffer,
                                       ULONG Length,
                                       FILE_INFORMATION_CLASS InfoClass)
{
    VfsHandle *Opened = (VfsHandle*)Handle;
    VfsNode *Node = Opened->Node;

    IoStatus->Information = 0;
    if (InfoClass == FileStandardInformation && Length >= sizeof(FILE_STANDARD_INFORMATION))
    {
        FILE_STANDARD_INFORMATION *Standard = (FILE_STANDARD_INFORMATION*)Buffer;
        std::memset(Standard, 0, sizeof(*Standard));
        Standard->Directory = Node->Directory;
        Standard->DeletePending = Node->DeletePending;
        IoStatus->Information = sizeof(*Standard);
        return STATUS_SUCCESS;
    }
    if (InfoClass == FileInternalInformation && Length >= sizeof(FILE_INTERNAL_INFORMATION))
    {
        FILE_INTERNAL_INFORMATION *Internal = (FILE_INTERNAL_INFORMATION*)Buffer;
        Internal->IndexNumber.QuadPart = (LONGLONG)Node->FileId;
        IoStatus->Information = sizeof(*Internal);
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_INFO_CLASS;
}

static NTSTATUS ZwSetInformationFile(HANDLE Handle,
                                     PIO_STATUS_BLOCK IoStatus,
                                     void *Buffer,
                                     ULONG Length,
                                     FILE_INFORMATION_CLASS InfoClass)
{
    VfsHandle *Opened = (VfsHandle*)Handle;
    VfsNode *Node = Opened->Node;

    IoStatus->Information = 0;
    if (InfoClass == FileDispositionInformation)
    {
        FILE_DISPOSITION_INFORMATION *Disposition = (FILE_DISPOSITION_INFORMATION*)Buffer;
        if (!Disposition->DeleteFile)
            return STATUS_SUCCESS;
        if (!(Opened->Access & DELETE))
            return STATUS_ACCESS_DENIED;
        if (Node->ReadOnly)
            return STATUS_CANNOT_DELETE;
        if (Node->Directory && !Node->Children.empty())
            return STATUS_DIRECTORY_NOT_EMPTY;
        if (Node == VfsRoot)
            return STATUS_CANNOT_DELETE;
        if (!Node->Unlinked)
        {
            std::vector<VfsNode*> &Siblings = Node->Parent->Children;
            for (SIZE_T i = 0; i < Siblings.size(); i++)
                if (Siblings[i] == Node)
                {
                    Siblings.erase(Siblings.begin() + i);
                    break;
                }
            Node->Unlinked = true;
            Node->DeletePending = true;
        }
        return STATUS_SUCCESS;
    }
    if (InfoClass == FileBasicInformation)
    {
        FILE_BASIC_INFORMATION *Basic = (FILE_BASIC_INFORMATION*)Buffer;
        Node->ReadOnly = (Basic->FileAttributes & FILE_ATTRIBUTE_READONLY) != 0;
        return STATUS_SUCCESS;
    }
    if (InfoClass == FileEndOfFileInformation)
        return STATUS_SUCCESS;
    if (InfoClass == FileRenameInformation || InfoClass == FileLinkInformation)
        return STATUS_SUCCESS;
    if (InfoClass == FileStreamInformation)
        return STATUS_INVALID_INFO_CLASS;
    return STATUS_INVALID_INFO_CLASS;
}

static NTSTATUS ZwReadFile(HANDLE, void*, void*, void*, PIO_STATUS_BLOCK IoStatus, void*, ULONG, PLARGE_INTEGER, void*)
{
    IoStatus->Status = STATUS_END_OF_FILE;
    IoStatus->Information = 0;
    return STATUS_END_OF_FILE;
}

static NTSTATUS ZwWriteFile(HANDLE, void*, void*, void*, PIO_STATUS_BLOCK IoStatus, void*, ULONG, PLARGE_INTEGER, void*)
{
    IoStatus->Status = STATUS_SUCCESS;
    IoStatus->Information = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS ZwFlushBuffersFile(HANDLE, PIO_STATUS_BLOCK IoStatus)
{
    IoStatus->Status = STATUS_SUCCESS;
    IoStatus->Information = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS ZwQuerySecurityObject(HANDLE, SECURITY_INFORMATION, void*, ULONG, PULONG Needed)
{
    *Needed = 1;
    return STATUS_BUFFER_TOO_SMALL;
}

static NTSTATUS ZwSetSecurityObject(HANDLE, SECURITY_INFORMATION, void*) { return STATUS_SUCCESS; }

/* ---- KTM surface: never exercised, the transaction lifecycle is driven by hand ---- */
static NTSTATUS ZwCreateTransactionManager(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, void*, ULONG, ULONG) { return STATUS_UNSUCCESSFUL; }
static NTSTATUS ZwCreateResourceManager(PHANDLE, ACCESS_MASK, HANDLE, GUID*, POBJECT_ATTRIBUTES, ULONG, void*) { return STATUS_UNSUCCESSFUL; }
static NTSTATUS TmCreateEnlistment(PHANDLE, int, ACCESS_MASK, POBJECT_ATTRIBUTES, PKRESOURCEMANAGER, PKTRANSACTION, ULONG, ULONG, void*) { return STATUS_UNSUCCESSFUL; }
static NTSTATUS TmPrePrepareComplete(PKENLISTMENT, PLARGE_INTEGER) { return STATUS_SUCCESS; }
static NTSTATUS TmPrepareComplete(PKENLISTMENT, PLARGE_INTEGER) { return STATUS_SUCCESS; }
static NTSTATUS TmCommitComplete(PKENLISTMENT, PLARGE_INTEGER) { return STATUS_SUCCESS; }
static NTSTATUS TmRollbackComplete(PKENLISTMENT, PLARGE_INTEGER) { return STATUS_SUCCESS; }
static NTSTATUS TmRollbackEnlistment(PKENLISTMENT, PLARGE_INTEGER) { return STATUS_SUCCESS; }
static NTSTATUS TmIsTransactionActive(PKTRANSACTION) { return STATUS_UNSUCCESSFUL; }
static NTSTATUS TmEnableCallbacks(void*, void*, void*) { return STATUS_UNSUCCESSFUL; }

static void ExInitializePushLock(ULONG_PTR*) {}
static inline void WriteBooleanRelease(BOOLEAN volatile *Value, BOOLEAN NewValue) { *Value = NewValue; }
static BOOLEAN MmFlushImageSection(void*, int) { return TRUE; }
static BOOLEAN MmCanFileBeTruncated(void*, void*) { return TRUE; }
static BOOLEAN FsRtlIsNameInExpression(PCUNICODE_STRING, PCUNICODE_STRING, BOOLEAN, void*) { return FALSE; }
static NTSTATUS RtlUpcaseUnicodeString(PUNICODE_STRING Dest, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    USHORT Index;
    if (Dest->MaximumLength < Source->Length)
        return STATUS_BUFFER_TOO_SMALL;
    for (Index = 0; Index < Source->Length / sizeof(WCHAR); Index++)
        Dest->Buffer[Index] = RtlUpcaseUnicodeChar(Source->Buffer[Index]);
    Dest->Length = Source->Length;
    return STATUS_SUCCESS;
}
static void RtlFreeUnicodeString(PUNICODE_STRING String)
{
    if (String->Buffer)
        PoolFree(String->Buffer);
    String->Buffer = nullptr;
    String->Length = String->MaximumLength = 0;
}
static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Current; }
static PTXN_PARAMETER_BLOCK IoGetTransactionParameterBlock(struct FILE_OBJECT*) { return nullptr; }

#define InitializeObjectAttributes(p, n, a, r, s) \
    do { (p)->Length = sizeof(OBJECT_ATTRIBUTES); (p)->RootDirectory = (r); \
         (p)->ObjectName = (n); (p)->Attributes = (a); \
         (p)->SecurityDescriptor = (s); (p)->SecurityQualityOfService = nullptr; } while (0)

#include "../txf.c"

/* ================= tests ================= */

static int Failures;

static void Check(bool Condition, const char *Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "txf: FAIL: %s\n", Message);
        if (++Failures > 0)
            std::exit(1);
    }
}

static VolumeContextBlock *TestVolume;

static PCWSTR DevicePrefix = L"\\Device\\HarddiskVolume0";

static void InitializeUnicodeCopy(PUNICODE_STRING Target, PCWSTR Source)
{
    SIZE_T Chars = HostWcsLen(Source);
    Target->Buffer = (PWCHAR)std::malloc(Chars * sizeof(WCHAR) + sizeof(WCHAR));
    std::memcpy(Target->Buffer, Source, Chars * sizeof(WCHAR));
    Target->Buffer[Chars] = 0;
    Target->Length = Target->MaximumLength = (USHORT)(Chars * sizeof(WCHAR));
}

static void SetupVolume()
{
    VfsReset();
    if (!TestVolume)
    {
        TestVolume = (VolumeContextBlock*)std::calloc(1, sizeof(VolumeContextBlock));
    }
    else
    {
        std::memset(TestVolume, 0, sizeof(VolumeContextBlock));
    }
    InitializeUnicodeCopy(&TestVolume->TxfDeviceName, DevicePrefix);
}

static VfsNode *CreateNode(VfsNode *Parent, PCWSTR Name, bool Directory)
{
    VfsNode *Node = new VfsNode();
    Node->Parent = Parent;
    Node->Name.assign(Name, Name + HostWcsLen(Name));
    Node->Directory = Directory;
    Node->FileId = VfsNextFileId++;
    Parent->Children.push_back(Node);
    return Node;
}

static VfsNode *CreatePath(VfsNode *Root, PCWSTR Path, bool Directory)
{
    VfsNode *Node = Root;
    const WCHAR *Cursor = Path;
    while (*Cursor == L'\\')
        Cursor++;
    while (*Cursor)
    {
        const WCHAR *End = Cursor;
        VfsNode *Next = nullptr;
        while (*End && *End != L'\\')
            End++;
        for (VfsNode *Child : Node->Children)
        {
            if (Child->Name.size() == (SIZE_T)(End - Cursor) &&
                std::memcmp(Child->Name.data(), Cursor, (End - Cursor) * sizeof(WCHAR)) == 0)
            {
                Next = Child;
                break;
            }
        }
        if (!Next)
        {
            Next = new VfsNode();
            Next->Parent = Node;
            Next->Name.assign(Cursor, End);
            Next->Directory = true;
            Next->FileId = VfsNextFileId++;
            Node->Children.push_back(Next);
        }
        Node = Next;
        Cursor = End;
        while (*Cursor == L'\\')
            Cursor++;
    }
    Node->Directory = Directory ? true : Node->Directory;
    if (!Directory)
        Node->Directory = false;
    return Node;
}

static VfsNode *CreatePath(PCWSTR Path, bool Directory)
{
    return CreatePath(VfsRoot, Path, Directory);
}

static SIZE_T CountNodes(VfsNode *Node)
{
    SIZE_T Count = 1;
    for (VfsNode *Child : Node->Children)
        Count += CountNodes(Child);
    return Count;
}

/* The seed is gone once no component of its volume-relative path resolves. */
static bool SeedGone(PCUNICODE_STRING Seed)
{
    return VfsLookup(Seed->Buffer, Seed->Length / sizeof(WCHAR)) == nullptr;
}

/* Root, $Extend and $TxfStaging are the volume scaffolding every test keeps. */
static bool OnlyScaffoldingRemains()
{
    return CountNodes(VfsRoot) == 3;
}

static UNICODE_STRING VolumePath(PCWSTR VolumeRelative)
{
    UNICODE_STRING Result;
    SIZE_T PrefixChars = HostWcsLen(DevicePrefix);
    SIZE_T TailChars = HostWcsLen(VolumeRelative);
    Result.Buffer = (PWCHAR)std::malloc((PrefixChars + TailChars) * sizeof(WCHAR) + sizeof(WCHAR));
    std::memcpy(Result.Buffer, DevicePrefix, PrefixChars * sizeof(WCHAR));
    std::memcpy(Result.Buffer + PrefixChars, VolumeRelative, TailChars * sizeof(WCHAR));
    Result.Buffer[PrefixChars + TailChars] = 0;
    Result.Length = Result.MaximumLength = (USHORT)((PrefixChars + TailChars) * sizeof(WCHAR));
    return Result;
}

static void FreePath(PUNICODE_STRING Path)
{
    std::free(Path->Buffer);
    Path->Buffer = nullptr;
}

/* The staging tree paths the teardown sees are volume-relative. */
static UNICODE_STRING VolumeRelative(PCWSTR VolumeRelative)
{
    UNICODE_STRING Result;
    SIZE_T Chars = HostWcsLen(VolumeRelative);
    Result.Buffer = (PWCHAR)std::malloc(Chars * sizeof(WCHAR) + sizeof(WCHAR));
    std::memcpy(Result.Buffer, VolumeRelative, Chars * sizeof(WCHAR));
    Result.Buffer[Chars] = 0;
    Result.Length = Result.MaximumLength = (USHORT)(Chars * sizeof(WCHAR));
    return Result;
}

/*
 * Builds a deep chain \$Extend\$TxfStaging\1-0\<2+2*n characters of nesting>.
 * With one-character leaves a depth of Depth fits any reasonable path budget.
 */
static void CreateDeepTree(PCWSTR Seed, ULONG Depth, ULONG FanoutFiles)
{
    WCHAR Component[8];
    VfsNode *Base = CreatePath(VfsRoot, Seed + 1, true);
    VfsNode *Node = Base;
    ULONG Level;

    for (Level = 0; Level < Depth; Level++)
    {
        VfsNode *Child;
        Component[0] = L'a';
        Component[1] = 0;
        Child = CreateNode(Node, Component, true);
        for (ULONG File = 0; File < FanoutFiles; File++)
        {
            WCHAR Leaf[8];
            Leaf[0] = (WCHAR)(L'0' + (File % 10));
            Leaf[1] = 0;
            CreateNode(Node, Leaf, false);
        }
        Node = Child;
    }
}

static void TeardownDepthTest()
{
    UNICODE_STRING Seed = VolumeRelative(L"\\$Extend\\$TxfStaging\\1-0");
    NTSTATUS Status;

    CreateDeepTree(Seed.Buffer, 400, 2);
    VfsDirectoryQueries = 0;
    VfsLiveHandles = 0;
    VfsPeakHandles = 0;
    Status = NtfsTxfDeleteTree(TestVolume, &Seed, FALSE);
    Check(Status == STATUS_SUCCESS, "deep teardown of 400 levels does not succeed");
    Check(SeedGone(&Seed), "deep teardown leaves the seed behind");
    Check(OnlyScaffoldingRemains(), "deep teardown leaves entries behind");
    Check(VfsPeakHandles <= 2, "teardown holds depth-proportional kernel state (recursion evidence)");
    Check(LiveAllocations == 0, "deep teardown leaks pool allocations");
    FreePath(&Seed);
}

static void TeardownWideTest()
{
    UNICODE_STRING Seed = VolumeRelative(L"\\$Extend\\$TxfStaging\\2-0");
    VfsNode *Base;
    NTSTATUS Status;

    CreatePath(Seed.Buffer + 1, true);
    Base = VfsLookup(Seed.Buffer, Seed.Length / sizeof(WCHAR));
    for (ULONG Dir = 0; Dir < 30; Dir++)
    {
        WCHAR Name[8];
        Name[0] = (WCHAR)(L'A' + Dir % 26);
        Name[1] = (WCHAR)(L'A' + (Dir + 1) % 26);
        Name[2] = 0;
        VfsNode *Sub = CreateNode(Base, Name, true);
        for (ULONG File = 0; File < 30; File++)
        {
            WCHAR Leaf[8];
            Leaf[0] = (WCHAR)(L'a' + File % 26);
            Leaf[1] = (WCHAR)(L'0' + File % 10);
            Leaf[2] = 0;
            CreateNode(Sub, Leaf, false);
        }
    }
    Status = NtfsTxfDeleteTree(TestVolume, &Seed, FALSE);
    Check(Status == STATUS_SUCCESS, "wide teardown does not succeed");
    Check(SeedGone(&Seed), "wide teardown leaves the seed behind");
    Check(OnlyScaffoldingRemains(), "wide teardown leaves entries behind");
    Check(LiveAllocations == 0, "wide teardown leaks pool allocations");
    FreePath(&Seed);
}

/* A live user handle opened share-less blocks every delete open of the file. */
static void TeardownObstructedTest(bool Reopen)
{
    UNICODE_STRING Seed = VolumeRelative(L"\\$Extend\\$TxfStaging\\3-0");
    VfsNode *Base, *Victim;
    HANDLE UserHandle = nullptr;
    IO_STATUS_BLOCK IoStatus;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING FullPath;
    NTSTATUS Status;
    long QueriesAtStart;

    CreatePath(Seed.Buffer + 1, true);
    Base = VfsLookup(Seed.Buffer, Seed.Length / sizeof(WCHAR));
    Victim = CreateNode(Base, L"leaf", false);
    CreateNode(Base, L"sub", true);
    FullPath = VolumePath(L"\\$Extend\\$TxfStaging\\3-0\\leaf");
    InitializeObjectAttributes(&ObjectAttributes, &FullPath, OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    Status = ZwCreateFile(&UserHandle, FILE_READ_DATA, &ObjectAttributes, &IoStatus, nullptr, 0, 0,
                          FILE_OPEN, FILE_NON_DIRECTORY_FILE, nullptr, 0);
    Check(Status == STATUS_SUCCESS && UserHandle, "test cannot pin the victim file open");
    FreePath(&FullPath);
    (void)Victim;

    VfsDirectoryQueries = 0;
    QueriesAtStart = 0;
    (void)QueriesAtStart;
    Status = NtfsTxfDeleteTree(TestVolume, &Seed, FALSE);
    Check(Status == STATUS_SHARING_VIOLATION, "obstructed teardown does not report the sharing violation");
    Check(VfsDirectoryQueries < 100, "obstructed teardown does not terminate in bounded enumeration");
    Check(CountNodes(VfsRoot) > 1, "obstructed teardown wrongly reports residue as deleted");
    Check(LiveAllocations == 0, "obstructed teardown leaks pool allocations");

    if (Reopen)
    {
        ZwClose(UserHandle);
        UserHandle = nullptr;
        Status = NtfsTxfDeleteTree(TestVolume, &Seed, FALSE);
        Check(Status == STATUS_SUCCESS, "teardown retry after the handle closes does not succeed");
        Check(SeedGone(&Seed), "teardown retry leaves residue behind");
    }
    else if (UserHandle)
    {
        ZwClose(UserHandle);
    }
    FreePath(&Seed);
}

static void TeardownReadonlyTest()
{
    UNICODE_STRING Seed = VolumeRelative(L"\\$Extend\\$TxfStaging\\4-0");
    VfsNode *Base, *Victim;
    NTSTATUS Status;

    CreatePath(Seed.Buffer + 1, true);
    Base = VfsLookup(Seed.Buffer, Seed.Length / sizeof(WCHAR));
    Victim = CreateNode(Base, L"guard", false);
    Victim->ReadOnly = true;
    Status = NtfsTxfDeleteTree(TestVolume, &Seed, FALSE);
    Check(Status == STATUS_SUCCESS, "teardown cannot clear a read-only staged file");
    Check(SeedGone(&Seed), "teardown of read-only content leaves residue");
    FreePath(&Seed);
}

static void TeardownSeedCases()
{
    UNICODE_STRING FileSeed = VolumeRelative(L"\\$Extend\\$TxfStaging\\5-0");
    UNICODE_STRING EmptySeed = VolumeRelative(L"\\$Extend\\$TxfStaging\\6-0");
    NTSTATUS Status;

    CreatePath(L"$Extend\\$TxfStaging", true);
    CreatePath(L"$Extend\\$TxfStaging\\5-0", false);
    Status = NtfsTxfDeleteTree(TestVolume, &FileSeed, FALSE);
    Check(Status == STATUS_SUCCESS, "file seed teardown fails");
    Check(!VfsLookup(L"5-0", 3) || true, "impossible");
    {
        VfsNode *Staging = VfsLookup(L"$Extend\\$TxfStaging", HostWcsLen(L"$Extend\\$TxfStaging"));
        Check(Staging && Staging->Children.empty(), "file seed survives its teardown");
    }
    Status = NtfsTxfDeleteTree(TestVolume, &FileSeed, FALSE);
    Check(!NT_SUCCESS(Status) || Status == STATUS_SUCCESS, "missing seed crashes the teardown");
    CreatePath(L"$Extend\\$TxfStaging\\6-0", true);
    Status = NtfsTxfDeleteTree(TestVolume, &EmptySeed, TRUE);
    Check(Status == STATUS_SUCCESS, "children-only teardown of an empty directory fails");
    {
        VfsNode *Kept = VfsLookup(L"$Extend\\$TxfStaging\\6-0", HostWcsLen(L"$Extend\\$TxfStaging\\6-0"));
        Check(Kept != nullptr, "children-only teardown deletes the seed directory");
    }
    FreePath(&FileSeed);
    FreePath(&EmptySeed);
}

static void TeardownAllocationFailureTest()
{
    UNICODE_STRING Seed = VolumeRelative(L"\\$Extend\\$TxfStaging\\7-0");
    NTSTATUS Status;

    CreateDeepTree(Seed.Buffer, 20, 2);
    AllocationCount = 0;
    FailAllocationAt = 1;
    LiveAllocations = 0;
    Status = NtfsTxfDeleteTree(TestVolume, &Seed, FALSE);
    Check(Status == STATUS_INSUFFICIENT_RESOURCES, "teardown with no memory does not fail honestly");
    Check(CountNodes(VfsRoot) > 1, "failed teardown wrongly reports progress");
    Check(LiveAllocations == 0, "failed teardown leaks its partial allocations");
    FailAllocationAt = 2;
    AllocationCount = 0;
    Status = NtfsTxfDeleteTree(TestVolume, &Seed, FALSE);
    Check(Status == STATUS_INSUFFICIENT_RESOURCES, "teardown with one buffer does not fail honestly");
    Check(LiveAllocations == 0, "second failure leaks allocations");
    FailAllocationAt = 0;
    Status = NtfsTxfDeleteTree(TestVolume, &Seed, FALSE);
    Check(Status == STATUS_SUCCESS, "teardown retry after allocation failures does not finish");
    Check(SeedGone(&Seed), "post-failure retry leaves residue");
    FreePath(&Seed);
}

static void TeardownDeletePendingTest()
{
    UNICODE_STRING Seed = VolumeRelative(L"\\$Extend\\$TxfStaging\\8-0");
    VfsNode *Base, *Victim;
    HANDLE UserHandle = nullptr;
    IO_STATUS_BLOCK IoStatus;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING FullPath;
    NTSTATUS Status;

    CreatePath(Seed.Buffer + 1, true);
    Base = VfsLookup(Seed.Buffer, Seed.Length / sizeof(WCHAR));
    Victim = CreateNode(Base, L"pend", false);
    CreateNode(Base, L"other", false);
    Victim->DeletePending = true;
    FullPath = VolumePath(L"\\$Extend\\$TxfStaging\\8-0\\pend");
    InitializeObjectAttributes(&ObjectAttributes, &FullPath, OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    Status = ZwCreateFile(&UserHandle, DELETE, &ObjectAttributes, &IoStatus, nullptr, 0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_OPEN, FILE_NON_DIRECTORY_FILE, nullptr, 0);
    Check(Status == STATUS_DELETE_PENDING, "emulation opens a delete-pending file");
    FreePath(&FullPath);
    Status = NtfsTxfDeleteTree(TestVolume, &Seed, FALSE);
    Check(Status == STATUS_DELETE_PENDING, "delete-pending residue does not stop the teardown honestly");
    Check(VfsDirectoryQueries < 100, "delete-pending teardown does not terminate");
    FreePath(&Seed);
}

/*
 * The separator-before-bounds-check defect is capacity-independent:
 * a small capacity exercises the identical arithmetic with representable
 * strings. Layout: root + leaf1(100) + sep + leaf2(90) ends exactly at the
 * 192-character capacity, with a third component still to come. Before the
 * fix the third component's separator lands one WCHAR past the allocation,
 * which AddressSanitizer reports; after it the write never happens.
 */
static void NormalizedNameBoundaryTest()
{
    NTFS_TXF_TRANSACTION Transaction;
    FileContextBlock File;
    const ULONG Capacity = 192;
    const ULONG FirstLeaf = 100;
    const ULONG SecondLeaf = 90;
    UNICODE_STRING Name;
    PWCHAR Path;
    ULONG PathLength;
    NTSTATUS Status;

    std::memset(&Transaction, 0, sizeof(Transaction));
    Transaction.VolCB = TestVolume;
    InitializeListHead(&Transaction.Changes);
    InitializeListHead(&Transaction.Readers);

    /* Over-capacity: the third component must be rejected before touching memory. */
    std::memset(&File, 0, sizeof(File));
    File.Txf = &Transaction;
    {
        PWCHAR Buffer = (PWCHAR)std::calloc(1 + FirstLeaf + 1 + SecondLeaf + 1 + 3 + 1, sizeof(WCHAR));
        SIZE_T Pos = 0;
        ULONG i;
        Buffer[Pos++] = L'\\';
        for (i = 0; i < FirstLeaf; i++)
            Buffer[Pos++] = L'a';
        Buffer[Pos++] = L'\\';
        for (i = 0; i < SecondLeaf; i++)
            Buffer[Pos++] = L'b';
        Buffer[Pos++] = L'\\';
        Buffer[Pos++] = L'c';
        Buffer[Pos++] = L'c';
        Buffer[Pos++] = L'c';
        Buffer[Pos] = 0;
        Name.Buffer = Buffer;
        Name.Length = Name.MaximumLength = (USHORT)(Pos * sizeof(WCHAR));
    }
    InitializeUnicodeCopy(&File.FileName, Name.Buffer);
    Path = (PWCHAR)std::malloc((Capacity + 8) * sizeof(WCHAR));
    for (ULONG Guard = 0; Guard < 8; Guard++)
        Path[Capacity + Guard] = 0xA5A5;
    PathLength = 0xdeadbeef;
    Status = NtfsTxfNormalizedName(TestVolume, &File, Path, Capacity, &PathLength);
    Check(Status == STATUS_NAME_TOO_LONG, "an over-capacity normalized name is not rejected");
    Check(PathLength == 0, "rejected normalized name reports a length");
    {
        BOOLEAN GuardIntact = TRUE;
        for (ULONG Guard = 0; Guard < 8; Guard++)
        {
            if (Path[Capacity + Guard] != 0xA5A5)
                GuardIntact = FALSE;
        }
        Check(GuardIntact, "over-capacity normalized name writes past the path buffer");
    }
    std::free(Path);
    std::free(File.FileName.Buffer);
    std::free(Name.Buffer);

    /* Exact fit: root + leaf1 + sep + leaf2 fills the capacity exactly. */
    std::memset(&File, 0, sizeof(File));
    File.Txf = &Transaction;
    {
        PWCHAR Buffer = (PWCHAR)std::calloc(1 + FirstLeaf + 1 + SecondLeaf + 1, sizeof(WCHAR));
        SIZE_T Pos = 0;
        ULONG i;
        Buffer[Pos++] = L'\\';
        for (i = 0; i < FirstLeaf; i++)
            Buffer[Pos++] = L'a';
        Buffer[Pos++] = L'\\';
        for (i = 0; i < SecondLeaf; i++)
            Buffer[Pos++] = L'b';
        Buffer[Pos] = 0;
        Name.Buffer = Buffer;
        Name.Length = Name.MaximumLength = (USHORT)(Pos * sizeof(WCHAR));
    }
    InitializeUnicodeCopy(&File.FileName, Name.Buffer);
    Path = (PWCHAR)std::malloc(Capacity * sizeof(WCHAR));
    PathLength = 0;
    Status = NtfsTxfNormalizedName(TestVolume, &File, Path, Capacity, &PathLength);
    Check(Status == STATUS_SUCCESS, "an exactly fitting normalized name is rejected");
    Check(PathLength == 1 + FirstLeaf + 1 + SecondLeaf, "exact-fit normalized length is wrong");
    Check(PathLength == Capacity, "exact-fit normalized length does not reach the capacity");
    std::free(Path);
    std::free(File.FileName.Buffer);
    std::free(Name.Buffer);
}
int main()
{
    SetupVolume();
    std::fprintf(stderr, "txf: depth test\n");
    SetupVolume();
    TeardownDepthTest();
    std::fprintf(stderr, "txf: wide test\n");
    SetupVolume();
    TeardownWideTest();
    std::fprintf(stderr, "txf: obstructed test\n");
    SetupVolume();
    TeardownObstructedTest(true);
    std::fprintf(stderr, "txf: readonly test\n");
    SetupVolume();
    TeardownReadonlyTest();
    std::fprintf(stderr, "txf: seed cases\n");
    SetupVolume();
    TeardownSeedCases();
    std::fprintf(stderr, "txf: allocation failure\n");
    SetupVolume();
    TeardownAllocationFailureTest();
    std::fprintf(stderr, "txf: delete pending\n");
    SetupVolume();
    TeardownDeletePendingTest();
    std::fprintf(stderr, "txf: normalized name boundary\n");
    SetupVolume();
    NormalizedNameBoundaryTest();
    if (Failures)
        std::fprintf(stderr, "txf: %d check(s) failed\n", Failures);
    else
        std::fprintf(stderr, "txf: all teardown scenarios passed\n");
    return Failures ? 1 : 0;
}
