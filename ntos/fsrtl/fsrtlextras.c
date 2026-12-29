/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Extended oplock, tunnel cache, MDL, device query, MUP and miscellaneous file system runtime routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "oplockp.h"
#include <mountdev.h>

#define NDEBUG
#include <debug.h>

#define FSRTL_AE_PUSH_LOCK_SIGNATURE 0x4C504541
#define FSRTL_MAXIMUM_VIRTUAL_DISK_NESTING 2

typedef struct _FSRTL_AE_PUSH_LOCK
{
    EX_PUSH_LOCK Lock;
    ULONG Signature;
    ULONG Tag;
} FSRTL_AE_PUSH_LOCK, *PFSRTL_AE_PUSH_LOCK;

C_ASSERT(FIELD_OFFSET(FSRTL_AE_PUSH_LOCK, Lock) == 0);

NTSTATUS
NTAPI
FsRtlCheckOplockEx2(
    _In_ POPLOCK Oplock,
    _In_ PIRP Irp,
    _In_ ULONG Flags,
    _In_ ULONG FlagsEx2,
    _In_opt_ PVOID CompletionRoutineContext,
    _In_opt_ POPLOCK_WAIT_COMPLETE_ROUTINE CompletionRoutine,
    _In_opt_ POPLOCK_FS_PREPOST_IRP PostIrpRoutine,
    _In_ ULONGLONG Timeout,
    _In_opt_ PVOID NotifyContext,
    _In_opt_ POPLOCK_NOTIFY_ROUTINE NotifyRoutine)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Timeout);
    UNREFERENCED_PARAMETER(NotifyContext);
    UNREFERENCED_PARAMETER(NotifyRoutine);

    if (FlagsEx2 != 0)
        return STATUS_INVALID_PARAMETER;
    /* TODO: break timeouts and oplock notify routines are not honored; the break waits as FsRtlCheckOplockEx does */
    return FsRtlCheckOplockEx(Oplock, Irp, Flags, CompletionRoutineContext, CompletionRoutine, PostIrpRoutine);
}

NTSTATUS
NTAPI
FsRtlOplockBreakH2(
    _In_ POPLOCK Oplock,
    _In_ PIRP Irp,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context,
    _In_opt_ POPLOCK_WAIT_COMPLETE_ROUTINE CompletionRoutine,
    _In_opt_ POPLOCK_FS_PREPOST_IRP PostIrpRoutine,
    _In_opt_ PACCESS_MASK GrantedAccess,
    _In_opt_ PUSHORT ShareAccess)
{
    PAGED_CODE();

    if (*Oplock == NULL)
        return STATUS_SUCCESS;
    if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_CREATE &&
        (GrantedAccess == NULL) != (ShareAccess == NULL))
        return STATUS_INVALID_PARAMETER;
    /* TODO: the access and sharing of the open being checked do not narrow which handle caching is broken */
    return FsRtlOplockBreakH(Oplock, Irp, Flags, Context, CompletionRoutine, PostIrpRoutine);
}

NTSTATUS
NTAPI
FsRtlOplockBreakToNoneEx(
    _Inout_ POPLOCK Oplock,
    _In_ PIRP Irp,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context,
    _In_opt_ POPLOCK_WAIT_COMPLETE_ROUTINE CompletionRoutine,
    _In_opt_ POPLOCK_FS_PREPOST_IRP PostIrpRoutine)
{
    PAGED_CODE();

    return FsRtlpOplockBreakToNoneInternal(Oplock, Irp, Flags, Context, CompletionRoutine, PostIrpRoutine);
}

NTSTATUS
NTAPI
FsRtlOplockFsctrlEx(
    _In_ POPLOCK Oplock,
    _In_ PIRP Irp,
    _In_ ULONG OpenCount,
    _In_ ULONG Flags)
{
    PFSRTL_OPLOCK_STATE State;

    PAGED_CODE();

    if (Flags & ~OPLOCK_FSCTRL_FLAG_ALL_KEYS_MATCH)
        return FsRtlpFinishOplockFsctrl(Irp, STATUS_INVALID_PARAMETER);
    State = FsRtlpAllocateOplock(Oplock);
    if (State == NULL)
        return FsRtlpFinishOplockFsctrl(Irp, STATUS_INSUFFICIENT_RESOURCES);
    return FsRtlpFinishOplockFsctrl(Irp, FsRtlpOplockFsctrlInternal(State, Irp, OpenCount, Flags));
}

BOOLEAN
NTAPI
FsRtlCurrentOplock(
    _In_ POPLOCK Oplock)
{
    PFSRTL_OPLOCK_STATE State = (PFSRTL_OPLOCK_STATE)*Oplock;
    BOOLEAN Held;

    PAGED_CODE();

    if (State == NULL)
        return FALSE;
    ExAcquireFastMutex(&State->Mutex);
    Held = (BOOLEAN)(State->ExclusiveGrant != NULL || !IsListEmpty(&State->SharedGrants) ||
                     !IsListEmpty(&State->BreakingGrants) || !IsListEmpty(&State->Reservations));
    ExReleaseFastMutex(&State->Mutex);
    return Held;
}

PEPROCESS
NTAPI
FsRtlOplockGetAnyBreakOwnerProcess(
    _In_ POPLOCK Oplock)
{
    PFSRTL_OPLOCK_STATE State;
    PEPROCESS Process = NULL;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    if (Oplock == NULL || (State = (PFSRTL_OPLOCK_STATE)*Oplock) == NULL)
        return NULL;
    ExAcquireFastMutex(&State->Mutex);
    for (Entry = State->BreakingGrants.Flink; Entry != &State->BreakingGrants; Entry = Entry->Flink)
    {
        PFSRTL_OPLOCK_GRANT Grant = CONTAINING_RECORD(Entry, FSRTL_OPLOCK_GRANT, Links);

        if (Grant->Irp != NULL)
        {
            Process = IoGetRequestorProcess(Grant->Irp);
            if (Process != NULL)
            {
                ObReferenceObject(Process);
                break;
            }
        }
    }
    ExReleaseFastMutex(&State->Mutex);
    return Process;
}

BOOLEAN
NTAPI
FsRtlOplockKeysEqual(
    _In_opt_ PFILE_OBJECT Fo1,
    _In_opt_ PFILE_OBJECT Fo2)
{
    POPLOCK_KEY_CONTEXT Key1, Key2;

    PAGED_CODE();

    if (Fo1 == NULL || Fo2 == NULL)
        return FALSE;
    if (Fo1 == Fo2)
        return TRUE;
    Key1 = IoGetOplockKeyContextEx(Fo1);
    Key2 = IoGetOplockKeyContextEx(Fo2);
    if (Key1 == NULL || Key2 == NULL)
        return FALSE;
    if (!(Key1->Flags & OPLOCK_KEY_FLAG_TARGET_KEY) || !(Key2->Flags & OPLOCK_KEY_FLAG_TARGET_KEY))
        return FALSE;
    return (BOOLEAN)IsEqualGUID(&Key1->TargetOplockKey, &Key2->TargetOplockKey);
}

NTSTATUS
NTAPI
FsRtlUpperOplockFsctrl(
    _In_ POPLOCK Oplock,
    _In_ PIRP Irp,
    _In_ ULONG OpenCount,
    _In_ ULONG LowerOplockState,
    _In_ ULONG Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Oplock);
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(OpenCount);
    UNREFERENCED_PARAMETER(LowerOplockState);
    UNREFERENCED_PARAMETER(Flags);
    /* FIXME: the oplock package keeps a single layer of grants; upper oplocks on a filter's stream are not granted */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
FsRtlCheckUpperOplock(
    _In_ POPLOCK Oplock,
    _In_ ULONG NewLowerOplockState,
    _In_opt_ PVOID CompletionRoutineContext,
    _In_opt_ POPLOCK_WAIT_COMPLETE_ROUTINE CompletionRoutine,
    _In_opt_ POPLOCK_FS_PREPOST_IRP PrePendRoutine,
    _In_ ULONG Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Oplock);
    UNREFERENCED_PARAMETER(NewLowerOplockState);
    UNREFERENCED_PARAMETER(CompletionRoutineContext);
    UNREFERENCED_PARAMETER(CompletionRoutine);
    UNREFERENCED_PARAMETER(PrePendRoutine);

    if (Flags & ~(OPLOCK_UPPER_FLAG_CHECK_NO_BREAK | OPLOCK_UPPER_FLAG_NOTIFY_REFRESH_READ))
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FsRtlCheckOplockForFsFilterCallback(
    _In_ POPLOCK Oplock,
    _In_ PVOID CallbackData,
    _In_ ULONG Flags)
{
    PFS_FILTER_CALLBACK_DATA Data = CallbackData;

    PAGED_CODE();

    if (Data == NULL || (Flags & ~OPLOCK_FS_FILTER_FLAGS_MASK))
        return STATUS_INVALID_PARAMETER;
    if (Data->Operation != FS_FILTER_ACQUIRE_FOR_SECTION_SYNCHRONIZATION)
        return STATUS_SUCCESS;
    if (!FsRtlCurrentOplock(Oplock))
        return STATUS_SUCCESS;
    /* FIXME: a section created over an oplocked stream needs a break without an IRP, which the oplock package cannot issue */
    return STATUS_OPLOCK_BREAK_IN_PROGRESS;
}

VOID
NTAPI
FsRtlAddToTunnelCacheEx(
    _Inout_ TUNNEL *Cache,
    _In_ ULONGLONG DirectoryKey,
    _In_ UNICODE_STRING *ShortName,
    _In_ UNICODE_STRING *LongName,
    _In_ ULONG Flags,
    _In_ ULONG DataLength,
    _In_reads_bytes_(DataLength) VOID *Data)
{
    PAGED_CODE();

    /* TODO: FSRTL_ADD_TC_CASE_SENSITIVE is not honored; a name differing only in case replaces the cached entry */
    FsRtlAddToTunnelCache(Cache, DirectoryKey, ShortName, LongName,
                          (BOOLEAN)((Flags & FSRTL_ADD_TC_KEY_BY_SHORT_NAME) != 0), DataLength, Data);
}

BOOLEAN
NTAPI
FsRtlFindInTunnelCacheEx(
    _In_ TUNNEL *Cache,
    _In_ ULONGLONG DirectoryKey,
    _In_ UNICODE_STRING *Name,
    _Inout_ UNICODE_STRING *ShortName,
    _Inout_ UNICODE_STRING *LongName,
    _In_ ULONG Flags,
    _Inout_ ULONG *DataLength,
    _Out_writes_bytes_to_(*DataLength, *DataLength) VOID *Data)
{
    PAGED_CODE();

    if (!FsRtlFindInTunnelCache(Cache, DirectoryKey, Name, ShortName, LongName, DataLength, Data))
        return FALSE;
    if (!(Flags & FSRTL_FIND_TC_CASE_SENSITIVE))
        return TRUE;
    return (BOOLEAN)(RtlEqualUnicodeString(Name, ShortName, FALSE) || RtlEqualUnicodeString(Name, LongName, FALSE));
}

BOOLEAN
NTAPI
FsRtlMdlRead(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ ULONG LockKey,
    _Outptr_ PMDL *MdlChain,
    _Out_ PIO_STATUS_BLOCK IoStatus);

NTSTATUS
NTAPI
FsRtlMdlReadEx(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ ULONG LockKey,
    _Outptr_ PMDL *MdlChain,
    _Out_ PIO_STATUS_BLOCK IoStatus)
{
    PDEVICE_OBJECT DeviceObject;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    if (FsRtlMdlRead(FileObject, FileOffset, Length, LockKey, MdlChain, IoStatus))
        return STATUS_SUCCESS;

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    Irp = IoBuildAsynchronousFsdRequest(IRP_MJ_READ, DeviceObject, NULL, Length, FileOffset, NULL);
    if (Irp == NULL)
    {
        IoStatus->Status = STATUS_INSUFFICIENT_RESOURCES;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_MDL;
    Stack->FileObject = FileObject;
    Stack->Parameters.Read.Key = LockKey;
    Irp->Flags |= IRP_SYNCHRONOUS_API;

    Status = IoSynchronousCallDriver(DeviceObject, Irp);
    *IoStatus = Irp->IoStatus;
    if (NT_SUCCESS(Status))
    {
        *MdlChain = Irp->MdlAddress;
        Irp->MdlAddress = NULL;
    }
    IoFreeIrp(Irp);
    return Status;
}

BOOLEAN
NTAPI
FsRtlPrepareMdlWrite(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ ULONG LockKey,
    _Outptr_ PMDL *MdlChain,
    _Out_ PIO_STATUS_BLOCK IoStatus);

NTSTATUS
NTAPI
FsRtlPrepareMdlWriteEx(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ ULONG LockKey,
    _Outptr_ PMDL *MdlChain,
    _Out_ PIO_STATUS_BLOCK IoStatus)
{
    PDEVICE_OBJECT DeviceObject;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    if (FsRtlPrepareMdlWrite(FileObject, FileOffset, Length, LockKey, MdlChain, IoStatus))
        return STATUS_SUCCESS;

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    Irp = IoBuildAsynchronousFsdRequest(IRP_MJ_WRITE, DeviceObject, NULL, Length, FileOffset, IoStatus);
    if (Irp == NULL)
    {
        IoStatus->Status = STATUS_INSUFFICIENT_RESOURCES;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_MDL;
    Stack->FileObject = FileObject;
    Stack->Parameters.Write.Key = LockKey;
    Irp->Flags |= IRP_SYNCHRONOUS_API;

    Status = IoSynchronousCallDriver(DeviceObject, Irp);
    if (NT_SUCCESS(Status))
    {
        *MdlChain = Irp->MdlAddress;
        Irp->MdlAddress = NULL;
        *IoStatus = Irp->IoStatus;
    }
    IoFreeIrp(Irp);
    return Status;
}

PVOID
NTAPI
FsRtlAllocateAePushLock(
    _In_ POOL_TYPE PoolType,
    _In_ ULONG Tag)
{
    PFSRTL_AE_PUSH_LOCK Lock;

    Lock = ExAllocatePoolWithTag(PoolType, sizeof(*Lock), Tag);
    if (Lock == NULL)
        return NULL;
    ExInitializePushLock(&Lock->Lock);
    Lock->Signature = FSRTL_AE_PUSH_LOCK_SIGNATURE;
    Lock->Tag = Tag;
    return Lock;
}

VOID
NTAPI
FsRtlFreeAePushLock(
    PVOID AePushLock)
{
    PFSRTL_AE_PUSH_LOCK Lock = AePushLock;

    ASSERT(Lock != NULL && Lock->Signature == FSRTL_AE_PUSH_LOCK_SIGNATURE);
    Lock->Signature = 0;
    ExFreePoolWithTag(Lock, Lock->Tag);
}

NTSTATUS
NTAPI
FsRtlChangeBackingFileObject(
    _In_opt_ PFILE_OBJECT CurrentFileObject,
    _In_ PFILE_OBJECT NewFileObject,
    _In_ FSRTL_CHANGE_BACKING_TYPE ChangeBackingType,
    _In_ ULONG Flags)
{
    PAGED_CODE();

    if (NewFileObject == NULL || Flags != 0 ||
        (ChangeBackingType != ChangeDataControlArea && ChangeBackingType != ChangeImageControlArea &&
         ChangeBackingType != ChangeSharedCacheMap))
        return STATUS_INVALID_PARAMETER;
    if (CurrentFileObject != NULL && CurrentFileObject->SectionObjectPointer != NewFileObject->SectionObjectPointer)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: the memory and cache managers keep no replaceable backing file object for a control area or shared cache map */
    return STATUS_NOT_SUPPORTED;
}

#ifndef FSCTL_QUERY_DIRECT_ACCESS_EXTENTS
#define FSCTL_QUERY_DIRECT_ACCESS_EXTENTS CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 230, METHOD_NEITHER, FILE_ANY_ACCESS)
#endif

/* Observed on Windows 11: the device object extension flag that refuses legacy filters */
#define FSRTLP_DOE_NO_LEGACY_FILTERS 0x00002000

NTSTATUS
NTAPI
FsRtlDisallowLegacyFilterOnDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    KIRQL OldIrql;

    switch (DeviceObject->DeviceType)
    {
        case FILE_DEVICE_CD_ROM_FILE_SYSTEM:
        case FILE_DEVICE_DISK_FILE_SYSTEM:
        case FILE_DEVICE_NETWORK_FILE_SYSTEM:
        case FILE_DEVICE_TAPE_FILE_SYSTEM:
        case FILE_DEVICE_DFS_FILE_SYSTEM:
            break;

        default:
            return STATUS_INVALID_PARAMETER;
    }

    /* TODO: the flag is set; attaching a legacy filter to the device is not refused for it */
    OldIrql = KeAcquireQueuedSpinLock(LockQueueIoDatabaseLock);
    InterlockedOr((PLONG)&IoGetDevObjExtension(DeviceObject)->ExtensionFlags, FSRTLP_DOE_NO_LEGACY_FILTERS);
    KeReleaseQueuedSpinLock(LockQueueIoDatabaseLock, OldIrql);

    return STATUS_SUCCESS;
}

/*
 * Asks the file system which extents back a range of a file. The answer's
 * first field says how many 16-byte extents the caller's block has room for.
 */
NTSTATUS
NTAPI
FsRtlGetFileExtents(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG Flags,
    _In_ LONGLONG FileOffset,
    _In_ LONGLONG Length,
    _Inout_ PVOID Extents)
{
    QUERY_DIRECT_ACCESS_EXTENTS Query;
    PDEVICE_OBJECT DeviceObject;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    DeviceObject = IoGetRelatedDeviceObject(FileObject);

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Query.FileOffset = FileOffset;
    Query.Length = Length;
    Query.Flags = Flags;
    Query.Reserved = 0;

    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = Extents;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    Stack->MinorFunction = IRP_MN_KERNEL_CALL;
    Stack->FileObject = FileObject;
    Stack->Parameters.FileSystemControl.FsControlCode = FSCTL_QUERY_DIRECT_ACCESS_EXTENTS;
    Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Query);
    Stack->Parameters.FileSystemControl.OutputBufferLength = *(PULONG)Extents * 16 + 8;
    Stack->Parameters.FileSystemControl.Type3InputBuffer = &Query;

    Status = IoSynchronousCallDriver(DeviceObject, Irp);
    IoFreeIrp(Irp);
    return Status;
}

/* Observed on Windows 11: the filter manager's table has its name query in the fourth slot and its release in the fifth */
typedef struct _FSRTLP_FLTMGR_CALLS
{
    PVOID Other[3];
    NTSTATUS (NTAPI *GetFileNameInformation)(PFILE_OBJECT File, ULONG NameOptions, PUNICODE_STRING FileName, PVOID *FileNameInformation);
    VOID (NTAPI *ReleaseFileNameInformation)(PVOID FileNameInformation);
} FSRTLP_FLTMGR_CALLS, *PFSRTLP_FLTMGR_CALLS;

static PFSRTLP_FLTMGR_CALLS volatile FsRtlpFltMgrCalls;

PVOID
NTAPI
FsRtlRegisterFltMgrCalls(
    _In_opt_ PVOID Calls)
{
    /* TODO: only the two name routines of the table are called */
    return InterlockedExchangePointer((PVOID volatile *)&FsRtlpFltMgrCalls, Calls);
}

NTSTATUS
NTAPI
FsRtlGetFileNameInformation(
    _In_ PFILE_OBJECT File,
    _In_ ULONG NameOptions,
    _Out_ PUNICODE_STRING FileName,
    _Out_ PVOID *FileNameInformation)
{
    PFSRTLP_FLTMGR_CALLS Calls = FsRtlpFltMgrCalls;

    if (Calls == NULL)
        return STATUS_NOT_SUPPORTED;

    return Calls->GetFileNameInformation(File, NameOptions, FileName, FileNameInformation);
}

VOID
NTAPI
FsRtlReleaseFileNameInformation(
    _In_ PVOID FileNameInformation)
{
    PFSRTLP_FLTMGR_CALLS Calls = FsRtlpFltMgrCalls;

    ASSERT(Calls != NULL);
    Calls->ReleaseFileNameInformation(FileNameInformation);
}

BOOLEAN
NTAPI
FsRtlCheckFileSystemFilterCallbacksRegistered(
    _In_ struct _DRIVER_OBJECT *FilterDriverObject)
{
    PAGED_CODE();

    if (FilterDriverObject == NULL || IoGetDrvObjExtension(FilterDriverObject) == NULL)
        return FALSE;
    return (BOOLEAN)(IoGetDrvObjExtension(FilterDriverObject)->FsFilterCallbacks != NULL);
}

PLIST_ENTRY
NTAPI
FsRtlGetCurrentProcessLoaderList(VOID)
{
    PPEB Peb = PsGetCurrentProcess()->Peb;
    PLIST_ENTRY List = NULL;

    PAGED_CODE();

    if (Peb == NULL)
        return NULL;
    _SEH2_TRY
    {
        PPEB_LDR_DATA Ldr = Peb->Ldr;

        if (Ldr != NULL)
            List = &Ldr->InLoadOrderModuleList;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        List = NULL;
    }
    _SEH2_END;
    return List;
}

NTSTATUS
NTAPI
FsRtlGetSupportedFeatures(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PULONG SupportedFeatures)
{
    if (DeviceObject == NULL || SupportedFeatures == NULL)
        return STATUS_INVALID_PARAMETER;
    /* TODO: no file system advertises offload, query-open or bypass I/O support to the I/O manager */
    *SupportedFeatures = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FsRtlGetVirtualDiskNestingLevel(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PULONG NestingLevel,
    _Out_opt_ PULONG NestingFlags)
{
    PAGED_CODE();

    if (DeviceObject == NULL || NestingLevel == NULL)
        return STATUS_INVALID_PARAMETER;
    switch (DeviceObject->DeviceType)
    {
        case FILE_DEVICE_CD_ROM:
        case FILE_DEVICE_CD_ROM_FILE_SYSTEM:
        case FILE_DEVICE_DISK:
        case FILE_DEVICE_DISK_FILE_SYSTEM:
        case FILE_DEVICE_VIRTUAL_DISK:
            break;
        default:
            return STATUS_INVALID_DEVICE_REQUEST;
    }
    /* TODO: the disk image miniport does not report how deeply a mounted image is nested */
    *NestingLevel = 0;
    if (NestingFlags != NULL)
        *NestingFlags = 0;
    return STATUS_SUCCESS;
}

ULONG
NTAPI
FsRtlQueryMaximumVirtualDiskNestingLevel(VOID)
{
    return FSRTL_MAXIMUM_VIRTUAL_DISK_NESTING;
}

BOOLEAN
NTAPI
FsRtlIs32BitProcess(
    _In_ PEPROCESS Process)
{
    return (BOOLEAN)(Process != NULL && PsGetProcessWow64Process(Process) != NULL);
}

BOOLEAN
NTAPI
FsRtlIsDaxVolume(
    _In_ PFILE_OBJECT FileObject)
{
    PVPB Vpb = FileObject->Vpb;

    if (Vpb == NULL || Vpb->DeviceObject == NULL)
        return FALSE;
    return (Vpb->DeviceObject->Flags & DO_DAX_VOLUME) != 0;
}

PFN_NUMBER
NTAPI
FsRtlIsExtentDangling(
    _In_ PFN_NUMBER StartPage,
    _In_ PFN_NUMBER NumberOfPages,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    /* TODO: no page tracks a dangling mapping, so the first dangling page is always past the extent */
    return StartPage + NumberOfPages;
}

BOOLEAN
NTAPI
FsRtlIsMobileOS(VOID)
{
    return FALSE;
}

BOOLEAN
NTAPI
FsRtlIsNameInUnUpcasedExpression(
    _In_ PUNICODE_STRING Expression,
    _In_ PUNICODE_STRING Name,
    _In_ BOOLEAN IgnoreCase,
    _In_opt_ PWCH UpcaseTable)
{
    UNICODE_STRING Upcased;
    BOOLEAN Match;

    PAGED_CODE();

    if (!IgnoreCase)
        return FsRtlIsNameInExpression(Expression, Name, FALSE, UpcaseTable);
    if (!NT_SUCCESS(RtlUpcaseUnicodeString(&Upcased, Expression, TRUE)))
        ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);
    _SEH2_TRY
    {
        Match = FsRtlIsNameInExpression(&Upcased, Name, TRUE, UpcaseTable);
    }
    _SEH2_FINALLY
    {
        RtlFreeUnicodeString(&Upcased);
    }
    _SEH2_END;
    return Match;
}

BOOLEAN
NTAPI
FsRtlIsNonEmptyDirectoryReparsePointAllowed(
    _In_ ULONG ReparseTag)
{
    return RtlIsNonEmptyDirectoryReparsePointAllowed(ReparseTag);
}

LOGICAL
NTAPI
FsRtlIsSystemPagingFile(
    _In_ PFILE_OBJECT FileObject)
{
    return FsRtlIsPagingFile(FileObject);
}

NTSTATUS
NTAPI
FsRtlIssueDeviceIoControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG IoCtl,
    _In_ UCHAR Flags,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _In_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _Out_opt_ PULONG_PTR IosbInformation)
{
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    PAGED_CODE();

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IoCtl, DeviceObject, InputBuffer, InputBufferLength, OutputBuffer,
                                        OutputBufferLength, FALSE, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoGetNextIrpStackLocation(Irp)->Flags |= Flags;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status) && IosbInformation != NULL)
        *IosbInformation = IoStatus.Information;
    return Status;
}

NTSTATUS
NTAPI
FsRtlKernelFsControlFile(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG FsControlCode,
    _In_reads_bytes_(InputBufferLength) PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_to_(OutputBufferLength, *RetOutputBufferSize) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _Out_ PULONG RetOutputBufferSize)
{
    PDEVICE_OBJECT DeviceObject;
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    PAGED_CODE();

    if (FileObject == NULL || RetOutputBufferSize == NULL)
        return STATUS_INVALID_PARAMETER;
    if (FileObject->Flags & FO_DIRECT_DEVICE_OPEN)
        return STATUS_INVALID_DEVICE_REQUEST;
    *RetOutputBufferSize = 0;

    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(FsControlCode, DeviceObject, InputBuffer, InputBufferLength, OutputBuffer,
                                        OutputBufferLength, FALSE, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    Stack->MinorFunction = IRP_MN_KERNEL_CALL;
    Stack->FileObject = FileObject;
    Irp->Tail.Overlay.OriginalFileObject = FileObject;
    ObReferenceObject(FileObject);

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status))
        *RetOutputBufferSize = (ULONG)IoStatus.Information;
    return Status;
}

NTSTATUS
NTAPI
FsRtlQueryInformationFile(
    _In_ PFILE_OBJECT FileObject,
    _Out_writes_bytes_to_(Length, *RetFileInformationSize) PVOID FileInformation,
    _In_ ULONG Length,
    _In_ FILE_INFORMATION_CLASS FileInformationClass,
    _Out_ PULONG RetFileInformationSize)
{
    PAGED_CODE();

    if (FileObject == NULL || RetFileInformationSize == NULL)
        return STATUS_INVALID_PARAMETER;
    if (FileObject->Flags & FO_DIRECT_DEVICE_OPEN)
        return STATUS_INVALID_DEVICE_REQUEST;
    *RetFileInformationSize = 0;
    return IoQueryFileInformation(FileObject, FileInformationClass, Length, FileInformation, RetFileInformationSize);
}

NTSTATUS
NTAPI
FsRtlQueryCachedVdl(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PLONGLONG Vdl)
{
    union
    {
        FILE_REGION_INPUT Input;
        struct
        {
            FILE_REGION_OUTPUT Output;
            FILE_REGION_INFO MoreRegions[1];
        };
    } Buffer;
    PDEVICE_OBJECT DeviceObject;
    PFILE_REGION_INFO Region;
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    ULONG Index;
    PIRP Irp;

    C_ASSERT(sizeof(FILE_REGION_INPUT) == 0x18 && sizeof(Buffer) == 0x40);

    PAGED_CODE();

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    DeviceObject = IoGetRelatedDeviceObject(FileObject);
    Irp = IoBuildDeviceIoControlRequest(FSCTL_QUERY_FILE_REGIONS, DeviceObject, NULL, 0, NULL, 0, FALSE, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(&Buffer, sizeof(Buffer));
    Buffer.Input.FileOffset = 0;
    Buffer.Input.Length = MAXLONGLONG;
    Buffer.Input.DesiredUsage = FILE_REGION_USAGE_VALID_CACHED_DATA;
    Irp->AssociatedIrp.SystemBuffer = &Buffer;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    Stack->FileObject = FileObject;
    Stack->Parameters.FileSystemControl.InputBufferLength = sizeof(Buffer.Input);
    Stack->Parameters.FileSystemControl.OutputBufferLength = sizeof(Buffer);

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_ERROR(Status))
        return Status;

    *Vdl = 0;
    Region = Buffer.Output.Region;
    for (Index = 0; Index < Buffer.Output.RegionEntryCount && Index < 2; Index++, Region++)
    {
        if (Region->Usage & FILE_REGION_USAGE_VALID_CACHED_DATA)
            *Vdl = Region->FileOffset + Region->Length;
    }
    return Status;
}

NTSTATUS
NTAPI
FsRtlLogCcFlushError(
    _In_ PUNICODE_STRING FileName,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer,
    _In_ NTSTATUS FlushError,
    _In_ ULONG Flags)
{
    PIO_ERROR_LOG_PACKET Packet;
    ULONG NameBytes, Size;

    UNREFERENCED_PARAMETER(SectionObjectPointer);
    UNREFERENCED_PARAMETER(Flags);

    if (DeviceObject == NULL)
        return STATUS_INVALID_PARAMETER;
    NameBytes = (FileName != NULL && FileName->Buffer != NULL) ? FileName->Length : 0;
    Size = sizeof(IO_ERROR_LOG_PACKET) + NameBytes + sizeof(WCHAR);
    if (Size > ERROR_LOG_MAXIMUM_SIZE)
    {
        NameBytes = (ERROR_LOG_MAXIMUM_SIZE - sizeof(IO_ERROR_LOG_PACKET) - sizeof(WCHAR)) & ~(sizeof(WCHAR) - 1);
        Size = sizeof(IO_ERROR_LOG_PACKET) + NameBytes + sizeof(WCHAR);
    }

    Packet = IoAllocateErrorLogEntry(DeviceObject, (UCHAR)Size);
    if (Packet == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Packet->ErrorCode = IO_LOST_DELAYED_WRITE;
    Packet->FinalStatus = FlushError;
    Packet->NumberOfStrings = 1;
    Packet->StringOffset = sizeof(IO_ERROR_LOG_PACKET);
    if (NameBytes != 0)
        RtlCopyMemory((PUCHAR)Packet + Packet->StringOffset, FileName->Buffer, NameBytes);
    *(PWCHAR)((PUCHAR)Packet + Packet->StringOffset + NameBytes) = UNICODE_NULL;
    IoWriteErrorLogEntry(Packet);
    return STATUS_SUCCESS;
}

static
ULONG32
FsRtlpMupProviderId(
    _In_ PCUNICODE_STRING Name)
{
    ULONG Hash = 0;

    RtlHashUnicodeString(Name, TRUE, HASH_STRING_ALGORITHM_X65599, &Hash);
    return Hash;
}

NTSTATUS
NTAPI
FsRtlMupGetProviderIdFromName(
    _In_ PCUNICODE_STRING pProviderName,
    _Out_ PULONG32 pProviderId)
{
    PAGED_CODE();

    if (pProviderName == NULL || pProviderId == NULL || pProviderName->Length == 0)
        return STATUS_INVALID_PARAMETER;
    /* TODO: MUP keeps no provider table to look the name up in; the identifier is derived from the device name alone */
    *pProviderId = FsRtlpMupProviderId(pProviderName);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FsRtlMupGetProviderInfoFromFileObject(
    _In_ PFILE_OBJECT pFileObject,
    _In_ ULONG Level,
    _Out_writes_bytes_(*pBufferSize) PVOID pBuffer,
    _Inout_ PULONG pBufferSize)
{
    POBJECT_NAME_INFORMATION NameInfo;
    PDEVICE_OBJECT DeviceObject;
    ULONG NameSize = 0, Needed;
    NTSTATUS Status;

    PAGED_CODE();

    if (pFileObject == NULL || pBufferSize == NULL || (Level != 1 && Level != 2))
        return STATUS_INVALID_PARAMETER;
    DeviceObject = pFileObject->DeviceObject;
    if (DeviceObject == NULL || DeviceObject->DeviceType != FILE_DEVICE_NETWORK_FILE_SYSTEM)
        return STATUS_INVALID_DEVICE_REQUEST;

    Status = ObQueryNameString(DeviceObject, NULL, 0, &NameSize);
    if (Status != STATUS_INFO_LENGTH_MISMATCH && Status != STATUS_BUFFER_TOO_SMALL && Status != STATUS_BUFFER_OVERFLOW)
        return NT_SUCCESS(Status) ? STATUS_INVALID_DEVICE_REQUEST : Status;
    NameInfo = ExAllocatePoolWithTag(PagedPool, NameSize, 'pMsF');
    if (NameInfo == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = ObQueryNameString(DeviceObject, NameInfo, NameSize, &NameSize);
    if (!NT_SUCCESS(Status))
        goto Done;

    if (Level == 1)
    {
        Needed = sizeof(FSRTL_MUP_PROVIDER_INFO_LEVEL_1);
        if (*pBufferSize < Needed)
        {
            *pBufferSize = Needed;
            Status = STATUS_BUFFER_TOO_SMALL;
            goto Done;
        }
        ((PFSRTL_MUP_PROVIDER_INFO_LEVEL_1)pBuffer)->ProviderId = FsRtlpMupProviderId(&NameInfo->Name);
    }
    else
    {
        PFSRTL_MUP_PROVIDER_INFO_LEVEL_2 Info = pBuffer;

        Needed = sizeof(FSRTL_MUP_PROVIDER_INFO_LEVEL_2) + NameInfo->Name.Length;
        if (*pBufferSize < Needed)
        {
            *pBufferSize = Needed;
            Status = STATUS_BUFFER_TOO_SMALL;
            goto Done;
        }
        Info->ProviderId = FsRtlpMupProviderId(&NameInfo->Name);
        Info->ProviderName.Buffer = (PWCH)(Info + 1);
        Info->ProviderName.Length = NameInfo->Name.Length;
        Info->ProviderName.MaximumLength = NameInfo->Name.Length;
        RtlCopyMemory(Info->ProviderName.Buffer, NameInfo->Name.Buffer, NameInfo->Name.Length);
    }
    *pBufferSize = Needed;
    Status = STATUS_SUCCESS;

Done:
    ExFreePoolWithTag(NameInfo, 'pMsF');
    return Status;
}

NTSTATUS
NTAPI
FsRtlSetDriverBacking(
    _In_ PDRIVER_OBJECT DriverObj,
    _In_ ULONG Flags)
{
    if (!(Flags & FSRTL_DRIVER_BACKING_FLAG_USE_PAGE_FILE))
        return STATUS_SUCCESS;
    ASSERT(DriverObj != NULL);
    /* TODO: driver images stay backed by their image file; page file backing is not set up */
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FsRtlVolumeDeviceToCorrelationId(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Out_ GUID *Guid)
{
    GUID Stable;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(VolumeDeviceObject != NULL && Guid != NULL);

    RtlZeroMemory(&Stable, sizeof(Stable));
    Status = FsRtlIssueDeviceIoControl(VolumeDeviceObject, IOCTL_MOUNTDEV_QUERY_STABLE_GUID, 0, NULL, 0,
                                       &Stable, sizeof(Stable), NULL);
    if (!NT_SUCCESS(Status))
        return IoVolumeDeviceToGuid(VolumeDeviceObject, Guid);
    *Guid = Stable;
    return Status;
}

/* EOF */
