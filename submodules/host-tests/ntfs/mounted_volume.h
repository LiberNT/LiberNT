/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The NTFS driver on a volume in memory, with the kernel around it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/filesystems/ntfs_new/ntfspch.h"
#include <hostrt.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

NTSTATUS RamVolumeFormat(VOID);
ULONGLONG RamVolumeHash(VOID);
extern LONG RamVolumeFailWriteAfter, RamVolumeFailReadAfter, RamVolumeFailedReads, RamVolumeBlocks;

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Control, Storage;
static VPB Vpb;
static PDEVICE_OBJECT Device;
static PVolumeContextBlock Volume;

/* What the kernel around the driver does and answers */
static struct
{
    BOOLEAN ImageMapped, DataMapped, CachePinned, AppendFails, ReadAhead, Privileged;
    NTSTATUS OplockStatus, FlushStatus, TxfPrepareStatus, TxfCheckStatus;
    PCWSTR TxfStagedName;
    PVOID Transaction;
    LONGLONG PartitionBytes;
    VOID (*OnOplock)(VOID);
    VOID (*OnMetadataRelease)(VOID);
    VOID (*OnPagingRelease)(PStreamContextBlock Stream);
    VOID (*OnContextAllocation)(VOID);
    VOID (*OnReadAhead)(VOID);
} Kernel;

/* The trace: one line for each call that leaves the driver, with the locks held at that point */
static FILE *Trace;
static char Log[65536];
static size_t LogLength;

typedef struct
{
    PERESOURCE Resource;
    CHAR Kind;
} HOST_LOCK;

static HOST_LOCK Locks[256];
static ULONG LockCount, HeldCount;
static CHAR Held[16];
static LONG Critical;
static CHAR NextKind;

static CHAR LockKind(PERESOURCE Resource)
{
    ULONG Index;

    if (Volume && Resource == &Volume->MetadataResource)
        return 'V';
    for (Index = 0; Index < LockCount; Index++)
    {
        if (Locks[Index].Resource == Resource)
            return Locks[Index].Kind;
    }
    return '?';
}

static VOID Note(PCSTR Format, ...)
{
    va_list Arguments;
    int Length;

    va_start(Arguments, Format);
    Length = vsnprintf(Log + LogLength, sizeof(Log) - LogLength, Format, Arguments);
    va_end(Arguments);
    LogLength += Length;
    Length = snprintf(Log + LogLength, sizeof(Log) - LogLength, " [%.*s]\n", (int)HeldCount, Held);
    LogLength += Length;
    if (LogLength > sizeof(Log) - 1024)
        HostFail("the trace is full");
}

static BOOLEAN Noted(PCSTR Text) { return strstr(Log, Text) != NULL; }
static VOID ClearNotes(VOID) { LogLength = 0; Log[0] = 0; }

static PCSTR Narrow(PCUNICODE_STRING Name)
{
    static CHAR Buffers[8][300];
    static ULONG Next;
    PCHAR Text = Buffers[Next++ % 8];
    USHORT Index;

    for (Index = 0; Index < Name->Length / sizeof(WCHAR) && Index < 299; Index++)
        Text[Index] = Name->Buffer[Index] < 128 && Name->Buffer[Index] >= 32 ? (CHAR)Name->Buffer[Index] : '?';
    Text[Index] = 0;
    return Text;
}

/* The pool, with a chance to change the volume when a new open gets its context */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    PVOID Block;

    if (HostPoolFailAfter >= 0 && HostPoolFailAfter-- == 0)
        return NULL;
    if (Size == sizeof(FileContextBlock) && Kernel.OnContextAllocation)
        Kernel.OnContextAllocation();
    Block = malloc(Size);
    if (!Block)
        HostFail("the host is out of memory");
    memset(Block, 0xA5, Size);
    HostPoolAllocations++;
    return Block;
}

/* Critical regions, push locks and resources: a wrong order or an unbalanced call ends the test */
VOID NTAPI KeEnterCriticalRegion(VOID) { Critical++; }
VOID NTAPI KeLeaveCriticalRegion(VOID) { if (!Critical--) HostFail("left a critical region that was not entered"); }
BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return Critical != 0; }

static LONG Gate;
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { if (Gate) HostFail("the metadata gate is held"); Gate = -1; }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { if (Gate != -1) HostFail("the metadata gate is not held"); Gate = 0; }
VOID FASTCALL ExfAcquirePushLockShared(PEX_PUSH_LOCK Lock) { if (Gate < 0) HostFail("the metadata gate is held"); Gate++; }
VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { if (Gate <= 0) HostFail("the metadata gate is not shared"); Gate--; }

NTSTATUS NTAPI ExInitializeResourceLite(PERESOURCE Resource)
{
    RtlZeroMemory(Resource, sizeof(*Resource));
    if (LockCount == ARRAYSIZE(Locks))
        HostFail("too many resources");
    Locks[LockCount].Resource = Resource;
    Locks[LockCount++].Kind = NextKind == 'M' ? 'P' : 'M';
    NextKind = Locks[LockCount - 1].Kind;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ExReinitializeResourceLite(PERESOURCE Resource)
{
    if (Resource->ActiveCount)
        HostFail("a resource was set up again while held");
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ExDeleteResourceLite(PERESOURCE Resource)
{
    ULONG Index;

    if (Resource->ActiveCount)
        HostFail("a held resource was deleted");
    for (Index = 0; Index < LockCount; Index++)
    {
        if (Locks[Index].Resource == Resource)
        {
            Locks[Index] = Locks[--LockCount];
            return STATUS_SUCCESS;
        }
    }
    HostFail("a resource was deleted twice");
}

static VOID CheckOrder(CHAR Kind)
{
    static const CHAR Order[] = "MPV";
    ULONG Index;

    if (!Critical)
        HostFail("a resource was taken outside of a critical region");
    for (Index = 0; Index < HeldCount; Index++)
    {
        CHAR Other = Held[Index] & ~0x20;

        if (Kind != '?' && strchr(Order, Other) > strchr(Order, Kind))
            HostFail("lock %c was taken after %c", Kind, Other);
    }
    if (HeldCount == sizeof(Held))
        HostFail("too many locks are held");
}

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    CHAR Kind = LockKind(Resource);

    if (Resource->ActiveCount && !(Resource->Flag & 0x80))
        HostFail("an exclusive acquire of a shared resource never returns");
    if (!Resource->ActiveCount)
        CheckOrder(Kind);
    Resource->ActiveCount++;
    Resource->Flag |= 0x80;
    Held[HeldCount++] = Kind;
    return TRUE;
}

BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait)
{
    CHAR Kind = LockKind(Resource);

    if (!Resource->ActiveCount)
        CheckOrder(Kind);
    Resource->ActiveCount++;
    Held[HeldCount++] = Resource->Flag & 0x80 ? Kind : Kind | 0x20;
    return TRUE;
}

VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource)
{
    CHAR Kind = LockKind(Resource);
    ULONG Index = HeldCount;

    if (!Resource->ActiveCount)
        HostFail("a free resource was released");
    if (!(Resource->Flag & 0x80))
        Kind |= 0x20;
    while (Index && Held[Index - 1] != Kind)
        Index--;
    if (!Index)
        HostFail("lock %c is not held", Kind);
    memmove(Held + Index - 1, Held + Index, HeldCount - Index);
    HeldCount--;
    if (!--Resource->ActiveCount)
    {
        Resource->Flag &= ~0x80;
        if (Kind == 'P' && Kernel.OnPagingRelease)
            Kernel.OnPagingRelease(CONTAINING_RECORD(Resource, StreamContextBlock, PagingIoResource));
        if ((Kind & ~0x20) == 'V' && Kernel.OnMetadataRelease)
            Kernel.OnMetadataRelease();
    }
}

VOID NTAPI ExReleaseResourceForThreadLite(PERESOURCE Resource, ERESOURCE_THREAD Thread) { ExReleaseResourceLite(Resource); }
BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return Resource->ActiveCount && (Resource->Flag & 0x80); }
ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return Resource->ActiveCount; }

/* Sharing, as IoCheckShareAccess documents it */
VOID NTAPI IoSetShareAccess(ACCESS_MASK Access, ULONG Share, PFILE_OBJECT File, PSHARE_ACCESS Counts)
{
    File->ReadAccess = !!(Access & (FILE_READ_DATA | FILE_EXECUTE));
    File->WriteAccess = !!(Access & (FILE_WRITE_DATA | FILE_APPEND_DATA));
    File->DeleteAccess = !!(Access & DELETE);
    RtlZeroMemory(Counts, sizeof(*Counts));
    if (!File->ReadAccess && !File->WriteAccess && !File->DeleteAccess)
        return;
    File->SharedRead = !!(Share & FILE_SHARE_READ);
    File->SharedWrite = !!(Share & FILE_SHARE_WRITE);
    File->SharedDelete = !!(Share & FILE_SHARE_DELETE);
    Counts->OpenCount = 1;
    Counts->Readers = File->ReadAccess;
    Counts->Writers = File->WriteAccess;
    Counts->Deleters = File->DeleteAccess;
    Counts->SharedRead = File->SharedRead;
    Counts->SharedWrite = File->SharedWrite;
    Counts->SharedDelete = File->SharedDelete;
}

NTSTATUS NTAPI IoCheckShareAccess(ACCESS_MASK Access, ULONG Share, PFILE_OBJECT File, PSHARE_ACCESS Counts, BOOLEAN Update)
{
    BOOLEAN Read = !!(Access & (FILE_READ_DATA | FILE_EXECUTE));
    BOOLEAN Write = !!(Access & (FILE_WRITE_DATA | FILE_APPEND_DATA));
    BOOLEAN Delete = !!(Access & DELETE);
    NTSTATUS Status = STATUS_SUCCESS;

    File->ReadAccess = Read;
    File->WriteAccess = Write;
    File->DeleteAccess = Delete;
    if (Read || Write || Delete)
    {
        File->SharedRead = !!(Share & FILE_SHARE_READ);
        File->SharedWrite = !!(Share & FILE_SHARE_WRITE);
        File->SharedDelete = !!(Share & FILE_SHARE_DELETE);
        if ((Read && Counts->SharedRead < Counts->OpenCount) || (Write && Counts->SharedWrite < Counts->OpenCount) ||
            (Delete && Counts->SharedDelete < Counts->OpenCount) || (Counts->Readers && !File->SharedRead) ||
            (Counts->Writers && !File->SharedWrite) || (Counts->Deleters && !File->SharedDelete))
        {
            Status = STATUS_SHARING_VIOLATION;
        }
        else if (Update)
        {
            Counts->OpenCount++;
            Counts->Readers += Read;
            Counts->Writers += Write;
            Counts->Deleters += Delete;
            Counts->SharedRead += File->SharedRead;
            Counts->SharedWrite += File->SharedWrite;
            Counts->SharedDelete += File->SharedDelete;
        }
    }
    Note("share %x/%x%s -> %x", Access, Share, Update ? " taken" : "", Status);
    return Status;
}

VOID NTAPI IoRemoveShareAccess(PFILE_OBJECT File, PSHARE_ACCESS Counts)
{
    Note("share dropped");
    if (!File->ReadAccess && !File->WriteAccess && !File->DeleteAccess)
        return;
    if (!Counts->OpenCount)
        HostFail("a share was removed twice");
    Counts->OpenCount--;
    Counts->Readers -= File->ReadAccess;
    Counts->Writers -= File->WriteAccess;
    Counts->Deleters -= File->DeleteAccess;
    Counts->SharedRead -= File->SharedRead;
    Counts->SharedWrite -= File->SharedWrite;
    Counts->SharedDelete -= File->SharedDelete;
}

/* Sections, cache and oplocks */
BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS Section, MMFLUSH_TYPE Type)
{
    Note("image section %d", Type);
    return !Kernel.ImageMapped;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS Section, PLARGE_INTEGER Size)
{
    Note("truncate to %lld", Size ? Size->QuadPart : -1LL);
    return !Kernel.DataMapped;
}

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Section, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK Status)
{
    Note("cache flush");
    if (Status)
        Status->Status = Kernel.FlushStatus;
}

BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Section, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags)
{
    Note("cache purge");
    return !Kernel.CachePinned;
}

NTSTATUS NTAPI CcSetFileSizesEx(PFILE_OBJECT File, PCC_FILE_SIZES Sizes)
{
    Note("cache sizes %lld/%lld/%lld", Sizes->AllocationSize.QuadPart, Sizes->FileSize.QuadPart,
         Sizes->ValidDataLength.QuadPart);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI CcUninitializeCacheMap(PFILE_OBJECT File, PLARGE_INTEGER Size, PCACHE_UNINITIALIZE_EVENT Event) { return TRUE; }
VOID NTAPI FsRtlInitializeOplock(POPLOCK Oplock) { }
VOID NTAPI FsRtlUninitializeOplock(POPLOCK Oplock) { }
VOID NTAPI FsRtlInitializeFileLock(PFILE_LOCK Lock, PCOMPLETE_LOCK_IRP_ROUTINE Complete, PUNLOCK_ROUTINE Unlock) { }
VOID NTAPI FsRtlUninitializeFileLock(PFILE_LOCK Lock) { }
NTSTATUS NTAPI FsRtlFastUnlockAll(PFILE_LOCK Lock, PFILE_OBJECT File, PEPROCESS Process, PVOID Context) { return STATUS_SUCCESS; }
PEPROCESS NTAPI IoGetRequestorProcess(PIRP Irp) { return NULL; }

NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Oplock, PIRP Irp, PVOID Context, POPLOCK_WAIT_COMPLETE_ROUTINE Completion,
                                POPLOCK_FS_PREPOST_IRP PostIrp)
{
    if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction != IRP_MJ_CREATE)
        return STATUS_SUCCESS;
    Note("oplock");
    if (Kernel.OnOplock)
        Kernel.OnOplock();
    return Kernel.OplockStatus;
}

/* Change notification, journal and transactions */
VOID NTAPI FsRtlNotifyInitializeSync(PNOTIFY_SYNC *Sync) { *Sync = (PNOTIFY_SYNC)&Driver; }
VOID NTAPI FsRtlNotifyCleanup(PNOTIFY_SYNC Sync, PLIST_ENTRY List, PVOID Context) { }
NTSTATUS NTAPI FsRtlNotifyVolumeEvent(PFILE_OBJECT File, ULONG Event) { return STATUS_SUCCESS; }
VOID NTAPI FsRtlNotifyFullChangeDirectory(PNOTIFY_SYNC Sync, PLIST_ENTRY List, PVOID Context, PSTRING Name, BOOLEAN Tree,
                                          BOOLEAN Ignore, ULONG Filter, PIRP Irp, PCHECK_FOR_TRAVERSE_ACCESS Check,
                                          PSECURITY_SUBJECT_CONTEXT Subject) { }
VOID NTAPI FsRtlNotifyFullReportChange(PNOTIFY_SYNC Sync, PLIST_ENTRY List, PSTRING Name, USHORT Offset, PSTRING Stream,
                                       PSTRING Parent, ULONG Filter, ULONG Action, PVOID Context)
{
    Note("notify %s filter %x action %u", Narrow((PCUNICODE_STRING)Name), Filter, Action);
}

VOID NtfsUsnInitializeVolume(PVolumeContextBlock VolCB) { }
VOID NtfsUsnPostChange(PVolumeContextBlock VolCB, PFileContextBlock File, ULONG Reason, PNTFS_USN_LINK Link)
{
    Note("journal %s %x", Narrow(&File->FileName), Reason);
}
PVOID NtfsUsnCaptureClose(PVolumeContextBlock VolCB, PFileContextBlock File) { return NULL; }
VOID NtfsUsnFinishClose(PVolumeContextBlock VolCB, PFileContextBlock File, PVOID Captured) { }
VOID NtfsUsnCleanupVolumeOpen(PVolumeContextBlock VolCB, PFILE_OBJECT File) { }
VOID NtfsUsnNoteDelete(PVolumeContextBlock VolCB, ULONGLONG Reference, BOOLEAN Last) { }
__attribute__((weak)) VOID NtfsCancelShrink(PVolumeContextBlock VolCB, PFILE_OBJECT File) { }

PTXN_PARAMETER_BLOCK NTAPI IoGetTransactionParameterBlock(PFILE_OBJECT File) { return Kernel.Transaction; }
VOID NtfsTxfInitializeVolume(PVolumeContextBlock VolCB) { }
BOOLEAN NtfsTxfVolumeSupported(PVolumeContextBlock VolCB) { return FALSE; }
VOID NtfsTxfCleanup(PVolumeContextBlock VolCB, PFileContextBlock File) { }
VOID NtfsTxfReleaseFileContext(PVolumeContextBlock VolCB, PFileContextBlock File) { }
PCUNICODE_STRING NtfsTxfDisplayName(PFileContextBlock File) { return &File->FileName; }

NTSTATUS NtfsTxfPrepareCreate(PDEVICE_OBJECT DeviceObject, PIRP Irp, PNTFS_TXF_OPEN Open)
{
    PUNICODE_STRING Name = &IoGetCurrentIrpStackLocation(Irp)->FileObject->FileName;
    UNICODE_STRING Staged;

    Note("transaction for %s", Narrow(Name));
    if (Kernel.TxfStagedName)
    {
        Open->LogicalName = *Name;
        Open->Staged = TRUE;
        RtlInitUnicodeString(&Staged, Kernel.TxfStagedName);
        Name->Buffer = ExAllocatePoolWithTag(PagedPool, Staged.MaximumLength, TAG_NTFS);
        RtlCopyMemory(Name->Buffer, Staged.Buffer, Staged.MaximumLength);
        Name->Length = Staged.Length;
        Name->MaximumLength = Staged.MaximumLength;
    }
    return Kernel.TxfPrepareStatus;
}

NTSTATUS NtfsTxfCheckOpen(PVolumeContextBlock VolCB, PFileContextBlock File, PIO_STACK_LOCATION IrpSp, PNTFS_TXF_OPEN Open)
{
    Note("transaction check of %s", Narrow(&File->FileName));
    return Kernel.TxfCheckStatus;
}

NTSTATUS NtfsTxfCheckOutsideOpen(PVolumeContextBlock VolCB, PFileContextBlock File, PIO_STACK_LOCATION IrpSp)
{
    return STATUS_SUCCESS;
}

VOID NtfsTxfReleaseOpen(PVolumeContextBlock VolCB, PNTFS_TXF_OPEN Open, BOOLEAN Opened)
{
    if (Open->LogicalName.Buffer)
        ExFreePool(Open->LogicalName.Buffer);
}

/* The tunnel cache: the last names that went away */
static struct
{
    BOOLEAN Used;
    ULONGLONG Directory, Data;
    WCHAR Short[13], Long[NTFS_MAX_FILE_NAME_LENGTH + 1];
} Tunnels[4];

VOID NTAPI FsRtlInitializeTunnelCache(PTUNNEL Tunnel) { RtlZeroMemory(Tunnels, sizeof(Tunnels)); }

VOID NTAPI FsRtlAddToTunnelCache(PTUNNEL Tunnel, ULONGLONG Key, PUNICODE_STRING Short, PUNICODE_STRING Long,
                                 BOOLEAN ByShort, ULONG Length, PVOID Data)
{
    ULONG Index = 0;

    while (Index < ARRAYSIZE(Tunnels) - 1 && Tunnels[Index].Used)
        Index++;
    Tunnels[Index].Used = TRUE;
    Tunnels[Index].Directory = Key;
    RtlZeroMemory(Tunnels[Index].Short, sizeof(Tunnels[Index].Short));
    RtlZeroMemory(Tunnels[Index].Long, sizeof(Tunnels[Index].Long));
    RtlCopyMemory(Tunnels[Index].Short, Short->Buffer, Short->Length);
    RtlCopyMemory(Tunnels[Index].Long, Long->Buffer, Long->Length);
    RtlCopyMemory(&Tunnels[Index].Data, Data, sizeof(ULONGLONG));
}

BOOLEAN NTAPI FsRtlFindInTunnelCache(PTUNNEL Tunnel, ULONGLONG Key, PUNICODE_STRING Name, PUNICODE_STRING Short,
                                     PUNICODE_STRING Long, PULONG Length, PVOID Data)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tunnels); Index++)
    {
        UNICODE_STRING ShortName, LongName;

        RtlInitUnicodeString(&ShortName, Tunnels[Index].Short);
        RtlInitUnicodeString(&LongName, Tunnels[Index].Long);
        if (!Tunnels[Index].Used || Tunnels[Index].Directory != Key ||
            (!RtlEqualUnicodeString(&LongName, Name, TRUE) && !RtlEqualUnicodeString(&ShortName, Name, TRUE)))
        {
            continue;
        }
        RtlCopyMemory(Short->Buffer, ShortName.Buffer, ShortName.Length);
        Short->Length = ShortName.Length;
        RtlCopyMemory(Long->Buffer, LongName.Buffer, LongName.Length);
        Long->Length = LongName.Length;
        RtlCopyMemory(Data, &Tunnels[Index].Data, sizeof(ULONGLONG));
        Note("tunnel %s", Narrow(&LongName));
        return TRUE;
    }
    return FALSE;
}

/* Security: a descriptor grants the union of its allowing entries */
static SE_EXPORTS Exports;
PSE_EXPORTS SeExports = &Exports;
static ULONG Privileges;

static ACCESS_MASK GrantedByDescriptor(PSECURITY_DESCRIPTOR Descriptor)
{
    PISECURITY_DESCRIPTOR_RELATIVE Relative = Descriptor;
    ACCESS_MASK Mask = 0;
    PACL Acl;
    PACE_HEADER Ace;
    USHORT Index;

    if (!(Relative->Control & SE_DACL_PRESENT) || !Relative->Dacl)
        return FILE_ALL_ACCESS;
    Acl = (PACL)((PUCHAR)Relative + Relative->Dacl);
    Ace = (PACE_HEADER)(Acl + 1);
    for (Index = 0; Index < Acl->AceCount; Index++)
    {
        if (Ace->AceType == ACCESS_ALLOWED_ACE_TYPE)
            Mask |= ((PACCESS_ALLOWED_ACE)Ace)->Mask;
        Ace = (PACE_HEADER)((PUCHAR)Ace + Ace->AceSize);
    }
    return Mask & FILE_ALL_ACCESS;
}

BOOLEAN NTAPI SeAccessCheck(PSECURITY_DESCRIPTOR Descriptor, PSECURITY_SUBJECT_CONTEXT Subject, BOOLEAN Locked,
                            ACCESS_MASK Desired, ACCESS_MASK Previous, PPRIVILEGE_SET *Used, PGENERIC_MAPPING Mapping,
                            KPROCESSOR_MODE Mode, PACCESS_MASK Granted, PNTSTATUS Status)
{
    ACCESS_MASK Allowed = Mode == KernelMode ? FILE_ALL_ACCESS : GrantedByDescriptor(Descriptor);
    ACCESS_MASK Wanted = Desired & ~MAXIMUM_ALLOWED;

    if (Wanted & ~Allowed)
    {
        *Granted = 0;
        *Status = STATUS_ACCESS_DENIED;
    }
    else
    {
        *Granted = Previous | Wanted | (Desired & MAXIMUM_ALLOWED ? Allowed : 0);
        *Status = STATUS_SUCCESS;
        if (Used && Kernel.Privileged)
        {
            *Used = ExAllocatePoolWithTag(PagedPool, sizeof(PRIVILEGE_SET), TAG_NTFS);
            Privileges++;
        }
    }
    Note("access %x after %x of %x -> %x %x", Desired, Previous, Allowed, *Status, *Granted);
    return NT_SUCCESS(*Status);
}

NTSTATUS NTAPI SeAppendPrivileges(PACCESS_STATE State, PPRIVILEGE_SET Used)
{
    Note("privileges kept");
    return Kernel.AppendFails ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS;
}

VOID NTAPI SeFreePrivileges(PPRIVILEGE_SET Used)
{
    Privileges--;
    ExFreePool(Used);
}

BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode) { return Mode == KernelMode || Kernel.Privileged; }

/* The device of the volume has a descriptor without a list, so every caller may read and write the volume */
static SECURITY_DESCRIPTOR_RELATIVE VolumeDescriptor = {SECURITY_DESCRIPTOR_REVISION, 0, SE_SELF_RELATIVE};

NTSTATUS NTAPI SeQueryInformationToken(PACCESS_TOKEN Token, TOKEN_INFORMATION_CLASS Class, PVOID *Information)
{
    *Information = ExAllocatePoolZero(PagedPool, sizeof(TOKEN_PRIVILEGES), TAG_NTFS);
    return *Information ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS NTAPI ObGetObjectSecurity(PVOID Object, PSECURITY_DESCRIPTOR *Descriptor, PBOOLEAN Allocated)
{
    *Descriptor = &VolumeDescriptor;
    *Allocated = FALSE;
    return STATUS_SUCCESS;
}

VOID NTAPI ObReleaseObjectSecurity(PSECURITY_DESCRIPTOR Descriptor, BOOLEAN Allocated) { }
VOID NTAPI SeLockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }
VOID NTAPI SeUnlockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }

ULONG NTAPI RtlLengthSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor)
{
    PISECURITY_DESCRIPTOR_RELATIVE Relative = Descriptor;
    ULONG Length = sizeof(*Relative), End;
    PUCHAR Base = Descriptor;

    if (Relative->Owner && (End = Relative->Owner + 8 + 4 * Base[Relative->Owner + 1]) > Length)
        Length = End;
    if (Relative->Group && (End = Relative->Group + 8 + 4 * Base[Relative->Group + 1]) > Length)
        Length = End;
    if (Relative->Dacl && (End = Relative->Dacl + ((PACL)(Base + Relative->Dacl))->AclSize) > Length)
        Length = End;
    if (Relative->Sacl && (End = Relative->Sacl + ((PACL)(Base + Relative->Sacl))->AclSize) > Length)
        Length = End;
    return Length;
}

NTSTATUS NTAPI SeAssignSecurityEx(PSECURITY_DESCRIPTOR Parent, PSECURITY_DESCRIPTOR Explicit, PSECURITY_DESCRIPTOR *New,
                                  GUID *Type, BOOLEAN Directory, ULONG Flags, PSECURITY_SUBJECT_CONTEXT Subject,
                                  PGENERIC_MAPPING Mapping, POOL_TYPE Pool)
{
    PSECURITY_DESCRIPTOR Source = Explicit ? Explicit : Parent;
    ULONG Length = RtlLengthSecurityDescriptor(Source);

    Note("assign security from %s flags %x directory %u", Explicit ? "caller" : "parent", Flags, Directory);
    *New = ExAllocatePoolWithTag(Pool, Length, TAG_NTFS);
    if (!*New)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(*New, Source, Length);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SeDeassignSecurity(PSECURITY_DESCRIPTOR *Descriptor)
{
    if (*Descriptor)
        ExFreePool(*Descriptor);
    *Descriptor = NULL;
    return STATUS_SUCCESS;
}

static GENERIC_MAPPING FileMapping = {FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
PGENERIC_MAPPING NTAPI IoGetFileObjectGenericMapping(VOID) { return &FileMapping; }

/* The disk below the driver */
NTSTATUS DeviceIoControl(PDEVICE_OBJECT DeviceObject, ULONG Code, PVOID Input, ULONG InputSize, PVOID Output,
                         PULONG OutputSize, BOOLEAN Override)
{
    RtlZeroMemory(Output, *OutputSize);
    if (Code == IOCTL_DISK_GET_LENGTH_INFO)
    {
        ((PGET_LENGTH_INFORMATION)Output)->Length.QuadPart = Kernel.PartitionBytes;
        return Kernel.PartitionBytes ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY;
    }
    ((PDISK_GEOMETRY)Output)->BytesPerSector = 512;
    return Code == IOCTL_DISK_GET_DRIVE_GEOMETRY ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_REQUEST;
}

NTSTATUS NtfsDiskPrepareMountKm(PDEVICE_OBJECT DeviceObject, ULONG SectorBytes) { return STATUS_SUCCESS; }
VOID NtfsDiskReleaseKm(PDEVICE_OBJECT DeviceObject) { }
NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT DeviceObject) { return STATUS_SUCCESS; }
PFILE_OBJECT NTAPI IoCreateStreamFileObject(PFILE_OBJECT File, PDEVICE_OBJECT DeviceObject) { static FILE_OBJECT Object; return &Object; }

NTFS_BLOCK_READ *NtfsPrepareBlockReadKm(PDEVICE_OBJECT DeviceObject, ULONGLONG Offset, ULONG Length)
{
    return Kernel.ReadAhead ? (NTFS_BLOCK_READ *)&Kernel : NULL;
}

VOID NtfsFetchBlockKm(NTFS_BLOCK_READ *Read)
{
    Note("read ahead");
    if (Kernel.OnReadAhead)
        Kernel.OnReadAhead();
}

static const UCHAR AnsiCharacters[128] = {['"'] = FSRTL_WILD_CHARACTER, ['*'] = FSRTL_WILD_CHARACTER,
                                          ['<'] = FSRTL_WILD_CHARACTER, ['>'] = FSRTL_WILD_CHARACTER,
                                          ['?'] = FSRTL_WILD_CHARACTER};
static const UCHAR *const AnsiCharacterArray = AnsiCharacters;
const VOID *__imp_FsRtlLegalAnsiCharacterArray = &AnsiCharacterArray;

NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock VolCB, PFileContextBlock File, BOOLEAN Last) { return STATUS_SUCCESS; }
NTSTATUS NtfsApplyPendingArchive(PVolumeContextBlock VolCB, PFileContextBlock File) { return STATUS_SUCCESS; }
VOID NtfsReleaseDismountedVolume(PDEVICE_OBJECT DeviceObject) { }
VOID NtfsPagingFileClose(PFileContextBlock File) { }

/* Opens as the I/O manager sends them */
typedef struct
{
    PCWSTR Name;
    PFILE_OBJECT Related;
    ULONG Disposition, Options;
    ACCESS_MASK Access;
    ULONG Share, Attributes;
    UCHAR Flags;
    BOOLEAN User, NoAccessState, NoTraversePrivilege;
    ACCESS_MASK Granted;
    PSECURITY_DESCRIPTOR Security;
    ULONGLONG Id;
    USHORT NameBytes;
} HOST_OPEN;

typedef struct
{
    FILE_OBJECT Object;
    NTSTATUS Status;
    ULONG_PTR Information;
    ACCESS_MASK Granted;
    USHORT Unparsed;
    ULONG Tag;
    CHAR Name[300];
} HOST_FILE;

static VOID CheckIdle(PCSTR Where)
{
    if (HeldCount || Critical || Gate || Privileges)
        HostFail("%s: locks %.*s, critical %d, gate %d, privileges %u", Where, (int)HeldCount, Held, (int)Critical,
                 (int)Gate, Privileges);
}

static VOID Send(HOST_FILE *File, UCHAR Major, NTSTATUS (NTAPI *Dispatch)(PDEVICE_OBJECT, PIRP))
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->MajorFunction = Major;
    Stack->DeviceObject = Device;
    Stack->FileObject = &File->Object;
    if (Dispatch(Device, Irp) != STATUS_SUCCESS)
        HostFail("cleanup or close failed");
    free(Irp);
    CheckIdle("cleanup or close");
}

static NTSTATUS Create(const HOST_OPEN *Open, HOST_FILE *File)
{
    ULONG Completed = HostCompletedIrps;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    IO_SECURITY_CONTEXT Security = {0};
    ACCESS_STATE State;
    USHORT Length = 0;
    NTSTATUS Status;

    RtlZeroMemory(File, sizeof(*File));
    RtlZeroMemory(&State, sizeof(State));
    File->Object.Type = IO_TYPE_FILE;
    File->Object.Size = sizeof(FILE_OBJECT);
    File->Object.DeviceObject = &Storage;
    File->Object.RelatedFileObject = Open->Related;
    if (Open->Options & FILE_OPEN_BY_FILE_ID)
        Length = Open->NameBytes ? Open->NameBytes : sizeof(Open->Id);
    else if (Open->Name)
        Length = Open->NameBytes ? Open->NameBytes : (USHORT)(wcslen(Open->Name) * sizeof(WCHAR));
    if (Length)
    {
        LONG Fails = HostPoolFailAfter;

        HostPoolFailAfter = -1;
        File->Object.FileName.Buffer = ExAllocatePoolWithTag(PagedPool, Length + sizeof(WCHAR), TAG_NTFS);
        HostPoolFailAfter = Fails;
        RtlZeroMemory(File->Object.FileName.Buffer, Length + sizeof(WCHAR));
        if (Open->Options & FILE_OPEN_BY_FILE_ID)
            RtlCopyMemory(File->Object.FileName.Buffer, &Open->Id, min(Length, sizeof(Open->Id)));
        else
            RtlCopyMemory(File->Object.FileName.Buffer, Open->Name, Length);
        File->Object.FileName.Length = Length;
        File->Object.FileName.MaximumLength = Length + sizeof(WCHAR);
    }
    State.Flags = Open->NoTraversePrivilege ? 0 : TOKEN_HAS_TRAVERSE_PRIVILEGE;
    State.PreviouslyGrantedAccess = Open->Granted;
    State.RemainingDesiredAccess = Open->Access;
    State.OriginalDesiredAccess = Open->Access;
    State.SecurityDescriptor = Open->Security;
    Security.AccessState = Open->NoAccessState ? NULL : &State;
    Security.DesiredAccess = Open->Access;
    Irp->RequestorMode = Open->User ? UserMode : KernelMode;
    Stack->MajorFunction = IRP_MJ_CREATE;
    Stack->Flags = Open->Flags;
    Stack->DeviceObject = Device;
    Stack->FileObject = &File->Object;
    Stack->Parameters.Create.SecurityContext = &Security;
    Stack->Parameters.Create.Options = Open->Disposition << 24 | Open->Options;
    Stack->Parameters.Create.FileAttributes = (USHORT)Open->Attributes;
    Stack->Parameters.Create.ShareAccess = (USHORT)Open->Share;
    Status = NtfsFsdCreate(Device, Irp);
    if (HostCompletedIrps != Completed + 1 || Irp->IoStatus.Status != Status)
        HostFail("a create returned %x with %x and %u completions", Status, Irp->IoStatus.Status,
                 HostCompletedIrps - Completed);
    CheckIdle("create");
    File->Status = Status;
    File->Information = Irp->IoStatus.Information;
    File->Granted = State.PreviouslyGrantedAccess;
    strcpy(File->Name, Narrow(&File->Object.FileName));
    if (Status == STATUS_REPARSE && Irp->Tail.Overlay.AuxiliaryBuffer)
    {
        PREPARSE_DATA_BUFFER Reparse = (PREPARSE_DATA_BUFFER)Irp->Tail.Overlay.AuxiliaryBuffer;

        File->Unparsed = Reparse->Reserved;
        File->Tag = Reparse->ReparseTag;
        ExFreePool(Reparse);
    }
    free(Irp);
    if (!NT_SUCCESS(Status) || Status == STATUS_REPARSE)
    {
        if (File->Object.FsContext || File->Object.FsContext2 || File->Object.SectionObjectPointer || File->Object.Vpb)
            HostFail("a failed create left its context in the file object");
        if (File->Object.FileName.Buffer)
            ExFreePool(File->Object.FileName.Buffer);
        File->Object.FileName.Buffer = NULL;
    }
    return Status;
}

static VOID Cleanup(HOST_FILE *File) { Send(File, IRP_MJ_CLEANUP, NtfsFsdCleanup); }

static VOID CloseOnly(HOST_FILE *File)
{
    Send(File, IRP_MJ_CLOSE, NtfsFsdClose);
    if (File->Object.FileName.Buffer)
        ExFreePool(File->Object.FileName.Buffer);
    File->Object.FileName.Buffer = NULL;
}

static VOID Close(HOST_FILE *File)
{
    Cleanup(File);
    CloseOnly(File);
}

static PFileContextBlock Context(HOST_FILE *File) { return NtfsGetFileContext(&File->Object); }
static PStreamContextBlock Stream(HOST_FILE *File) { return Context(File)->StreamCB; }

static VOID LockVolume(VOID)
{
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(Volume);
}

static VOID UnlockVolume(VOID)
{
    NtfsReleaseMetadata(Volume);
    KeLeaveCriticalRegion();
}

static VOID MountVolume(VOID)
{
    Control.DriverObject = &Driver;
    Storage.StackSize = 1;
    Storage.SectorSize = 512;
    Vpb.RealDevice = &Storage;
    NtfsDriverObject = &Driver;
    NtfsDiskFileSystemDeviceObject = &Control;
    NextKind = 'P';
    if (NtfsMountVolume(&Storage, &Vpb, &Control) != STATUS_SUCCESS)
        HostFail("the volume was not mounted");
    Device = Vpb.DeviceObject;
    Volume = Device->DeviceExtension;
    NextKind = 'P';
}
