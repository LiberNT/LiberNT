/*
 * PROJECT:     LiberNT Multiple UNC Provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finds the UNC provider of a path and sends the create to it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mup.h"

#define MUP_PREFIX_LIFETIME (15ULL * 60 * 10000000)

typedef struct _MUP_KNOWN_PREFIX
{
    UNICODE_PREFIX_TABLE_ENTRY TableEntry;
    LIST_ENTRY Links;
    ULONGLONG Expires;
    PMUP_PROVIDER Provider;
    UNICODE_STRING Name;
    WCHAR Buffer[ANYSIZE_ARRAY];
} MUP_KNOWN_PREFIX, *PMUP_KNOWN_PREFIX;

typedef struct _MUP_PATH_QUERY
{
    KEVENT Completed;
    QUERY_PATH_RESPONSE Response;
    QUERY_PATH_REQUEST_EX RequestEx;
    QUERY_PATH_REQUEST Request;
} MUP_PATH_QUERY, *PMUP_PATH_QUERY;

static ERESOURCE MupPrefixLock;
static UNICODE_PREFIX_TABLE MupPrefixTable;
static LIST_ENTRY MupPrefixList;
static ULONG MupPrefixGeneration;

CODE_SEG("INIT")
VOID
MupInitializeRedirection(VOID)
{
    ExInitializeResourceLite(&MupPrefixLock);
    RtlInitializeUnicodePrefix(&MupPrefixTable);
    InitializeListHead(&MupPrefixList);
}

static
VOID
MupForgetPrefix(PMUP_KNOWN_PREFIX Prefix)
{
    RtlRemoveUnicodePrefix(&MupPrefixTable, &Prefix->TableEntry);
    RemoveEntryList(&Prefix->Links);
    MupReleaseProvider(Prefix->Provider);
    ExFreePoolWithTag(Prefix, TAG_MUP);
}

static
VOID
MupForgetOldPrefixes(VOID)
{
    PMUP_KNOWN_PREFIX Prefix;

    while (!IsListEmpty(&MupPrefixList))
    {
        Prefix = CONTAINING_RECORD(MupPrefixList.Flink, MUP_KNOWN_PREFIX, Links);
        if (Prefix->Expires > KeQueryInterruptTime())
        {
            break;
        }
        MupForgetPrefix(Prefix);
    }
}

VOID
MupInvalidatePrefixTable(VOID)
{
    ExEnterCriticalRegionAndAcquireResourceExclusive(&MupPrefixLock);
    ++MupPrefixGeneration;
    while (!IsListEmpty(&MupPrefixList))
    {
        MupForgetPrefix(CONTAINING_RECORD(MupPrefixList.Flink, MUP_KNOWN_PREFIX, Links));
    }
    ExReleaseResourceAndLeaveCriticalRegion(&MupPrefixLock);
}

static
PMUP_PROVIDER
MupFindKnownProvider(PUNICODE_STRING Name,
                     PULONG Generation)
{
    PUNICODE_PREFIX_TABLE_ENTRY TableEntry;
    PMUP_PROVIDER Provider = NULL;

    ExEnterCriticalRegionAndAcquireResourceExclusive(&MupPrefixLock);
    *Generation = MupPrefixGeneration;
    MupForgetOldPrefixes();
    TableEntry = RtlFindUnicodePrefix(&MupPrefixTable, Name, 1);
    if (TableEntry != NULL)
    {
        Provider = CONTAINING_RECORD(TableEntry, MUP_KNOWN_PREFIX, TableEntry)->Provider;
        InterlockedIncrement(&Provider->References);
    }
    ExReleaseResourceAndLeaveCriticalRegion(&MupPrefixLock);

    return Provider;
}

static
VOID
MupRememberPrefix(PUNICODE_STRING Name,
                  ULONG LengthAccepted,
                  PMUP_PROVIDER Provider,
                  ULONG Generation)
{
    PMUP_KNOWN_PREFIX Prefix;

    if (LengthAccepted > Name->Length)
    {
        return;
    }

    Prefix = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(MUP_KNOWN_PREFIX, Buffer) + LengthAccepted, TAG_MUP);
    if (Prefix == NULL)
    {
        return;
    }

    Prefix->Provider = Provider;
    Prefix->Expires = KeQueryInterruptTime() + MUP_PREFIX_LIFETIME;
    Prefix->Name.Buffer = Prefix->Buffer;
    Prefix->Name.Length = (USHORT)LengthAccepted;
    Prefix->Name.MaximumLength = (USHORT)LengthAccepted;
    RtlCopyMemory(Prefix->Buffer, Name->Buffer, LengthAccepted);

    ExEnterCriticalRegionAndAcquireResourceExclusive(&MupPrefixLock);
    if (Generation == MupPrefixGeneration &&
        RtlInsertUnicodePrefix(&MupPrefixTable, &Prefix->Name, &Prefix->TableEntry))
    {
        InterlockedIncrement(&Provider->References);
        InsertTailList(&MupPrefixList, &Prefix->Links);
        Prefix = NULL;
    }
    ExReleaseResourceAndLeaveCriticalRegion(&MupPrefixLock);

    if (Prefix != NULL)
    {
        ExFreePoolWithTag(Prefix, TAG_MUP);
    }
}

static
NTSTATUS
NTAPI
MupQueryCompleted(PDEVICE_OBJECT DeviceObject,
                  PIRP Irp,
                  PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
MupQueryProvider(PMUP_PATH_QUERY Query,
                 PMUP_PROVIDER Provider,
                 PIRP Irp,
                 PUNICODE_STRING Name,
                 PIO_SECURITY_CONTEXT SecurityContext,
                 PULONG LengthAccepted,
                 PBOOLEAN Stop)
{
    PFILE_OBJECT ProviderFile = Provider->FileObject;
    BOOLEAN Extended = (ProviderFile == NULL);
    PDEVICE_OBJECT DeviceObject = Extended ? Provider->DeviceObject : IoGetRelatedDeviceObject(ProviderFile);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PQUERY_PATH_RESPONSE Response;
    PIRP QueryIrp;
    NTSTATUS Status;

    QueryIrp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (QueryIrp == NULL)
    {
        *Stop = TRUE;
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlCopyMemory(Query->Request.FilePathName, Name->Buffer, Name->Length);
    if (Extended)
    {
        RtlZeroMemory(&Query->RequestEx, sizeof(Query->RequestEx));
        Query->RequestEx.pSecurityContext = SecurityContext;
        Query->RequestEx.EaLength = Stack->Parameters.Create.EaLength;
        Query->RequestEx.pEaBuffer = Query->RequestEx.EaLength != 0 ? Irp->AssociatedIrp.SystemBuffer : NULL;
        Query->RequestEx.PathName.Buffer = Query->Request.FilePathName;
        Query->RequestEx.PathName.Length = Name->Length;
        Query->RequestEx.PathName.MaximumLength = Name->Length;
        /* TODO: the domain service name (FSRTL_UNC_PROVIDER_FLAGS_DOMAIN_SVC_AWARE providers), the create's ECP list
         * and its silo */
        Response = &Query->Response;
    }
    else
    {
        Query->Request.PathNameLength = Name->Length;
        Query->Request.SecurityContext = SecurityContext;
        Response = (PQUERY_PATH_RESPONSE)&Query->Request;
    }

    KeInitializeEvent(&Query->Completed, NotificationEvent, FALSE);
    QueryIrp->RequestorMode = KernelMode;
    QueryIrp->UserBuffer = Response;
    QueryIrp->Tail.Overlay.Thread = PsGetCurrentThread();
    QueryIrp->Tail.Overlay.OriginalFileObject = ProviderFile;
    IoSetCompletionRoutine(QueryIrp, MupQueryCompleted, &Query->Completed, TRUE, TRUE, TRUE);

    Stack = IoGetNextIrpStackLocation(QueryIrp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->DeviceObject = DeviceObject;
    Stack->FileObject = ProviderFile;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(QUERY_PATH_RESPONSE);
    if (Extended)
    {
        Response->LengthAccepted = 0;
        Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_REDIR_QUERY_PATH_EX;
        Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(QUERY_PATH_REQUEST_EX);
        Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Query->RequestEx;
    }
    else
    {
        Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_REDIR_QUERY_PATH;
        Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(QUERY_PATH_REQUEST) + Name->Length;
        Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Query->Request;
    }

    Status = IoCallDriver(DeviceObject, QueryIrp);
    if (Status == STATUS_PENDING &&
        !NT_SUCCESS(FsRtlCancellableWaitForSingleObject(&Query->Completed, NULL, Irp)))
    {
        *Stop = TRUE;
        IoCancelIrp(QueryIrp);
        KeWaitForSingleObject(&Query->Completed, Executive, KernelMode, FALSE, NULL);
    }

    Status = QueryIrp->IoStatus.Status;
    IoFreeIrp(QueryIrp);

    *LengthAccepted = Response->LengthAccepted;
    if (NT_SUCCESS(Status) && *LengthAccepted == 0)
    {
        Status = STATUS_UNSUCCESSFUL;
    }

    return Status;
}

static
NTSTATUS
MupMoreCriticalError(NTSTATUS First,
                     NTSTATUS Second)
{
    static const NTSTATUS Order[] =
    {
        STATUS_UNSUCCESSFUL,
        STATUS_INVALID_PARAMETER,
        STATUS_REDIRECTOR_NOT_STARTED,
        STATUS_BAD_NETWORK_PATH
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Order); ++i)
    {
        if (First == Order[i])
        {
            return Second;
        }
        if (Second == Order[i])
        {
            return First;
        }
    }

    return Second;
}

static
NTSTATUS
MupFindProvider(PIRP Irp,
                PUNICODE_STRING Name,
                PIO_SECURITY_CONTEXT SecurityContext,
                ULONG Generation,
                PMUP_PROVIDER *FoundProvider)
{
    NTSTATUS Status = STATUS_BAD_NETWORK_PATH, QueryStatus;
    BOOLEAN Asked = FALSE, Stop = FALSE;
    PMUP_PROVIDER Provider = NULL;
    PMUP_PATH_QUERY Query;
    ULONG LengthAccepted;

    Query = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(MUP_PATH_QUERY) + Name->Length, TAG_MUP);
    if (Query == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    while (!Stop && (Provider = MupAcquireNextProvider(Provider)) != NULL)
    {
        QueryStatus = MupQueryProvider(Query, Provider, Irp, Name, SecurityContext, &LengthAccepted, &Stop);
        if (NT_SUCCESS(QueryStatus))
        {
            MupRememberPrefix(Name, LengthAccepted, Provider, Generation);
            ExFreePoolWithTag(Query, TAG_MUP);
            *FoundProvider = Provider;
            return QueryStatus;
        }

        Status = (Asked && !Stop) ? MupMoreCriticalError(Status, QueryStatus) : QueryStatus;
        Asked = TRUE;
    }

    if (Provider != NULL)
    {
        MupReleaseProvider(Provider);
    }

    ExFreePoolWithTag(Query, TAG_MUP);
    return Status;
}

static
NTSTATUS
MupReroute(PFILE_OBJECT FileObject,
           PCUNICODE_STRING DeviceName)
{
    ULONG Length = DeviceName->Length + FileObject->FileName.Length;
    PUCHAR Path;

    if (Length > MAXUSHORT)
    {
        return STATUS_NAME_TOO_LONG;
    }

    Path = ExAllocatePoolWithTag(PagedPool, Length, TAG_MUP);
    if (Path == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlCopyMemory(Path, DeviceName->Buffer, DeviceName->Length);
    RtlCopyMemory(Path + DeviceName->Length, FileObject->FileName.Buffer, FileObject->FileName.Length);
    ExFreePoolWithTag(FileObject->FileName.Buffer, 0);
    FileObject->FileName.Buffer = (PWSTR)Path;
    FileObject->FileName.Length = (USHORT)Length;
    FileObject->FileName.MaximumLength = (USHORT)Length;

    return STATUS_REPARSE;
}

static
BOOLEAN
MupIsMailslotName(PCUNICODE_STRING Name)
{
    static const UNICODE_STRING Mailslot = RTL_CONSTANT_STRING(L"Mailslot");
    USHORT Server = 1, Share, End, Count = Name->Length / sizeof(WCHAR);
    UNICODE_STRING ShareName;

    for (Share = Server; Share < Count && Name->Buffer[Share] != L'\\'; ++Share);
    if (Share == Server || Share >= Count)
    {
        return FALSE;
    }

    ++Share;
    for (End = Share; End < Count && Name->Buffer[End] != L'\\'; ++End);

    ShareName.Buffer = &Name->Buffer[Share];
    ShareName.Length = (End - Share) * sizeof(WCHAR);
    ShareName.MaximumLength = ShareName.Length;
    return RtlEqualUnicodeString(&ShareName, &Mailslot, TRUE);
}

static
NTSTATUS
MupRedirect(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PUNICODE_STRING FileName = &Stack->FileObject->FileName;
    PMUP_PROVIDER Provider;
    ULONG Generation;
    NTSTATUS Status;

    if (FileName->Length == sizeof(WCHAR) && FileName->Buffer[0] == L'\\')
    {
        return STATUS_OBJECT_NAME_INVALID;
    }

    if (Stack->MajorFunction == IRP_MJ_CREATE && MupIsMailslotName(FileName))
    {
        Provider = MupAcquireMailslotProvider();
        if (Provider == NULL)
        {
            return STATUS_UNSUCCESSFUL;
        }
    }
    else
    {
        /* TODO: DFS referrals */
        Provider = MupFindKnownProvider(FileName, &Generation);
        if (Provider == NULL)
        {
            Status = MupFindProvider(Irp, FileName, Stack->Parameters.Create.SecurityContext, Generation, &Provider);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
        }
    }

    Status = MupReroute(Stack->FileObject, &Provider->DeviceName);
    MupReleaseProvider(Provider);
    return Status;
}

NTSTATUS
MupRedirectCreate(PIRP Irp)
{
    NTSTATUS Status;

    PAGED_CODE();

    Status = MupRedirect(Irp);
    return MupCompleteRequest(Irp, Status, (Status == STATUS_REPARSE) ? IO_REPARSE : 0);
}
