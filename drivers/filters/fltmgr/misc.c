/*
 * PROJECT:     LiberNT Filter Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pool, export lookup, extra create parameters and waits
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "fltmgr.h"

#define NDEBUG
#include <debug.h>

PVOID
FLTAPI
FltAllocatePoolAlignedWithTag(
    _In_ PFLT_INSTANCE Instance,
    _In_ POOL_TYPE PoolType,
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG Tag)
{
    UNREFERENCED_PARAMETER(Instance);

    return ExAllocatePoolWithTag(PoolType, max(NumberOfBytes, (SIZE_T)PAGE_SIZE), Tag);
}

VOID
FLTAPI
FltFreePoolAlignedWithTag(
    _In_ PFLT_INSTANCE Instance,
    _In_ PVOID Buffer,
    _In_ ULONG Tag)
{
    UNREFERENCED_PARAMETER(Instance);

    ExFreePoolWithTag(Buffer, Tag);
}

PVOID
FLTAPI
FltGetRoutineAddress(
    _In_ PCSTR FltMgrRoutineName)
{
    PVOID Base = FltGlobals.DriverObject->DriverStart;
    PIMAGE_EXPORT_DIRECTORY Exports;
    PULONG Names, Functions;
    PUSHORT Ordinals;
    ULONG Size, Index;

    Exports = RtlImageDirectoryEntryToData(Base, TRUE, IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
    if (Exports == NULL)
    {
        return NULL;
    }

    Names = (PULONG)((PUCHAR)Base + Exports->AddressOfNames);
    Ordinals = (PUSHORT)((PUCHAR)Base + Exports->AddressOfNameOrdinals);
    Functions = (PULONG)((PUCHAR)Base + Exports->AddressOfFunctions);

    for (Index = 0; Index < Exports->NumberOfNames; Index++)
    {
        if (strcmp((PCSTR)Base + Names[Index], FltMgrRoutineName) == 0)
        {
            if (Ordinals[Index] >= Exports->NumberOfFunctions)
            {
                return NULL;
            }
            return (PUCHAR)Base + Functions[Ordinals[Index]];
        }
    }

    return NULL;
}

NTSTATUS
FLTAPI
FltAllocateExtraCreateParameterList(
    _In_ PFLT_FILTER Filter,
    _In_ FSRTL_ALLOCATE_ECPLIST_FLAGS Flags,
    _Outptr_ PECP_LIST *EcpList)
{
    UNREFERENCED_PARAMETER(Filter);

    return FsRtlAllocateExtraCreateParameterList(Flags, EcpList);
}

NTSTATUS
FLTAPI
FltAllocateExtraCreateParameter(
    _In_ PFLT_FILTER Filter,
    _In_ LPCGUID EcpType,
    _In_ ULONG SizeOfContext,
    _In_ FSRTL_ALLOCATE_ECP_FLAGS Flags,
    _In_opt_ PFSRTL_EXTRA_CREATE_PARAMETER_CLEANUP_CALLBACK CleanupCallback,
    _In_ ULONG PoolTag,
    _Outptr_ PVOID *EcpContext)
{
    UNREFERENCED_PARAMETER(Filter);

    return FsRtlAllocateExtraCreateParameter(EcpType, SizeOfContext, Flags, CleanupCallback, PoolTag, EcpContext);
}

VOID
FLTAPI
FltInitExtraCreateParameterLookasideList(
    _In_ PFLT_FILTER Filter,
    _Inout_ PVOID Lookaside,
    _In_ FSRTL_ECP_LOOKASIDE_FLAGS Flags,
    _In_ SIZE_T Size,
    _In_ ULONG Tag)
{
    UNREFERENCED_PARAMETER(Filter);

    FsRtlInitExtraCreateParameterLookasideList(Lookaside, Flags, Size, Tag);
}

VOID
FLTAPI
FltDeleteExtraCreateParameterLookasideList(
    _In_ PFLT_FILTER Filter,
    _Inout_ PVOID Lookaside,
    _In_ FSRTL_ECP_LOOKASIDE_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(Filter);

    FsRtlDeleteExtraCreateParameterLookasideList(Lookaside, Flags);
}

NTSTATUS
FLTAPI
FltAllocateExtraCreateParameterFromLookasideList(
    _In_ PFLT_FILTER Filter,
    _In_ LPCGUID EcpType,
    _In_ ULONG SizeOfContext,
    _In_ FSRTL_ALLOCATE_ECP_FLAGS Flags,
    _In_opt_ PFSRTL_EXTRA_CREATE_PARAMETER_CLEANUP_CALLBACK CleanupCallback,
    _Inout_ PVOID LookasideList,
    _Outptr_ PVOID *EcpContext)
{
    UNREFERENCED_PARAMETER(Filter);

    return FsRtlAllocateExtraCreateParameterFromLookasideList(EcpType,
                                                              SizeOfContext,
                                                              Flags,
                                                              CleanupCallback,
                                                              LookasideList,
                                                              EcpContext);
}

NTSTATUS
FLTAPI
FltInsertExtraCreateParameter(
    _In_ PFLT_FILTER Filter,
    _Inout_ PECP_LIST EcpList,
    _Inout_ PVOID EcpContext)
{
    UNREFERENCED_PARAMETER(Filter);

    return FsRtlInsertExtraCreateParameter(EcpList, EcpContext);
}

NTSTATUS
FLTAPI
FltFindExtraCreateParameter(
    _In_ PFLT_FILTER Filter,
    _In_ PECP_LIST EcpList,
    _In_ LPCGUID EcpType,
    _Outptr_opt_ PVOID *EcpContext,
    _Out_opt_ ULONG *EcpContextSize)
{
    UNREFERENCED_PARAMETER(Filter);

    return FsRtlFindExtraCreateParameter(EcpList, EcpType, EcpContext, EcpContextSize);
}

NTSTATUS
FLTAPI
FltRemoveExtraCreateParameter(
    _In_ PFLT_FILTER Filter,
    _Inout_ PECP_LIST EcpList,
    _In_ LPCGUID EcpType,
    _Outptr_ PVOID *EcpContext,
    _Out_opt_ ULONG *EcpContextSize)
{
    UNREFERENCED_PARAMETER(Filter);

    return FsRtlRemoveExtraCreateParameter(EcpList, EcpType, EcpContext, EcpContextSize);
}

VOID
FLTAPI
FltFreeExtraCreateParameterList(
    _In_ PFLT_FILTER Filter,
    _In_ PECP_LIST EcpList)
{
    UNREFERENCED_PARAMETER(Filter);

    FsRtlFreeExtraCreateParameterList(EcpList);
}

VOID
FLTAPI
FltFreeExtraCreateParameter(
    _In_ PFLT_FILTER Filter,
    _In_ PVOID EcpContext)
{
    UNREFERENCED_PARAMETER(Filter);

    FsRtlFreeExtraCreateParameter(EcpContext);
}

NTSTATUS
FLTAPI
FltGetNextExtraCreateParameter(
    _In_ PFLT_FILTER Filter,
    _In_ PECP_LIST EcpList,
    _In_opt_ PVOID CurrentEcpContext,
    _Out_opt_ LPGUID NextEcpType,
    _Outptr_opt_ PVOID *NextEcpContext,
    _Out_opt_ ULONG *NextEcpContextSize)
{
    UNREFERENCED_PARAMETER(Filter);

    return FsRtlGetNextExtraCreateParameter(EcpList,
                                            CurrentEcpContext,
                                            NextEcpType,
                                            NextEcpContext,
                                            NextEcpContextSize);
}

VOID
FLTAPI
FltAcknowledgeEcp(
    _In_ PFLT_FILTER Filter,
    _In_ PVOID EcpContext)
{
    UNREFERENCED_PARAMETER(Filter);

    FsRtlAcknowledgeEcp(EcpContext);
}

BOOLEAN
FLTAPI
FltIsEcpAcknowledged(
    _In_ PFLT_FILTER Filter,
    _In_ PVOID EcpContext)
{
    UNREFERENCED_PARAMETER(Filter);

    return FsRtlIsEcpAcknowledged(EcpContext);
}

BOOLEAN
FLTAPI
FltIsEcpFromUserMode(
    _In_ PFLT_FILTER Filter,
    _In_ PVOID EcpContext)
{
    UNREFERENCED_PARAMETER(Filter);

    return FsRtlIsEcpFromUserMode(EcpContext);
}

VOID
FLTAPI
FltPrepareToReuseEcp(
    _In_ PFLT_FILTER Filter,
    _In_ PVOID EcpContext)
{
    UNREFERENCED_PARAMETER(Filter);

    FsRtlPrepareToReuseEcp(EcpContext);
}

static
PIRP
FltpCreateIrp(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    if (!FLT_IS_IRP_OPERATION(CallbackData) || CallbackData->Iopb->MajorFunction != IRP_MJ_CREATE)
    {
        return NULL;
    }

    return FLTP_DATA_TO_IRP_CTRL(CallbackData)->Irp;
}

NTSTATUS
FLTAPI
FltGetEcpListFromCallbackData(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _Outptr_result_maybenull_ PECP_LIST *EcpList)
{
    PIRP Irp = FltpCreateIrp(CallbackData);

    UNREFERENCED_PARAMETER(Filter);

    *EcpList = NULL;
    if (Irp == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    return FsRtlGetEcpListFromIrp(Irp, EcpList);
}

NTSTATUS
FLTAPI
FltSetEcpListIntoCallbackData(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_ PECP_LIST EcpList)
{
    PIRP Irp = FltpCreateIrp(CallbackData);

    UNREFERENCED_PARAMETER(Filter);

    if (Irp == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    return FsRtlSetEcpListIntoIrp(Irp, EcpList);
}

static const GUID FltpOpenReparseEcpType =
    { 0x323eb6a8, 0xaffd, 0x4d95, { 0x82, 0x30, 0x86, 0x3b, 0xce, 0x09, 0xd3, 0x7a } };

static
BOOLEAN
FltpIsOpenOperation(
    _In_ PFLT_CALLBACK_DATA Data)
{
    UCHAR MajorFunction = Data->Iopb->MajorFunction;

    return MajorFunction == IRP_MJ_CREATE || MajorFunction == IRP_MJ_NETWORK_QUERY_OPEN ||
           MajorFunction == IRP_MJ_QUERY_OPEN;
}

static
NTSTATUS
FltpGetOpenReparseList(
    _In_ PFLT_FILTER Filter,
    _In_ PECP_LIST EcpList,
    _Out_ PLIST_ENTRY *Head)
{
    PVOID Context = NULL;
    NTSTATUS Status;

    *Head = NULL;
    if (NT_SUCCESS(FltFindExtraCreateParameter(Filter, EcpList, &FltpOpenReparseEcpType, &Context, NULL)))
    {
        *Head = Context;
        return STATUS_SUCCESS;
    }

    Status = FsRtlAllocateExtraCreateParameter(&FltpOpenReparseEcpType, sizeof(OPEN_REPARSE_LIST), 0, NULL,
                                               FLT_TAG_GENERAL, &Context);
    if (!NT_SUCCESS(Status))
        return Status;
    InitializeListHead((PLIST_ENTRY)Context);
    Status = FsRtlInsertExtraCreateParameter(EcpList, Context);
    if (!NT_SUCCESS(Status))
    {
        FsRtlFreeExtraCreateParameter(Context);
        return Status;
    }
    *Head = Context;
    return STATUS_SUCCESS;
}

NTSTATUS
FLTAPI
FltAddOpenReparseEntry(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ POPEN_REPARSE_LIST_ENTRY OpenReparseEntry)
{
    PECP_LIST EcpList = NULL;
    PLIST_ENTRY Head;
    NTSTATUS Status;

    if (!FltpIsOpenOperation(Data))
        return STATUS_INVALID_PARAMETER_2;

    Status = FltGetEcpListFromCallbackData(Filter, Data, &EcpList);
    if (!NT_SUCCESS(Status))
        return Status;
    if (EcpList == NULL)
    {
        Status = FsRtlAllocateExtraCreateParameterList(0, &EcpList);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = FltSetEcpListIntoCallbackData(Filter, Data, EcpList);
        if (!NT_SUCCESS(Status))
        {
            FsRtlFreeExtraCreateParameterList(EcpList);
            return Status;
        }
    }

    Status = FltpGetOpenReparseList(Filter, EcpList, &Head);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = FltObjectReference(Filter);
    if (!NT_SUCCESS(Status))
        return Status;
    InsertTailList(Head, &OpenReparseEntry->OpenReparseListEntry);
    return STATUS_SUCCESS;
}

VOID
FLTAPI
FltRemoveOpenReparseEntry(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ POPEN_REPARSE_LIST_ENTRY OpenReparseEntry)
{
    UNREFERENCED_PARAMETER(Data);

    RemoveEntryList(&OpenReparseEntry->OpenReparseListEntry);
    FltObjectDereference(Filter);
}

NTSTATUS
FLTAPI
FltCopyOpenReparseList(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA Data,
    _Inout_ PECP_LIST EcpList)
{
    PECP_LIST Source = NULL;
    PVOID Context = NULL;
    PLIST_ENTRY SourceHead, Head, Entry;
    POPEN_REPARSE_LIST_ENTRY From, Copy;
    NTSTATUS Status;

    if (!FltpIsOpenOperation(Data))
        return STATUS_INVALID_PARAMETER_2;

    Status = FltGetEcpListFromCallbackData(Filter, Data, &Source);
    if (!NT_SUCCESS(Status) || Source == NULL)
        return Status;
    if (!NT_SUCCESS(FltFindExtraCreateParameter(Filter, Source, &FltpOpenReparseEcpType, &Context, NULL)))
        return STATUS_SUCCESS;
    SourceHead = Context;

    Status = FltpGetOpenReparseList(Filter, EcpList, &Head);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Entry = SourceHead->Flink; Entry != SourceHead; Entry = Entry->Flink)
    {
        From = CONTAINING_RECORD(Entry, OPEN_REPARSE_LIST_ENTRY, OpenReparseListEntry);
        Copy = ExAllocatePoolZero(PagedPool, sizeof(*Copy), FLT_TAG_GENERAL);
        if (Copy == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Copy->ReparseTag = From->ReparseTag;
        Copy->Flags = From->Flags & ~OPEN_REPARSE_POINT_TAG_ENCOUNTERED;
        Copy->ReparseGuid = From->ReparseGuid;
        if (From->Flags & OPEN_REPARSE_POINT_VERSION_EX)
        {
            Copy->Size = min(From->Size, (USHORT)sizeof(OPEN_REPARSE_LIST_ENTRY));
            Copy->RemainingLength = From->RemainingLength;
        }
        InsertTailList(Head, &Copy->OpenReparseListEntry);
    }
    return STATUS_SUCCESS;
}

VOID
FLTAPI
FltFreeOpenReparseList(
    _In_ PFLT_FILTER Filter,
    _In_ PECP_LIST EcpList)
{
    PVOID Context = NULL;
    PLIST_ENTRY Head, Entry;

    if (!NT_SUCCESS(FltFindExtraCreateParameter(Filter, EcpList, &FltpOpenReparseEcpType, &Context, NULL)))
        return;
    Head = Context;
    while (!IsListEmpty(Head))
    {
        Entry = RemoveHeadList(Head);
        ExFreePoolWithTag(CONTAINING_RECORD(Entry, OPEN_REPARSE_LIST_ENTRY, OpenReparseListEntry), FLT_TAG_GENERAL);
    }
}

static const GUID FltpQueryOnCreateEcpType =
    { 0x1aca62e9, 0xabb4, 0x4ff2, { 0xbb, 0x5c, 0x1c, 0x79, 0x02, 0x5e, 0x41, 0x7f } };

static
BOOLEAN
FltpInCommonBuffer(
    _In_ PQUERY_ON_CREATE_ECP_CONTEXT Context,
    _In_ PVOID Pointer)
{
    PUCHAR Common = Context->CommonBuffer;

    return (Common != NULL && (PUCHAR)Pointer >= Common && (PUCHAR)Pointer < Common + Context->CommonBufferSize) ?
               TRUE : FALSE;
}

static
VOID
NTAPI
FltpQueryOnCreateCleanup(
    _Inout_ PVOID EcpContext,
    _In_ LPCGUID EcpType)
{
    PQUERY_ON_CREATE_ECP_CONTEXT Context = EcpContext;

    UNREFERENCED_PARAMETER(EcpType);

    if (Context->EaInformation.EaBuffer != NULL && !FltpInCommonBuffer(Context, Context->EaInformation.EaBuffer))
        ExFreePool(Context->EaInformation.EaBuffer);
    Context->EaInformation.EaBuffer = NULL;
    if (Context->SecurityInformation.SecurityDescriptor != NULL &&
        !FltpInCommonBuffer(Context, Context->SecurityInformation.SecurityDescriptor))
    {
        ExFreePool(Context->SecurityInformation.SecurityDescriptor);
    }
    Context->SecurityInformation.SecurityDescriptor = NULL;
    if (Context->CommonBuffer != NULL)
        ExFreePool(Context->CommonBuffer);
    Context->CommonBuffer = NULL;
}

static
NTSTATUS
FltpGetQueryOnCreateContext(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA Data,
    _Out_ PQUERY_ON_CREATE_ECP_CONTEXT *Result)
{
    PECP_LIST EcpList = NULL;
    PVOID Context = NULL;
    NTSTATUS Status;

    *Result = NULL;
    if (!FltpIsOpenOperation(Data))
        return STATUS_INVALID_PARAMETER_2;

    (VOID)FltGetEcpListFromCallbackData(Filter, Data, &EcpList);
    if (EcpList == NULL)
    {
        Status = FltAllocateExtraCreateParameterList(Filter, 0, &EcpList);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = FltSetEcpListIntoCallbackData(Filter, Data, EcpList);
        if (!NT_SUCCESS(Status))
        {
            FltFreeExtraCreateParameterList(Filter, EcpList);
            return Status;
        }
    }

    if (!NT_SUCCESS(FltFindExtraCreateParameter(Filter, EcpList, &FltpQueryOnCreateEcpType, &Context, NULL)))
    {
        Status = FsRtlAllocateExtraCreateParameter(&FltpQueryOnCreateEcpType, sizeof(QUERY_ON_CREATE_ECP_CONTEXT), 0,
                                                   FltpQueryOnCreateCleanup, FLT_TAG_GENERAL, &Context);
        if (!NT_SUCCESS(Status))
            return Status;
        RtlZeroMemory(Context, sizeof(QUERY_ON_CREATE_ECP_CONTEXT));
        Status = FsRtlInsertExtraCreateParameter(EcpList, Context);
        if (!NT_SUCCESS(Status))
        {
            FsRtlFreeExtraCreateParameter(Context);
            return Status;
        }
    }
    *Result = Context;
    return STATUS_SUCCESS;
}

NTSTATUS
FLTAPI
FltRequestFileInfoOnCreateCompletion(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ ULONG InfoClassFlags)
{
    PQUERY_ON_CREATE_ECP_CONTEXT Context;
    NTSTATUS Status;

    if (InfoClassFlags & QoCFileSecurityInformation)
        return STATUS_INVALID_PARAMETER_3;
    Status = FltpGetQueryOnCreateContext(Filter, Data, &Context);
    if (!NT_SUCCESS(Status))
        return Status;
    Context->RequestedClasses |= InfoClassFlags;
    return STATUS_SUCCESS;
}

NTSTATUS
FLTAPI
FltRequestSecurityInfoOnCreateCompletion(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ SECURITY_INFORMATION SecurityInformation)
{
    PQUERY_ON_CREATE_ECP_CONTEXT Context;
    NTSTATUS Status;

    Status = FltpGetQueryOnCreateContext(Filter, Data, &Context);
    if (!NT_SUCCESS(Status))
        return Status;
    Context->RequestedClasses |= QoCFileSecurityInformation;
    Context->SecurityInformationRequested |= SecurityInformation;
    return STATUS_SUCCESS;
}

NTSTATUS
FLTAPI
FltRetrieveFileInfoOnCreateCompletionEx(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ ULONG InfoClass,
    _Out_ PULONG RetInfoSize,
    _Out_ PVOID *RetInfoBuffer)
{
    PFLT_IO_PARAMETER_BLOCK Iopb = Data->Iopb;
    PQUERY_ON_CREATE_ECP_CONTEXT Context = NULL;
    PECP_LIST EcpList = NULL;
    PIRP Irp;

    UNREFERENCED_PARAMETER(Filter);

    *RetInfoSize = 0;
    *RetInfoBuffer = NULL;

    if (Iopb->MajorFunction == IRP_MJ_NETWORK_QUERY_OPEN)
        Irp = Iopb->Parameters.NetworkQueryOpen.Irp;
    else if (Iopb->MajorFunction == IRP_MJ_QUERY_OPEN)
        Irp = Iopb->Parameters.QueryOpen.Irp;
    else if (FLT_IS_IRP_OPERATION(Data))
        Irp = FLTP_DATA_TO_IRP_CTRL(Data)->Irp;
    else
        return STATUS_INVALID_PARAMETER;

    if (Irp == NULL || !NT_SUCCESS(FsRtlGetEcpListFromIrp(Irp, &EcpList)) || EcpList == NULL ||
        !NT_SUCCESS(FsRtlFindExtraCreateParameter(EcpList, &FltpQueryOnCreateEcpType, (PVOID *)&Context, NULL)) ||
        Context == NULL || !FsRtlIsEcpAcknowledged(Context) || !(Context->ClassesProcessed & InfoClass))
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (Context->ClassesWithErrors & InfoClass)
        return STATUS_UNSUCCESSFUL;
    if (Context->ClassesWithNoData & InfoClass)
        return STATUS_NOT_FOUND;

    switch (InfoClass)
    {
        case QoCFileStatInformation:
            *RetInfoSize = sizeof(Context->StatInformation);
            *RetInfoBuffer = &Context->StatInformation;
            return STATUS_SUCCESS;

        case QoCFileLxInformation:
            *RetInfoSize = sizeof(Context->LxInformation);
            *RetInfoBuffer = &Context->LxInformation;
            return STATUS_SUCCESS;

        case QoCFileEaInformation:
            *RetInfoSize = sizeof(Context->EaInformation);
            *RetInfoBuffer = &Context->EaInformation;
            return STATUS_SUCCESS;

        case QoCFileUsnInformation:
            *RetInfoSize = sizeof(Context->UsnInformation);
            *RetInfoBuffer = &Context->UsnInformation;
            return STATUS_SUCCESS;

        case QoCFileSecurityInformation:
            *RetInfoSize = sizeof(Context->SecurityInformation);
            *RetInfoBuffer = &Context->SecurityInformation;
            return STATUS_SUCCESS;

        default:
            return STATUS_NOT_FOUND;
    }
}

PVOID
FLTAPI
FltRetrieveFileInfoOnCreateCompletion(
    _In_ PFLT_FILTER Filter,
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ ULONG InfoClass,
    _Out_ PULONG Size)
{
    PVOID Info;

    return NT_SUCCESS(FltRetrieveFileInfoOnCreateCompletionEx(Filter, Data, InfoClass, Size, &Info)) ? Info : NULL;
}

NTSTATUS
FLTAPI
FltCancellableWaitForMultipleObjects(
    _In_ ULONG Count,
    _In_reads_(Count) PVOID ObjectArray[],
    _In_ WAIT_TYPE WaitType,
    _In_opt_ PLARGE_INTEGER Timeout,
    _In_opt_ PKWAIT_BLOCK WaitBlockArray,
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    PIRP Irp = NULL;

    if (CallbackData != NULL && FLT_IS_IRP_OPERATION(CallbackData))
    {
        Irp = FLTP_DATA_TO_IRP_CTRL(CallbackData)->Irp;
    }

    return FsRtlCancellableWaitForMultipleObjects(Count, ObjectArray, WaitType, Timeout, WaitBlockArray, Irp);
}

NTSTATUS
FLTAPI
FltCancellableWaitForSingleObject(
    _In_ PVOID Object,
    _In_opt_ PLARGE_INTEGER Timeout,
    _In_opt_ PFLT_CALLBACK_DATA CallbackData)
{
    return FltCancellableWaitForMultipleObjects(1, &Object, WaitAny, Timeout, NULL, CallbackData);
}

typedef struct _FLTP_FILE_LOCK
{
    FILE_LOCK Lock;
    PFLT_COMPLETE_LOCK_CALLBACK_DATA_ROUTINE CompleteRoutine;
} FLTP_FILE_LOCK, *PFLTP_FILE_LOCK;

typedef struct _FLTP_LOCK_REQUEST
{
    PVOID Context;
    PFLT_CALLBACK_DATA Data;
    PFLT_COMPLETE_LOCK_CALLBACK_DATA_ROUTINE CompleteRoutine;
} FLTP_LOCK_REQUEST, *PFLTP_LOCK_REQUEST;

static
NTSTATUS
NTAPI
FltpCompleteLockIrp(
    _In_ PVOID Context,
    _In_ PIRP Irp)
{
    PFLTP_LOCK_REQUEST Request = Context;
    PFLT_COMPLETE_LOCK_CALLBACK_DATA_ROUTINE Routine = Request->CompleteRoutine;
    PFLT_CALLBACK_DATA Data = Request->Data;
    PVOID RoutineContext = Request->Context;

    ASSERT(Routine != NULL);
    ASSERT(FLTP_DATA_TO_IRP_CTRL(Data)->Irp == Irp);

    Data->IoStatus = Irp->IoStatus;
    ExFreePoolWithTag(Request, FLT_TAG_GENERAL);
    return Routine(RoutineContext, Data);
}

static
NTSTATUS
NTAPI
FltpPendedIrpCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PFLT_CALLBACK_DATA Data = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(FLTP_DATA_TO_IRP_CTRL(Data)->Irp == Irp);

    if (Irp->PendingReturned)
    {
        IoMarkIrpPending(Irp);
        Data->IoStatus = Irp->IoStatus;
        FltCompletePendedPreOperation(Data, FLT_PREOP_COMPLETE, NULL);
    }
    return STATUS_MORE_PROCESSING_REQUIRED;
}

typedef struct _FLTP_OPLOCK_REQUEST
{
    PVOID Context;
    PFLT_CALLBACK_DATA Data;
    PFLTOPLOCK_WAIT_COMPLETE_ROUTINE WaitCompletionRoutine;
    PFLTOPLOCK_PREPOST_CALLBACKDATA_ROUTINE PrePostCallbackDataRoutine;
} FLTP_OPLOCK_REQUEST, *PFLTP_OPLOCK_REQUEST;

typedef NTSTATUS (NTAPI *PFLTP_OPLOCK_ROUTINE)(
    _Inout_ POPLOCK Oplock,
    _In_ PIRP Irp,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context,
    _In_opt_ POPLOCK_WAIT_COMPLETE_ROUTINE CompletionRoutine,
    _In_opt_ POPLOCK_FS_PREPOST_IRP PostIrpRoutine);

static
VOID
NTAPI
FltpOplockWaitComplete(
    _In_ PVOID Context,
    _In_ PIRP Irp)
{
    PFLTP_OPLOCK_REQUEST Request = Context;
    PFLTOPLOCK_WAIT_COMPLETE_ROUTINE Routine = Request->WaitCompletionRoutine;
    PFLT_CALLBACK_DATA Data = Request->Data;
    PVOID RoutineContext = Request->Context;

    ASSERT(Routine != NULL);
    ASSERT(FLTP_DATA_TO_IRP_CTRL(Data)->Irp == Irp);

    ExFreePoolWithTag(Request, FLT_TAG_GENERAL);
    Data->IoStatus = Irp->IoStatus;
    Routine(Data, RoutineContext);
}

static
VOID
NTAPI
FltpOplockPrePost(
    _In_ PVOID Context,
    _In_ PIRP Irp)
{
    PFLTP_OPLOCK_REQUEST Request = Context;

    ASSERT(Request->PrePostCallbackDataRoutine != NULL);
    ASSERT(FLTP_DATA_TO_IRP_CTRL(Request->Data)->Irp == Irp);

    Request->PrePostCallbackDataRoutine(Request->Data, Request->Context);
}

static
NTSTATUS
NTAPI
FltpFsRtlCheckOplock(
    _Inout_ POPLOCK Oplock,
    _In_ PIRP Irp,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context,
    _In_opt_ POPLOCK_WAIT_COMPLETE_ROUTINE CompletionRoutine,
    _In_opt_ POPLOCK_FS_PREPOST_IRP PostIrpRoutine)
{
    ASSERT(Flags == 0);
    return FsRtlCheckOplock(Oplock, Irp, Context, CompletionRoutine, PostIrpRoutine);
}

static
NTSTATUS
NTAPI
FltpFsRtlOplockBreakToNone(
    _Inout_ POPLOCK Oplock,
    _In_ PIRP Irp,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context,
    _In_opt_ POPLOCK_WAIT_COMPLETE_ROUTINE CompletionRoutine,
    _In_opt_ POPLOCK_FS_PREPOST_IRP PostIrpRoutine)
{
    ASSERT(Flags == 0);
    return FsRtlOplockBreakToNone(Oplock, IoGetCurrentIrpStackLocation(Irp), Irp, Context, CompletionRoutine,
                                  PostIrpRoutine);
}

static
FLT_PREOP_CALLBACK_STATUS
FltpOplockOperation(
    _Inout_ POPLOCK Oplock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context,
    _In_opt_ PFLTOPLOCK_WAIT_COMPLETE_ROUTINE WaitCompletionRoutine,
    _In_opt_ PFLTOPLOCK_PREPOST_CALLBACKDATA_ROUTINE PrePostCallbackDataRoutine,
    _In_ PFLTP_OPLOCK_ROUTINE Routine)
{
    PFLTP_IRP_CTRL IrpCtrl = FLTP_DATA_TO_IRP_CTRL(CallbackData);
    PFLTP_OPLOCK_REQUEST Request = NULL;
    PIRP Irp = IrpCtrl->Irp;
    NTSTATUS Status;

    PAGED_CODE();

    ASSERT(FLT_IS_IRP_OPERATION(CallbackData));
    ASSERT(Irp != NULL);

    if (CallbackData->Flags & FLTFL_CALLBACK_DATA_DIRTY)
        FltpParametersToIrp(IrpCtrl, Irp, IoGetCurrentIrpStackLocation(Irp));

    if (WaitCompletionRoutine != NULL || PrePostCallbackDataRoutine != NULL)
    {
        Request = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Request), FLT_TAG_GENERAL);
        if (Request == NULL)
        {
            CallbackData->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
            CallbackData->IoStatus.Information = 0;
            return FLT_PREOP_COMPLETE;
        }
        Request->Context = Context;
        Request->Data = CallbackData;
        Request->WaitCompletionRoutine = WaitCompletionRoutine;
        Request->PrePostCallbackDataRoutine = PrePostCallbackDataRoutine;
    }

    KeEnterCriticalRegion();
    Status = Routine(Oplock, Irp, Flags, Request, WaitCompletionRoutine != NULL ? FltpOplockWaitComplete : NULL,
                     PrePostCallbackDataRoutine != NULL ? FltpOplockPrePost : NULL);
    KeLeaveCriticalRegion();

    if (Status == STATUS_PENDING)
    {
        ASSERT(WaitCompletionRoutine != NULL);
        return FLT_PREOP_PENDING;
    }

    if (Request != NULL)
        ExFreePoolWithTag(Request, FLT_TAG_GENERAL);
    CallbackData->IoStatus.Status = Status;
    CallbackData->IoStatus.Information = 0;
    return NT_SUCCESS(Status) ? FLT_PREOP_SUCCESS_WITH_CALLBACK : FLT_PREOP_COMPLETE;
}

FLT_PREOP_CALLBACK_STATUS
FLTAPI
FltCheckOplock(
    _In_ POPLOCK Oplock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_opt_ PVOID Context,
    _In_opt_ PFLTOPLOCK_WAIT_COMPLETE_ROUTINE WaitCompletionRoutine,
    _In_opt_ PFLTOPLOCK_PREPOST_CALLBACKDATA_ROUTINE PrePostCallbackDataRoutine)
{
    return FltpOplockOperation(Oplock, CallbackData, 0, Context, WaitCompletionRoutine, PrePostCallbackDataRoutine,
                               FltpFsRtlCheckOplock);
}

FLT_PREOP_CALLBACK_STATUS
FLTAPI
FltCheckOplockEx(
    _In_ POPLOCK Oplock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context,
    _In_opt_ PFLTOPLOCK_WAIT_COMPLETE_ROUTINE WaitCompletionRoutine,
    _In_opt_ PFLTOPLOCK_PREPOST_CALLBACKDATA_ROUTINE PrePostCallbackDataRoutine)
{
    return FltpOplockOperation(Oplock, CallbackData, Flags, Context, WaitCompletionRoutine,
                               PrePostCallbackDataRoutine, FsRtlCheckOplockEx);
}

FLT_PREOP_CALLBACK_STATUS
FLTAPI
FltOplockBreakH(
    _In_ POPLOCK Oplock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context,
    _In_opt_ PFLTOPLOCK_WAIT_COMPLETE_ROUTINE WaitCompletionRoutine,
    _In_opt_ PFLTOPLOCK_PREPOST_CALLBACKDATA_ROUTINE PrePostCallbackDataRoutine)
{
    return FltpOplockOperation(Oplock, CallbackData, Flags, Context, WaitCompletionRoutine,
                               PrePostCallbackDataRoutine, FsRtlOplockBreakH);
}

FLT_PREOP_CALLBACK_STATUS
FLTAPI
FltOplockBreakToNone(
    _In_ POPLOCK Oplock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_opt_ PVOID Context,
    _In_opt_ PFLTOPLOCK_WAIT_COMPLETE_ROUTINE WaitCompletionRoutine,
    _In_opt_ PFLTOPLOCK_PREPOST_CALLBACKDATA_ROUTINE PrePostCallbackDataRoutine)
{
    return FltpOplockOperation(Oplock, CallbackData, 0, Context, WaitCompletionRoutine, PrePostCallbackDataRoutine,
                               FltpFsRtlOplockBreakToNone);
}

FLT_PREOP_CALLBACK_STATUS
FLTAPI
FltOplockBreakToNoneEx(
    _In_ POPLOCK Oplock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_ ULONG Flags,
    _In_opt_ PVOID Context,
    _In_opt_ PFLTOPLOCK_WAIT_COMPLETE_ROUTINE WaitCompletionRoutine,
    _In_opt_ PFLTOPLOCK_PREPOST_CALLBACKDATA_ROUTINE PrePostCallbackDataRoutine)
{
    return FltpOplockOperation(Oplock, CallbackData, Flags, Context, WaitCompletionRoutine,
                               PrePostCallbackDataRoutine, FsRtlOplockBreakToNoneEx);
}

FLT_PREOP_CALLBACK_STATUS
FLTAPI
FltOplockFsctrlEx(
    _In_ POPLOCK Oplock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_ ULONG OpenCount,
    _In_ ULONG Flags)
{
    PFLTP_IRP_CTRL IrpCtrl = FLTP_DATA_TO_IRP_CTRL(CallbackData);
    PIRP Irp = IrpCtrl->Irp;
    BOOLEAN Create;
    NTSTATUS Status;

    PAGED_CODE();

    ASSERT(FLT_IS_IRP_OPERATION(CallbackData));
    ASSERT(Irp != NULL);

    if (CallbackData->Flags & FLTFL_CALLBACK_DATA_DIRTY)
        FltpParametersToIrp(IrpCtrl, Irp, IoGetCurrentIrpStackLocation(Irp));

    Create = (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_CREATE);
    if (!Create)
    {
        ASSERT(Irp->CurrentLocation > 1);
        IoCopyCurrentIrpStackLocationToNext(Irp);
        IoSetCompletionRoutine(Irp, FltpPendedIrpCompletion, CallbackData, TRUE, TRUE, TRUE);
        IoSetNextIrpStackLocation(Irp);
    }

    KeEnterCriticalRegion();
    Status = FsRtlOplockFsctrlEx(Oplock, Irp, OpenCount, Flags);
    KeLeaveCriticalRegion();

    if (Status == STATUS_PENDING)
        return FLT_PREOP_PENDING;

    if (Create)
    {
        CallbackData->IoStatus.Status = Status;
        CallbackData->IoStatus.Information = 0;
        return NT_SUCCESS(Status) ? FLT_PREOP_SUCCESS_WITH_CALLBACK : FLT_PREOP_COMPLETE;
    }

    CallbackData->IoStatus = Irp->IoStatus;
    return FLT_PREOP_COMPLETE;
}

FLT_PREOP_CALLBACK_STATUS
FLTAPI
FltOplockFsctrl(
    _In_ POPLOCK Oplock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_ ULONG OpenCount)
{
    return FltOplockFsctrlEx(Oplock, CallbackData, OpenCount, 0);
}

VOID
FLTAPI
FltNotifyFilterChangeDirectory(
    _Inout_ PNOTIFY_SYNC NotifySync,
    _Inout_ PLIST_ENTRY NotifyList,
    _In_ PVOID FsContext,
    _In_ PSTRING FullDirectoryName,
    _In_ BOOLEAN WatchTree,
    _In_ BOOLEAN IgnoreBuffer,
    _In_ ULONG CompletionFilter,
    _In_ PFLT_CALLBACK_DATA NotifyCallbackData,
    _In_opt_ PCHECK_FOR_TRAVERSE_ACCESS TraverseCallback,
    _In_opt_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_opt_ PFILTER_REPORT_CHANGE FilterCallback)
{
    PFLTP_IRP_CTRL IrpCtrl = FLTP_DATA_TO_IRP_CTRL(NotifyCallbackData);
    PIRP Irp = IrpCtrl->Irp;

    PAGED_CODE();

    ASSERT(FLT_IS_IRP_OPERATION(NotifyCallbackData));
    ASSERT(Irp != NULL);
    ASSERT(Irp->CurrentLocation > 1);

    if (NotifyCallbackData->Flags & FLTFL_CALLBACK_DATA_DIRTY)
        FltpParametersToIrp(IrpCtrl, Irp, IoGetCurrentIrpStackLocation(Irp));

    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, FltpPendedIrpCompletion, NotifyCallbackData, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Irp);

    KeEnterCriticalRegion();
    FsRtlNotifyFilterChangeDirectory(NotifySync, NotifyList, FsContext, FullDirectoryName, WatchTree, IgnoreBuffer,
                                     CompletionFilter, Irp, TraverseCallback, SubjectContext, FilterCallback);
    KeLeaveCriticalRegion();
}

BOOLEAN
FLTAPI
FltOplockIsSharedRequest(
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    PFLTP_IRP_CTRL IrpCtrl = FLTP_DATA_TO_IRP_CTRL(CallbackData);

    PAGED_CODE();

    ASSERT(IrpCtrl->Irp != NULL);
    if (CallbackData->Flags & FLTFL_CALLBACK_DATA_DIRTY)
        FltpParametersToIrp(IrpCtrl, IrpCtrl->Irp, IoGetCurrentIrpStackLocation(IrpCtrl->Irp));
    return FsRtlOplockIsSharedRequest(IrpCtrl->Irp);
}

VOID
FLTAPI
FltInitializeOplock(
    _Out_ POPLOCK Oplock)
{
    FsRtlInitializeOplock(Oplock);
}

VOID
FLTAPI
FltUninitializeOplock(
    _In_ POPLOCK Oplock)
{
    FsRtlUninitializeOplock(Oplock);
}

BOOLEAN
FLTAPI
FltCurrentOplock(
    _In_ POPLOCK Oplock)
{
    return FsRtlCurrentOplock(Oplock);
}

BOOLEAN
FLTAPI
FltCurrentOplockH(
    _In_ POPLOCK Oplock)
{
    return FsRtlCurrentOplockH(Oplock);
}

BOOLEAN
FLTAPI
FltCurrentBatchOplock(
    _In_ POPLOCK Oplock)
{
    return FsRtlCurrentBatchOplock(Oplock);
}

BOOLEAN
FLTAPI
FltOplockIsFastIoPossible(
    _In_ POPLOCK Oplock)
{
    return FsRtlOplockIsFastIoPossible(Oplock);
}

BOOLEAN
FLTAPI
FltOplockKeysEqual(
    _In_opt_ PFILE_OBJECT Fo1,
    _In_opt_ PFILE_OBJECT Fo2)
{
    return FsRtlOplockKeysEqual(Fo1, Fo2);
}

VOID
FLTAPI
FltInitializeFileLock(
    _Out_ PFILE_LOCK FileLock)
{
    FsRtlInitializeFileLock(FileLock, NULL, NULL);
}

VOID
FLTAPI
FltUninitializeFileLock(
    _In_ PFILE_LOCK FileLock)
{
    FsRtlUninitializeFileLock(FileLock);
}

PFILE_LOCK
FLTAPI
FltAllocateFileLock(
    _In_opt_ PFLT_COMPLETE_LOCK_CALLBACK_DATA_ROUTINE CompleteLockCallbackDataRoutine,
    _In_opt_ PUNLOCK_ROUTINE UnlockRoutine)
{
    PFLTP_FILE_LOCK Lock;

    if (CompleteLockCallbackDataRoutine == NULL)
        return FsRtlAllocateFileLock(NULL, UnlockRoutine);

    Lock = ExAllocatePoolWithTag(PagedPool, sizeof(*Lock), FLT_TAG_GENERAL);
    if (Lock == NULL)
        return NULL;
    FsRtlInitializeFileLock(&Lock->Lock, FltpCompleteLockIrp, UnlockRoutine);
    Lock->CompleteRoutine = CompleteLockCallbackDataRoutine;
    return &Lock->Lock;
}

VOID
FLTAPI
FltFreeFileLock(
    _In_ PFILE_LOCK FileLock)
{
    if (FileLock->CompleteLockIrpRoutine == FltpCompleteLockIrp)
    {
        FsRtlUninitializeFileLock(FileLock);
        ExFreePoolWithTag(CONTAINING_RECORD(FileLock, FLTP_FILE_LOCK, Lock), FLT_TAG_GENERAL);
        return;
    }
    FsRtlFreeFileLock(FileLock);
}

FLT_PREOP_CALLBACK_STATUS
FLTAPI
FltProcessFileLock(
    _In_ PFILE_LOCK FileLock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_opt_ PVOID Context)
{
    PFLT_IO_PARAMETER_BLOCK Iopb = CallbackData->Iopb;
    PFLTP_LOCK_REQUEST Request;
    IO_STATUS_BLOCK IoStatus;
    PVOID LockContext = Context;
    NTSTATUS Status;
    PIRP Irp = NULL;

    IoStatus.Status = STATUS_SUCCESS;
    IoStatus.Information = 0;

    switch (Iopb->MinorFunction)
    {
        case IRP_MN_LOCK:
            break;

        case IRP_MN_UNLOCK_SINGLE:
            Status = FsRtlFastUnlockSingle(FileLock, Iopb->TargetFileObject, &Iopb->Parameters.LockControl.ByteOffset,
                                           Iopb->Parameters.LockControl.Length,
                                           Iopb->Parameters.LockControl.ProcessId, Iopb->Parameters.LockControl.Key,
                                           Context, FALSE);
            goto Complete;

        case IRP_MN_UNLOCK_ALL:
            Status = FsRtlFastUnlockAll(FileLock, Iopb->TargetFileObject, Iopb->Parameters.LockControl.ProcessId,
                                        Context);
            goto Complete;

        case IRP_MN_UNLOCK_ALL_BY_KEY:
            Status = FsRtlFastUnlockAllByKey(FileLock, Iopb->TargetFileObject, Iopb->Parameters.LockControl.ProcessId,
                                             Iopb->Parameters.LockControl.Key, Context);
            goto Complete;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            goto Complete;
    }

    if (CallbackData->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION)
    {
        Irp = FLTP_DATA_TO_IRP_CTRL(CallbackData)->Irp;
        ASSERT(Irp != NULL);
        if (CallbackData->Flags & FLTFL_CALLBACK_DATA_DIRTY)
            FltpParametersToIrp(FLTP_DATA_TO_IRP_CTRL(CallbackData), Irp, IoGetCurrentIrpStackLocation(Irp));

        if (FileLock->CompleteLockIrpRoutine == FltpCompleteLockIrp)
        {
            Request = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Request), FLT_TAG_GENERAL);
            if (Request == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Complete;
            }
            Request->Context = Context;
            Request->Data = CallbackData;
            Request->CompleteRoutine = CONTAINING_RECORD(FileLock, FLTP_FILE_LOCK, Lock)->CompleteRoutine;
            LockContext = Request;
        }
        else
        {
            ASSERT(Irp->CurrentLocation > 1);
            IoCopyCurrentIrpStackLocationToNext(Irp);
            IoSetCompletionRoutine(Irp, FltpPendedIrpCompletion, CallbackData, TRUE, TRUE, TRUE);
            IoSetNextIrpStackLocation(Irp);
        }
    }

    if (!FsRtlPrivateLock(FileLock, Iopb->TargetFileObject, &Iopb->Parameters.LockControl.ByteOffset,
                          Iopb->Parameters.LockControl.Length, Iopb->Parameters.LockControl.ProcessId,
                          Iopb->Parameters.LockControl.Key, Iopb->Parameters.LockControl.FailImmediately,
                          Iopb->Parameters.LockControl.ExclusiveLock, &IoStatus, Irp, LockContext, FALSE))
    {
        return FLT_PREOP_DISALLOW_FASTIO;
    }

    if (IoStatus.Status == STATUS_PENDING)
        return FLT_PREOP_PENDING;

    CallbackData->IoStatus = IoStatus;
    return FLT_PREOP_COMPLETE;

Complete:
    CallbackData->IoStatus.Status = Status;
    CallbackData->IoStatus.Information = IoStatus.Information;
    return FLT_PREOP_COMPLETE;
}

static
BOOLEAN
FltpCheckLock(
    _In_ PFILE_LOCK FileLock,
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_ BOOLEAN Write)
{
    PFLT_IO_PARAMETER_BLOCK Iopb = CallbackData->Iopb;
    LARGE_INTEGER Offset = Iopb->Parameters.Read.ByteOffset;
    LARGE_INTEGER Length;

    Length.QuadPart = Iopb->Parameters.Read.Length;
    if (Write)
        return FsRtlFastCheckLockForWrite(FileLock, &Offset, &Length, Iopb->Parameters.Read.Key,
                                          Iopb->TargetFileObject, FltGetRequestorProcess(CallbackData));
    return FsRtlFastCheckLockForRead(FileLock, &Offset, &Length, Iopb->Parameters.Read.Key, Iopb->TargetFileObject,
                                     FltGetRequestorProcess(CallbackData));
}

BOOLEAN
FLTAPI
FltCheckLockForReadAccess(
    _In_ PFILE_LOCK FileLock,
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    return FltpCheckLock(FileLock, CallbackData, FALSE);
}

BOOLEAN
FLTAPI
FltCheckLockForWriteAccess(
    _In_ PFILE_LOCK FileLock,
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    return FltpCheckLock(FileLock, CallbackData, TRUE);
}
