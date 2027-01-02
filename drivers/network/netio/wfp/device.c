/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Filtering Platform management device for user-mode clients
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wfp.h"

#include <wdmsec.h>
#include <drivers/wfp/wfprelocate.h>

typedef struct _WFP_FILE
{
    FAST_MUTEX Lock;
    LIST_ENTRY Enumerators;
    HANDLE Session;
    volatile LONG ReportsState;
} WFP_FILE, *PWFP_FILE;

typedef struct _WFP_FILTER_SNAPSHOT
{
    LIST_ENTRY Link;
    ULONG Id;
    ULONG Next;
    ULONG Length;
    UINT64 Records[ANYSIZE_ARRAY];
} WFP_FILTER_SNAPSHOT, *PWFP_FILTER_SNAPSHOT;

static LONG WfpNextSnapshot;
C_ASSERT(FIELD_OFFSET(WFP_FILTER_SNAPSHOT, Records) % sizeof(UINT64) == 0);

static
NTSTATUS
WfpAddFilter(
    _In_ HANDLE Session,
    _In_ PWFP_IOCTL_FILTER Encoded,
    _In_ ULONG Length,
    _Out_ PUINT64 Id)
{
    FWPM_FILTER_CONDITION0 *Conditions = NULL;
    FWPM_FILTER0 Filter;
    ULONG Workspace;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!WfpFilterWorkspace(Encoded, Length, &Workspace))
        return STATUS_INVALID_PARAMETER;
    if (Workspace)
    {
        Conditions = ExAllocatePoolWithTag(PagedPool, Workspace, WFP_TAG);
        if (!Conditions)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    Status = WfpDecodeFilter(Encoded, Length, Conditions, &Filter);
    if (NT_SUCCESS(Status))
        Status = FwpmFilterAdd0(Session, &Filter, NULL, Id);
    if (Conditions)
        ExFreePoolWithTag(Conditions, WFP_TAG);
    return Status;
}

static
NTSTATUS
WfpPackFilterResult(
    _In_ const FWPM_FILTER0 *Filter,
    _Out_writes_bytes_opt_(Capacity) PWFP_FILTER_RESULT Result,
    _In_ ULONG Capacity,
    _Out_ PULONG Size)
{
    const ULONG Header = FIELD_OFFSET(WFP_FILTER_RESULT, Filter);
    ULONG Length;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Filter->effectiveWeight.type == FWP_UINT64);
    ASSERT(Filter->effectiveWeight.uint64 != NULL);
    if (Capacity < Header || !WfpEncodeFilter(Filter, Result ? &Result->Filter : NULL, Capacity - Header, &Length))
        return STATUS_FWP_TYPE_MISMATCH;
    ASSERT(Length <= Capacity - Header);
    *Size = Header + Length;
    if (Result)
    {
        Result->Id = Filter->filterId;
        Result->EffectiveWeight = *Filter->effectiveWeight.uint64;
        Result->Size = *Size;
        Result->Reserved = 0;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
WfpReturnFilter(
    _Out_writes_bytes_(OutputLength) PVOID Buffer,
    _In_ ULONG OutputLength,
    _In_ const FWPM_FILTER0 *Copy,
    _Out_ PULONG_PTR Information)
{
    const ULONG Header = FIELD_OFFSET(WFP_IOCTL_BLOCK, Data);
    PWFP_IOCTL_BLOCK Block = Buffer;
    NTSTATUS Status;
    ULONG Size;

    if (OutputLength < Header)
        return STATUS_BUFFER_TOO_SMALL;
    Status = WfpPackFilterResult(Copy, NULL, MAXULONG - Header, &Size);
    if (!NT_SUCCESS(Status))
        return Status;
    Block->Size = Header + Size;
    Block->Count = 0;
    *Information = Header;
    if (OutputLength < Block->Size)
        return STATUS_SUCCESS;

    Status = WfpPackFilterResult(Copy, (PWFP_FILTER_RESULT)Block->Data, Size, &Size);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Block->Size == Header + Size);
    Block->Count = 1;
    *Information = Block->Size;
    return STATUS_SUCCESS;
}

static
PWFP_FILTER_SNAPSHOT
WfpFindSnapshot(
    _In_ PWFP_FILE File,
    _In_ ULONG Id)
{
    PLIST_ENTRY Entry;

    ASSERT(File->Lock.Owner == KeGetCurrentThread());
    for (Entry = File->Enumerators.Flink; Entry != &File->Enumerators; Entry = Entry->Flink)
    {
        PWFP_FILTER_SNAPSHOT Snapshot = CONTAINING_RECORD(Entry, WFP_FILTER_SNAPSHOT, Link);

        if (Snapshot->Id == Id)
            return Snapshot;
    }
    return NULL;
}

static
NTSTATUS
WfpCreateSnapshot(
    _In_ PWFP_FILE File,
    _In_reads_bytes_opt_(InputLength) PWFP_IOCTL_FILTER_TEMPLATE Input,
    _In_ ULONG InputLength,
    _Out_ PULONG Id)
{
    const ULONG Header = FIELD_OFFSET(WFP_FILTER_SNAPSHOT, Records);
    FWPM_FILTER_ENUM_TEMPLATE0 Template = { 0 };
    PWFP_FILTER_SNAPSHOT Snapshot;
    FWPM_FILTER0 **Filters;
    UINT32 Count, Index;
    ULONG Size, Length = 0;
    NTSTATUS Status;
    PUCHAR Cursor;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(File->Lock.Owner == KeGetCurrentThread());
    if (InputLength)
    {
        if (InputLength != sizeof(*Input) || Input->HasProvider > 1 || Input->HasCallout > 1 ||
            Input->Type >= FWP_FILTER_ENUM_TYPE_MAX)
            return STATUS_INVALID_PARAMETER;
        if (Input->Flags & ~(FWP_FILTER_ENUM_FLAG_BOOTTIME_ONLY | FWP_FILTER_ENUM_FLAG_INCLUDE_BOOTTIME |
                             FWP_FILTER_ENUM_FLAG_INCLUDE_DISABLED))
            return STATUS_NOT_SUPPORTED;
        Template.providerKey = Input->HasProvider ? &Input->Provider : NULL;
        Template.layerKey = Input->Layer;
        Template.enumType = Input->Type;
        Template.flags = Input->Flags;
        Template.actionMask = Input->ActionMask;
        Template.calloutKey = Input->HasCallout ? &Input->Callout : NULL;
    }

    Status = WfpSnapshotFilters(File->Session, InputLength ? &Template : NULL, &Filters, &Count);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(!Count || Filters);
    for (Index = 0; Index < Count; Index++)
    {
        Status = WfpPackFilterResult(Filters[Index], NULL, MAXULONG - Header - Length, &Size);
        if (!NT_SUCCESS(Status))
            goto cleanup;
        Length += Size;
    }
    Snapshot = ExAllocatePoolWithQuotaTag(PagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE, Header + Length, WFP_TAG);
    if (!Snapshot)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto cleanup;
    }
    Snapshot->Length = Length;
    Snapshot->Next = 0;
    Cursor = (PUCHAR)Snapshot->Records;
    for (Index = 0; Index < Count; Index++)
    {
        Status = WfpPackFilterResult(Filters[Index], NULL, Length, &Size);
        if (NT_SUCCESS(Status))
            Status = WfpPackFilterResult(Filters[Index], (PWFP_FILTER_RESULT)Cursor, Size, &Size);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Snapshot, WFP_TAG);
            goto cleanup;
        }
        ASSERT(Size <= Length);
        Cursor += Size;
        Length -= Size;
    }
    ASSERT(Length == 0);

    /* Only the file can resolve this number. Never send a kernel address. */
    do
    {
        Snapshot->Id = (ULONG)InterlockedIncrement(&WfpNextSnapshot);
    } while (!Snapshot->Id || WfpFindSnapshot(File, Snapshot->Id));
    InsertTailList(&File->Enumerators, &Snapshot->Link);
    *Id = Snapshot->Id;
cleanup:
    FwpmFreeMemory0((PVOID *)&Filters);
    return Status;
}

static
NTSTATUS
WfpReadSnapshot(
    _In_ PWFP_FILE File,
    _In_ const WFP_IOCTL_ENUM_PAGE *Page,
    _Out_writes_bytes_(Capacity) PWFP_IOCTL_BLOCK Block,
    _In_ ULONG Capacity,
    _Out_ PULONG_PTR Information)
{
    const ULONG Header = FIELD_OFFSET(WFP_IOCTL_BLOCK, Data);
    PWFP_FILTER_SNAPSHOT Snapshot;
    ULONG End, Size, Count = 0;
    PUCHAR Data;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(File->Lock.Owner == KeGetCurrentThread());
    if (Capacity < Header)
        return STATUS_BUFFER_TOO_SMALL;
    Snapshot = WfpFindSnapshot(File, Page->Id);
    if (!Snapshot)
        return STATUS_INVALID_HANDLE;
    ASSERT(Snapshot->Next <= Snapshot->Length);
    Data = (PUCHAR)Snapshot->Records;
    End = Snapshot->Next;
    while (End < Snapshot->Length && Count < Page->Requested)
    {
        PWFP_FILTER_RESULT Result = (PWFP_FILTER_RESULT)(Data + End);

        ASSERT(Result->Size >= FIELD_OFFSET(WFP_FILTER_RESULT, Filter));
        ASSERT(Result->Size <= Snapshot->Length - End);
        ASSERT(Result->Size % sizeof(UINT64) == 0);
        End += Result->Size;
        Count++;
    }
    Size = End - Snapshot->Next;
    Block->Size = Header + Size;
    Block->Count = 0;
    *Information = Header;
    if (Capacity < Block->Size)
        return STATUS_SUCCESS;

    if (Size)
        RtlCopyMemory(Block->Data, Data + Snapshot->Next, Size);
    Block->Count = Count;
    *Information = Block->Size;
    Snapshot->Next = End;
    return STATUS_SUCCESS;
}

static
NTSTATUS
WfpQueryProviderObject(
    _In_ HANDLE Session,
    _In_ BOOLEAN IsContext,
    _Inout_ PVOID Buffer,
    _In_ ULONG InputLength,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    const ULONG Header = FIELD_OFFSET(WFP_IOCTL_BLOCK, Data);
    PWFP_IOCTL_BLOCK Block = Buffer;
    NTSTATUS Status;
    GUID Key;
    ULONG Length;

    if (InputLength < sizeof(Key))
        return STATUS_INVALID_PARAMETER;
    if (OutputLength < Header)
        return STATUS_BUFFER_TOO_SMALL;

    Key = *(GUID *)Buffer;
    Status = WfpGetProviderObject(Session, IsContext, &Key, 0, Block->Data, OutputLength - Header, &Length);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_TOO_SMALL)
        return Status;
    ASSERT(Length >= (IsContext ? sizeof(WFP_IOCTL_GENERAL_CONTEXT) : sizeof(WFP_IOCTL_PROVIDER)));
    ASSERT(Length <= MAXULONG - Header);
    Block->Size = Header + Length;
    Block->Count = NT_SUCCESS(Status) ? 1 : 0;
    *Information = Block->Count ? Block->Size : Header;
    ASSERT(*Information <= OutputLength);
    return STATUS_SUCCESS;
}

static
NTSTATUS
WfpReturnCallout(
    _Out_writes_bytes_(OutputLength) PVOID Buffer,
    _In_ ULONG OutputLength,
    _In_ const FWPM_CALLOUT0 *Copy,
    _Out_ PULONG_PTR Information)
{
    const ULONG Header = FIELD_OFFSET(WFP_IOCTL_BLOCK, Data);
    PWFP_IOCTL_BLOCK Block = Buffer;
    WFP_IOCTL_CALLOUT Record;
    ULONG Length;

    if (OutputLength < Header)
        return STATUS_BUFFER_TOO_SMALL;
    Length = WfpMeasureCallout(Copy, &Record);
    if (!Length || Length > MAXULONG - Header)
        return STATUS_INTEGER_OVERFLOW;
    Block->Size = Header + Length;
    Block->Count = 0;
    *Information = Header;
    if (OutputLength < Block->Size)
        return STATUS_SUCCESS;

    WfpPackCallout(Copy, &Record, (PWFP_IOCTL_CALLOUT)Block->Data);
    Block->Count = 1;
    *Information = Block->Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
WfpDeviceControl(
    _In_ PWFP_FILE File,
    _In_ ULONG ControlCode,
    _Inout_ PVOID Buffer,
    _In_ ULONG InputLength,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    PWFP_IOCTL_OBJECT Object = Buffer;
    FWPM_PROVIDER0 Provider;
    FWPM_SUBLAYER0 SubLayer;
    FWPM_CALLOUT0 Callout;
    FWPM_SESSION0 Session;
    WFP_IOCTL_FILTER_QUERY Query;
    WFP_IOCTL_ENUM_PAGE Page;
    PWFP_FILTER_SNAPSHOT Snapshot;
    FWPM_FILTER0 *Copy;
    FWPM_CALLOUT0 *CalloutCopy;
    WFP_IOCTL_CALLOUT_SUBSCRIPTION Subscription;
    WFP_IOCTL_CALLOUT_CHANGE Change;
    ULONG SubscriptionId;
    SIZE_T CopySize;
    NTSTATUS Status;
    UINT64 FilterId;
    UINT32 CalloutId;

    *Information = 0;

    if (ControlCode == IOCTL_WFP_OPEN)
    {
        if (InputLength < sizeof(WFP_IOCTL_OPEN) || File->Session != NULL)
        {
            return STATUS_INVALID_PARAMETER;
        }

        RtlZeroMemory(&Session, sizeof(Session));
        Session.flags = ((PWFP_IOCTL_OPEN)Buffer)->Flags;
        Session.txnWaitTimeoutInMSec = ((PWFP_IOCTL_OPEN)Buffer)->TransactionTimeout;
        return FwpmEngineOpen0(NULL, 0, NULL, &Session, &File->Session);
    }

    if (File->Session == NULL)
    {
        return STATUS_INVALID_HANDLE;
    }

    switch (ControlCode)
    {
        case IOCTL_WFP_TRANSACTION_BEGIN:
            return FwpmTransactionBegin0(File->Session, InputLength >= sizeof(ULONG) ? *(PULONG)Buffer : 0);

        case IOCTL_WFP_TRANSACTION_COMMIT:
            return FwpmTransactionCommit0(File->Session);

        case IOCTL_WFP_TRANSACTION_ABORT:
            return FwpmTransactionAbort0(File->Session);

        case IOCTL_WFP_CONTEXT_ADD:
        {
            UINT64 Id;

            if (OutputLength < sizeof(Id))
                return STATUS_BUFFER_TOO_SMALL;
            if (InputLength >= sizeof(WFP_IOCTL_GENERAL_CONTEXT) &&
                ((PWFP_IOCTL_GENERAL_CONTEXT)Buffer)->Type != FWPM_GENERAL_CONTEXT)
                return STATUS_NOT_SUPPORTED;
            Status = WfpAddGeneralContext(File->Session, Buffer, InputLength, &Id);
            if (NT_SUCCESS(Status))
            {
                *(PUINT64)Buffer = Id;
                *Information = sizeof(Id);
            }
            return Status;
        }

        case IOCTL_WFP_PROVIDER_ADD:
            if (!WfpUnpackProvider(Buffer, InputLength, &Provider))
                return STATUS_INVALID_PARAMETER;
            return FwpmProviderAdd0(File->Session, &Provider, NULL);

        case IOCTL_WFP_PROVIDER_GET:
        case IOCTL_WFP_CONTEXT_GET:
            return WfpQueryProviderObject(File->Session, ControlCode == IOCTL_WFP_CONTEXT_GET, Buffer, InputLength, OutputLength, Information);

        case IOCTL_WFP_CONTEXT_DELETE:
            if (InputLength < sizeof(GUID))
                return STATUS_INVALID_PARAMETER;
            return WfpDeleteGeneralContext(File->Session, Buffer, 0);

        case IOCTL_WFP_FILTER_ENUM_CREATE:
            if (OutputLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            Status = WfpCreateSnapshot(File, Buffer, InputLength, &Page.Id);
            if (NT_SUCCESS(Status))
            {
                *(PULONG)Buffer = Page.Id;
                *Information = sizeof(ULONG);
            }
            return Status;

        case IOCTL_WFP_FILTER_ENUM_PAGE:
            if (InputLength != sizeof(Page))
                return STATUS_INVALID_PARAMETER;
            Page = *(PWFP_IOCTL_ENUM_PAGE)Buffer;
            return WfpReadSnapshot(File, &Page, Buffer, OutputLength, Information);

        case IOCTL_WFP_FILTER_ENUM_DESTROY:
            if (InputLength != sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            Snapshot = WfpFindSnapshot(File, *(PULONG)Buffer);
            if (!Snapshot)
                return STATUS_INVALID_HANDLE;
            RemoveEntryList(&Snapshot->Link);
            ExFreePoolWithTag(Snapshot, WFP_TAG);
            return STATUS_SUCCESS;

        case IOCTL_WFP_FILTER_ADD:
            if (OutputLength < sizeof(UINT64))
            {
                return STATUS_BUFFER_TOO_SMALL;
            }
            Status = WfpAddFilter(File->Session, Buffer, InputLength, &FilterId);
            if (NT_SUCCESS(Status))
            {
                *(PUINT64)Buffer = FilterId;
                *Information = sizeof(UINT64);
            }
            return Status;

        case IOCTL_WFP_FILTER_DELETE_ID:
            if (InputLength < sizeof(UINT64))
            {
                return STATUS_INVALID_PARAMETER;
            }
            return FwpmFilterDeleteById0(File->Session, *(PUINT64)Buffer);

        case IOCTL_WFP_CALLOUT_ADD:
            if (OutputLength < sizeof(UINT32))
            {
                return STATUS_BUFFER_TOO_SMALL;
            }
            if (!WfpUnpackCallout(Buffer, InputLength, &Callout))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Status = FwpmCalloutAdd0(File->Session, &Callout, NULL, &CalloutId);
            if (NT_SUCCESS(Status))
            {
                *(PUINT32)Buffer = CalloutId;
                *Information = sizeof(UINT32);
            }
            return Status;

        case IOCTL_WFP_CALLOUT_GET:
            if (InputLength < sizeof(Query))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Query = *(PWFP_IOCTL_FILTER_QUERY)Buffer;
            Status = Query.ByKey ? FwpmCalloutGetByKey0(File->Session, &Query.Key, &CalloutCopy) :
                                   FwpmCalloutGetById0(File->Session, (UINT32)Query.Id, &CalloutCopy);
            if (NT_SUCCESS(Status))
            {
                Status = WfpReturnCallout(Buffer, OutputLength, CalloutCopy, Information);
                FwpmFreeMemory0((PVOID *)&CalloutCopy);
            }
            return Status;

        case IOCTL_WFP_CALLOUT_SUBSCRIBE:
            if (InputLength != sizeof(Subscription))
                return STATUS_INVALID_PARAMETER;
            if (OutputLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            Subscription = *(PWFP_IOCTL_CALLOUT_SUBSCRIPTION)Buffer;
            Status = WfpSubscribeCallouts(File, &Subscription, &SubscriptionId);
            if (NT_SUCCESS(Status))
            {
                *(PULONG)Buffer = SubscriptionId;
                *Information = sizeof(ULONG);
            }
            return Status;

        case IOCTL_WFP_CALLOUT_UNSUBSCRIBE:
            if (InputLength != sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            return WfpUnsubscribeCallouts(File, *(PULONG)Buffer);

        case IOCTL_WFP_CALLOUT_CHANGE:
            if (InputLength != sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            if (OutputLength < sizeof(Change))
                return STATUS_BUFFER_TOO_SMALL;
            Status = WfpReadCalloutChange(File, *(PULONG)Buffer, &Change);
            if (NT_SUCCESS(Status))
            {
                *(PWFP_IOCTL_CALLOUT_CHANGE)Buffer = Change;
                *Information = sizeof(Change);
            }
            return Status;

        case IOCTL_WFP_CALLOUT_DELETE_ID:
            if (InputLength < sizeof(UINT32))
            {
                return STATUS_INVALID_PARAMETER;
            }
            return FwpmCalloutDeleteById0(File->Session, *(PUINT32)Buffer);

        case IOCTL_WFP_FILTER_GET:
            if (InputLength < sizeof(Query))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Query = *(PWFP_IOCTL_FILTER_QUERY)Buffer;
            Status = WfpQueryFilter(File->Session, Query.ByKey ? &Query.Key : NULL, Query.Id, &Copy, &CopySize);
            if (NT_SUCCESS(Status))
            {
                Status = WfpReturnFilter(Buffer, OutputLength, Copy, Information);
                FwpmFreeMemory0((PVOID *)&Copy);
            }
            return Status;

        default:
            break;
    }

    if (InputLength < sizeof(WFP_IOCTL_OBJECT))
    {
        return STATUS_INVALID_PARAMETER;
    }

    switch (ControlCode)
    {
        case IOCTL_WFP_PROVIDER_DELETE:
            return FwpmProviderDeleteByKey0(File->Session, &Object->Key);

        case IOCTL_WFP_SUBLAYER_ADD:
            RtlZeroMemory(&SubLayer, sizeof(SubLayer));
            SubLayer.subLayerKey = Object->Key;
            SubLayer.flags = Object->Flags;
            SubLayer.weight = Object->Weight;
            SubLayer.providerKey = Object->HasProvider ? &Object->ProviderKey : NULL;
            return FwpmSubLayerAdd0(File->Session, &SubLayer, NULL);

        case IOCTL_WFP_SUBLAYER_DELETE:
            return FwpmSubLayerDeleteByKey0(File->Session, &Object->Key);

        case IOCTL_WFP_CALLOUT_DELETE_KEY:
            return FwpmCalloutDeleteByKey0(File->Session, &Object->Key);

        case IOCTL_WFP_FILTER_DELETE_KEY:
            return FwpmFilterDeleteByKey0(File->Session, &Object->Key);

        default:
            return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static
NTSTATUS
WfpReportServiceState(
    _In_ PWFP_FILE File,
    _In_reads_bytes_(InputLength) const ULONG *State,
    _In_ ULONG InputLength)
{
    if (InputLength < sizeof(*State) || *State >= FWPM_SERVICE_STATE_MAX)
    {
        return STATUS_INVALID_PARAMETER;
    }

    InterlockedExchange(&File->ReportsState, TRUE);
    WfpSetServiceState((FWPM_SERVICE_STATE)*State);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
WfpDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PWFP_FILE File = Stack->FileObject->FsContext;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Information = 0;

    UNREFERENCED_PARAMETER(DeviceObject);

    switch (Stack->MajorFunction)
    {
        case IRP_MJ_CREATE:
            File = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*File), WFP_TAG);
            if (File == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            ExInitializeFastMutex(&File->Lock);
            InitializeListHead(&File->Enumerators);
            File->Session = NULL;
            File->ReportsState = FALSE;
            Stack->FileObject->FsContext = File;
            break;

        case IRP_MJ_CLEANUP:
            KeEnterCriticalRegion();
            ExAcquireFastMutexUnsafe(&File->Lock);
            while (!IsListEmpty(&File->Enumerators))
            {
                PLIST_ENTRY Entry = RemoveHeadList(&File->Enumerators);

                ExFreePoolWithTag(CONTAINING_RECORD(Entry, WFP_FILTER_SNAPSHOT, Link), WFP_TAG);
            }
            while (NT_SUCCESS(WfpUnsubscribeCallouts(File, 0)));
            if (File->Session != NULL)
            {
                FwpmEngineClose0(File->Session);
                File->Session = NULL;
            }
            ExReleaseFastMutexUnsafe(&File->Lock);
            KeLeaveCriticalRegion();
            if (File->ReportsState)
            {
                WfpSetServiceState(FWPM_SERVICE_STOPPED);
            }
            break;

        case IRP_MJ_CLOSE:
            ExFreePoolWithTag(File, WFP_TAG);
            Stack->FileObject->FsContext = NULL;
            break;

        case IRP_MJ_DEVICE_CONTROL:
            if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_WFP_SERVICE_STATE)
            {
                Status = WfpReportServiceState(File,
                                               Irp->AssociatedIrp.SystemBuffer,
                                               Stack->Parameters.DeviceIoControl.InputBufferLength);
                break;
            }
            KeEnterCriticalRegion();
            ExAcquireFastMutexUnsafe(&File->Lock);
            Status = WfpDeviceControl(File,
                                      Stack->Parameters.DeviceIoControl.IoControlCode,
                                      Irp->AssociatedIrp.SystemBuffer,
                                      Stack->Parameters.DeviceIoControl.InputBufferLength,
                                      Stack->Parameters.DeviceIoControl.OutputBufferLength,
                                      &Information);
            ExReleaseFastMutexUnsafe(&File->Lock);
            KeLeaveCriticalRegion();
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

NTSTATUS
WfpCreateDevice(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(WFP_ENGINE_DEVICE_NAME);
    UNICODE_STRING LinkName = RTL_CONSTANT_STRING(WFP_ENGINE_SYMLINK_NAME);
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    Status = IoCreateDeviceSecure(DriverObject,
                                  0,
                                  &DeviceName,
                                  FILE_DEVICE_NETWORK,
                                  FILE_DEVICE_SECURE_OPEN,
                                  FALSE,
                                  &SDDL_DEVOBJ_SYS_ALL_ADM_ALL,
                                  NULL,
                                  &DeviceObject);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Status = IoCreateSymbolicLink(&LinkName, &DeviceName);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(DeviceObject);
        return Status;
    }

    DriverObject->MajorFunction[IRP_MJ_CREATE] = WfpDispatch;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = WfpDispatch;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = WfpDispatch;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = WfpDispatch;
    DeviceObject->Flags |= DO_BUFFERED_IO;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}
