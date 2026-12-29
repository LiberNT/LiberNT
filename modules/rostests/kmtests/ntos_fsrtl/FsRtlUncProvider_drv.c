/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     UNC provider registration with MUP: FsRtlRegisterUncProvider/Ex/Ex2 and the path queries MUP sends
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#include "FsRtlUncProvider.h"

static KMT_MESSAGE_HANDLER TestMessageHandler;
static KMT_IRP_HANDLER TestDeviceControl;
static KMT_IRP_HANDLER TestCreate;
static KMT_IRP_HANDLER TestQueryInformation;
static KMT_IRP_HANDLER TestCleanupClose;

static PDRIVER_OBJECT TestDriverObject;
static PDEVICE_OBJECT UncDevice;
static UNICODE_STRING UncDeviceName = RTL_CONSTANT_STRING(L"\\Device\\KmtUncProvider");

/* What the test device saw: MUP's path queries and the creates rerouted to it */
static volatile LONG QueryCount;
static ULONG LastControlCode;
static BOOLEAN LastHadSecurityContext;
static WCHAR LastQueryPathBuffer[128];
static UNICODE_STRING LastQueryPath = { 0, sizeof(LastQueryPathBuffer), LastQueryPathBuffer };
static WCHAR LastCreatePathBuffer[128];
static UNICODE_STRING LastCreatePath = { 0, sizeof(LastCreatePathBuffer), LastCreatePathBuffer };

static PDEVICE_OBJECT RedirDevice;
static UNICODE_STRING RedirDeviceName = RTL_CONSTANT_STRING(L"\\Device\\KmtUncRedirector");
static PDEVICE_OBJECT LastCreateDevice;
static PDEVICE_OBJECT LastCreateFileDevice;
static volatile LONG QueryInformationCount;
static volatile LONG CleanupCount;
static volatile LONG CloseCount;
static FSRTL_ADVANCED_FCB_HEADER RedirFcb;
static FAST_MUTEX RedirFcbMutex;

/* The share the test device accepts; every other path is refused */
static UNICODE_STRING AcceptedShare = RTL_CONSTANT_STRING(L"\\kmtuncserver\\share");

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    TestDriverObject = DriverObject;
    *DeviceName = L"FsRtlUncProvider";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
}

static
NTSTATUS
TestDeviceControl(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    ULONG ControlCode = IoStackLocation->Parameters.DeviceIoControl.IoControlCode;
    PQUERY_PATH_RESPONSE Response = NULL;
    NTSTATUS Status = STATUS_BAD_NETWORK_NAME;
    UNICODE_STRING Path;

    UNREFERENCED_PARAMETER(DeviceObject);

    RtlInitEmptyUnicodeString(&Path, NULL, 0);
    InterlockedIncrement(&QueryCount);
    LastControlCode = ControlCode;
    LastHadSecurityContext = FALSE;

    if (ControlCode == IOCTL_REDIR_QUERY_PATH_EX)
    {
        PQUERY_PATH_REQUEST_EX Request = IoStackLocation->Parameters.DeviceIoControl.Type3InputBuffer;

        Path = Request->PathName;
        LastHadSecurityContext = (Request->pSecurityContext != NULL);
        Response = Irp->UserBuffer;
    }
    else if (ControlCode == IOCTL_REDIR_QUERY_PATH)
    {
        /* METHOD_NEITHER, as IOCTL_REDIR_QUERY_PATH_EX */
        PQUERY_PATH_REQUEST Request = IoStackLocation->Parameters.DeviceIoControl.Type3InputBuffer;

        ok(Request != NULL, "IOCTL_REDIR_QUERY_PATH without its request\n");
        if (Request != NULL)
        {
            Path.Buffer = Request->FilePathName;
            Path.Length = Path.MaximumLength = (USHORT)Request->PathNameLength;
            LastHadSecurityContext = (Request->SecurityContext != NULL);
        }
        Response = Irp->UserBuffer;
    }
    RtlCopyUnicodeString(&LastQueryPath, &Path);

    Irp->IoStatus.Information = 0;
    if (Response != NULL && RtlPrefixUnicodeString(&AcceptedShare, &Path, TRUE))
    {
        Response->LengthAccepted = AcceptedShare.Length;
        Status = STATUS_SUCCESS;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
TestCreate(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    /* MUP opens the device itself (no name) to register a legacy provider; a rerouted UNC open carries the path */
    if (IoStackLocation->FileObject != NULL && IoStackLocation->FileObject->FileName.Length != 0)
        RtlCopyUnicodeString(&LastCreatePath, &IoStackLocation->FileObject->FileName);
    LastCreateDevice = DeviceObject;
    LastCreateFileDevice = IoStackLocation->FileObject != NULL ? IoStackLocation->FileObject->DeviceObject : NULL;
    if (DeviceObject == RedirDevice && IoStackLocation->FileObject != NULL)
        IoStackLocation->FileObject->FsContext = &RedirFcb;

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = FILE_OPENED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
TestQueryInformation(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (IoStackLocation->Parameters.QueryFile.FileInformationClass == FileBasicInformation)
        InterlockedIncrement(&QueryInformationCount);
    Irp->IoStatus.Information = 0;
    if (IoStackLocation->Parameters.QueryFile.FileInformationClass == FileBasicInformation &&
        IoStackLocation->Parameters.QueryFile.Length >= sizeof(FILE_BASIC_INFORMATION))
    {
        PFILE_BASIC_INFORMATION Info = Irp->AssociatedIrp.SystemBuffer;

        RtlZeroMemory(Info, sizeof(*Info));
        Info->FileAttributes = FILE_ATTRIBUTE_ARCHIVE;
        Irp->IoStatus.Information = sizeof(*Info);
        Status = STATUS_SUCCESS;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
TestCleanupClose(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    if (IoStackLocation->MajorFunction == IRP_MJ_CLEANUP)
        InterlockedIncrement(&CleanupCount);
    else
        InterlockedIncrement(&CloseCount);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
OpenUncPath(
    IN PCWSTR Path)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&Handle,
                          FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                          &Attributes,
                          &IoStatus,
                          NULL,
                          0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    if (NT_SUCCESS(Status))
        ZwClose(Handle);
    return Status;
}

static
BOOLEAN
PathIs(
    IN PCUNICODE_STRING Seen,
    IN PCWSTR Expected)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Expected);
    return RtlEqualUnicodeString(Seen, &String, TRUE);
}

/* The argument checks of the three registration routines: a failure always leaves INVALID_HANDLE_VALUE */
static
VOID
TestParameters(VOID)
{
    FSRTL_UNC_PROVIDER_REGISTRATION Registration;
    UNICODE_STRING Empty = RTL_CONSTANT_STRING(L"");
    HANDLE Handle;
    NTSTATUS Status;

    Handle = NULL;
    Status = FsRtlRegisterUncProviderEx(&Handle, NULL, UncDevice, 0);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Handle, INVALID_HANDLE_VALUE);

    Handle = NULL;
    Status = FsRtlRegisterUncProviderEx(&Handle, &Empty, UncDevice, 0);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Handle, INVALID_HANDLE_VALUE);

    /* the Ex routine needs the provider's device */
    Handle = NULL;
    Status = FsRtlRegisterUncProviderEx(&Handle, &UncDeviceName, NULL, 0);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Handle, INVALID_HANDLE_VALUE);

    /* Ex2 takes version 0x0200 registrations and later only */
    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Size = sizeof(Registration);
    Registration.Version = 0x0101;
    Handle = NULL;
    Status = FsRtlRegisterUncProviderEx2(&UncDeviceName, UncDevice, &Registration, &Handle);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Handle, INVALID_HANDLE_VALUE);

    /* the legacy routine rejects an empty name too */
    Handle = NULL;
    Status = FsRtlRegisterUncProvider(&Handle, &Empty, FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Handle, INVALID_HANDLE_VALUE);

    /* deregistering what no registration returned is harmless */
    FsRtlDeregisterUncProvider(NULL);
    FsRtlDeregisterUncProvider(INVALID_HANDLE_VALUE);
}

/* A provider registered with its device: MUP asks it with IOCTL_REDIR_QUERY_PATH_EX and reroutes the open to it */
static
VOID
TestRegisterEx(VOID)
{
    HANDLE Handle = NULL;
    NTSTATUS Status;
    LONG Before;

    Status = FsRtlRegisterUncProviderEx(&Handle, &UncDeviceName, UncDevice, 0);
    ok_eq_hex(Status, STATUS_OBJECT_TYPE_MISMATCH);
    ok_eq_pointer(Handle, INVALID_HANDLE_VALUE);

    Handle = NULL;
    Status = FsRtlRegisterUncProviderEx(&Handle, &RedirDeviceName, RedirDevice, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Handle != NULL && Handle != INVALID_HANDLE_VALUE, "Handle = %p\n", Handle);
    if (!NT_SUCCESS(Status))
        return;

    Before = QueryCount;
    LastCreatePath.Length = 0;
    Status = OpenUncPath(L"\\??\\UNC\\kmtuncserver\\share\\file.txt");
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(QueryCount > Before, "MUP did not query the provider\n");
    ok_eq_hex(LastControlCode, IOCTL_REDIR_QUERY_PATH_EX);
    ok(PathIs(&LastQueryPath, L"\\kmtuncserver\\share\\file.txt"), "Query path '%wZ'\n", &LastQueryPath);
    ok(LastHadSecurityContext, "The query had no security context\n");
    ok(PathIs(&LastCreatePath, L"\\kmtuncserver\\share\\file.txt"), "Create path '%wZ'\n", &LastCreatePath);

    /* a share the provider refuses fails to open; MUP still asked it */
    Before = QueryCount;
    Status = OpenUncPath(L"\\??\\UNC\\kmtuncserver\\refused\\file.txt");
    ok(!NT_SUCCESS(Status), "Status = 0x%lx\n", Status);
    ok(QueryCount > Before, "MUP did not query the provider\n");
    ok(PathIs(&LastQueryPath, L"\\kmtuncserver\\refused\\file.txt"), "Query path '%wZ'\n", &LastQueryPath);

    /* once deregistered, the provider is not asked any more */
    FsRtlDeregisterUncProvider(Handle);
    Before = QueryCount;
    Status = OpenUncPath(L"\\??\\UNC\\kmtuncserver\\after\\file.txt");
    ok(!NT_SUCCESS(Status), "Status = 0x%lx\n", Status);
    ok_eq_long(QueryCount, Before);
}

static
NTSTATUS
QueryLink(
    IN PCUNICODE_STRING Name,
    OUT PUNICODE_STRING Target)
{
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Handle;
    NTSTATUS Status;

    Target->Length = 0;
    InitializeObjectAttributes(&Attributes, (PUNICODE_STRING)Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenSymbolicLinkObject(&Handle, SYMBOLIC_LINK_QUERY, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwQuerySymbolicLinkObject(Handle, Target, NULL);
    ZwClose(Handle);
    return Status;
}

static
VOID
OpenThroughMup(
    IN PCWSTR Path,
    IN PCWSTR ExpectedCreatePath,
    IN BOOLEAN ExpectQuery,
    IN PDEVICE_OBJECT MupDevice)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    FILE_BASIC_INFORMATION Basic;
    HANDLE Handle;
    NTSTATUS Status;
    LONG Queries, Infos, Cleanups, Closes;

    Queries = QueryCount;
    Infos = QueryInformationCount;
    Cleanups = CleanupCount;
    Closes = CloseCount;
    LastCreatePath.Length = 0;
    LastCreateDevice = NULL;
    LastCreateFileDevice = NULL;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&Handle,
                          FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                          &Attributes,
                          &IoStatus,
                          NULL,
                          0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    ok(Status == STATUS_SUCCESS, "%ls: Status = 0x%lx\n", Path, Status);
    if (!NT_SUCCESS(Status))
        return;

    ok(LastCreateDevice == RedirDevice, "%ls: create went to %p, not %p\n", Path, LastCreateDevice, RedirDevice);
    ok(LastCreateFileDevice == MupDevice, "%ls: file object on %p, not MUP %p\n", Path, LastCreateFileDevice, MupDevice);
    ok(PathIs(&LastCreatePath, ExpectedCreatePath), "%ls: create path '%wZ'\n", Path, &LastCreatePath);
    if (ExpectQuery)
        ok(QueryCount > Queries, "%ls: MUP did not query the provider\n", Path);
    else
        ok_eq_long(QueryCount, Queries);

    Status = ZwQueryInformationFile(Handle, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation);
    ok(Status == STATUS_SUCCESS, "%ls: query Status = 0x%lx\n", Path, Status);
    ok_eq_long(QueryInformationCount, Infos + 1);
    if (NT_SUCCESS(Status))
        ok_eq_hex(Basic.FileAttributes, FILE_ATTRIBUTE_ARCHIVE);

    ZwClose(Handle);
    ok_eq_long(CleanupCount, Cleanups + 1);
    ok_eq_long(CloseCount, Closes + 1);
}

static
VOID
TestRegisterExUnnamed(VOID)
{
    UNICODE_STRING MupName = RTL_CONSTANT_STRING(L"\\Device\\Mup");
    PFILE_OBJECT MupFileObject;
    PDEVICE_OBJECT MupDevice;
    WCHAR TargetBuffer[128];
    UNICODE_STRING Target = { 0, sizeof(TargetBuffer), TargetBuffer };
    HANDLE Handle = NULL;
    NTSTATUS Status;

    Status = IoGetDeviceObjectPointer(&MupName, FILE_READ_ATTRIBUTES, &MupFileObject, &MupDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    MupDevice = MupFileObject->DeviceObject;

    Status = QueryLink(&RedirDeviceName, &Target);
    ok_eq_hex(Status, STATUS_OBJECT_NAME_NOT_FOUND);

    Status = FsRtlRegisterUncProviderEx(&Handle, &RedirDeviceName, RedirDevice, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(MupFileObject);
        return;
    }

    Status = QueryLink(&RedirDeviceName, &Target);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(PathIs(&Target, L"\\Device\\Mup\\;KmtUncRedirector"), "Link target '%wZ'\n", &Target);

    OpenThroughMup(L"\\??\\UNC\\kmtuncserver\\share\\file.txt", L"\\kmtuncserver\\share\\file.txt", TRUE, MupDevice);
    OpenThroughMup(L"\\Device\\KmtUncRedirector\\kmtuncserver\\share\\file.txt", L"\\kmtuncserver\\share\\file.txt", FALSE, MupDevice);
    OpenThroughMup(L"\\Device\\Mup\\;KmtUncRedirector\\kmtuncserver\\share\\file.txt", L"\\kmtuncserver\\share\\file.txt", FALSE, MupDevice);
    OpenThroughMup(L"\\Device\\Mup\\;KmtUncRedirector\\;Z:\\kmtuncserver\\share", L"\\;Z:\\kmtuncserver\\share", FALSE, MupDevice);

    Status = OpenUncPath(L"\\Device\\Mup\\;NoSuchKmtRedirector\\kmtuncserver\\share\\file.txt");
    ok_eq_hex(Status, STATUS_OBJECT_PATH_INVALID);

    FsRtlDeregisterUncProvider(Handle);

    Status = QueryLink(&RedirDeviceName, &Target);
    ok_eq_hex(Status, STATUS_OBJECT_NAME_NOT_FOUND);
    Status = OpenUncPath(L"\\Device\\Mup\\;KmtUncRedirector\\kmtuncserver\\share\\file.txt");
    ok_eq_hex(Status, STATUS_OBJECT_PATH_INVALID);

    ObDereferenceObject(MupFileObject);
}

/* Ex2 with a 0x0200 registration behaves as Ex */
static
VOID
TestRegisterEx2(VOID)
{
    FSRTL_UNC_PROVIDER_REGISTRATION Registration;
    HANDLE Handle = NULL;
    NTSTATUS Status;
    LONG Before;

    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Size = sizeof(Registration);
    Registration.Version = FSRTL_UNC_REGISTRATION_VERSION_0200;
    Status = FsRtlRegisterUncProviderEx2(&UncDeviceName, UncDevice, &Registration, &Handle);
    ok_eq_hex(Status, STATUS_OBJECT_TYPE_MISMATCH);
    ok_eq_pointer(Handle, INVALID_HANDLE_VALUE);

    Handle = NULL;
    Status = FsRtlRegisterUncProviderEx2(&RedirDeviceName, RedirDevice, &Registration, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Before = QueryCount;
    Status = OpenUncPath(L"\\??\\UNC\\kmtuncserver\\ex2\\file.txt");
    ok(QueryCount > Before, "MUP did not query the provider\n");
    ok_eq_hex(LastControlCode, IOCTL_REDIR_QUERY_PATH_EX);
    FsRtlDeregisterUncProvider(Handle);
}

/* The legacy routine: MUP opens the device by name and asks with IOCTL_REDIR_QUERY_PATH */
static
VOID
TestRegisterLegacy(VOID)
{
    HANDLE Handle = NULL;
    NTSTATUS Status;
    LONG Before;

    Status = FsRtlRegisterUncProvider(&Handle, &UncDeviceName, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Handle != NULL && Handle != INVALID_HANDLE_VALUE, "Handle = %p\n", Handle);
    if (!NT_SUCCESS(Status))
        return;

    Before = QueryCount;
    Status = OpenUncPath(L"\\??\\UNC\\kmtuncserver\\legacy\\file.txt");
    ok(QueryCount > Before, "MUP did not query the provider\n");
    ok_eq_hex(LastControlCode, IOCTL_REDIR_QUERY_PATH);
    ok(PathIs(&LastQueryPath, L"\\kmtuncserver\\legacy\\file.txt"), "Query path '%wZ'\n", &LastQueryPath);
    FsRtlDeregisterUncProvider(Handle);
}

/* Two providers registered one after the other, so that MUP asks Ordered[0] before Ordered[1] */
typedef struct _ORDERED_PROVIDER
{
    UNICODE_STRING Name;
    PDEVICE_OBJECT Device;
    HANDLE Handle;
    NTSTATUS Answer;
    LONG Queries;
    LONG EarlyQueries;
    LONG Creates;
} ORDERED_PROVIDER, *PORDERED_PROVIDER;

static ORDERED_PROVIDER Ordered[2] =
{
    { RTL_CONSTANT_STRING(L"\\Device\\KmtUncOrderFirst") },
    { RTL_CONSTANT_STRING(L"\\Device\\KmtUncOrderSecond") }
};
static UNICODE_STRING OrderedServer = RTL_CONSTANT_STRING(L"\\kmtuncorder\\");
static BOOLEAN HoldFirst;
static LONG Rounds;
static PIRP HeldQuery;
static KEVENT QueryHeld;

static
NTSTATUS
AnswerOrderedQuery(
    IN PORDERED_PROVIDER Provider,
    IN PIRP Irp)
{
    NTSTATUS Status = Provider->Answer;

    if (NT_SUCCESS(Status))
        ((PQUERY_PATH_RESPONSE)Irp->UserBuffer)->LengthAccepted = OrderedServer.Length + 2 * sizeof(WCHAR);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
TestOrderedQuery(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    PQUERY_PATH_REQUEST_EX Request = IoStackLocation->Parameters.DeviceIoControl.Type3InputBuffer;
    PORDERED_PROVIDER Provider = &Ordered[DeviceObject == Ordered[1].Device];

    if (IoStackLocation->Parameters.DeviceIoControl.IoControlCode != IOCTL_REDIR_QUERY_PATH_EX ||
        !RtlPrefixUnicodeString(&OrderedServer, &Request->PathName, TRUE))
    {
        Irp->IoStatus.Status = STATUS_BAD_NETWORK_PATH;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_BAD_NETWORK_PATH;
    }

    Provider->Queries++;
    if (HeldQuery != NULL)
        Provider->EarlyQueries++;
    if (HoldFirst && Provider == &Ordered[0])
    {
        IoMarkIrpPending(Irp);
        HeldQuery = Irp;
        KeSetEvent(&QueryHeld, IO_NO_INCREMENT, FALSE);
        return STATUS_PENDING;
    }
    return AnswerOrderedQuery(Provider, Irp);
}

static
NTSTATUS
TestOrderedCreate(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    Ordered[DeviceObject == Ordered[1].Device].Creates++;
    IoStackLocation->FileObject->FsContext = &RedirFcb;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = FILE_OPENED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

/* Windows asks the opened provider for DFS referrals; this answer says that it has none */
static
NTSTATUS
TestOrderedFsControl(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    IN PIO_STACK_LOCATION IoStackLocation)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(IoStackLocation);

    Irp->IoStatus.Status = STATUS_FS_DRIVER_REQUIRED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_FS_DRIVER_REQUIRED;
}

typedef struct _ORDERED_OPEN
{
    PCWSTR Path;
    NTSTATUS Status;
} ORDERED_OPEN, *PORDERED_OPEN;

/* Shares the test's processor and runs above it, so the test goes on only once this open waits */
static
VOID
NTAPI
OrderedOpenThread(
    IN PVOID Context)
{
    PORDERED_OPEN Open = Context;

    KeSetSystemAffinityThread(1);
    KeSetPriorityThread(KeGetCurrentThread(), HIGH_PRIORITY - 1);
    Open->Status = OpenUncPath(Open->Path);
}

static
VOID
CheckOrderedOpen(
    IN PCWSTR Path,
    IN BOOLEAN Hold,
    IN NTSTATUS FirstAnswer,
    IN NTSTATUS SecondAnswer,
    IN NTSTATUS ExpectedStatus,
    IN LONG FirstQueries,
    IN LONG SecondQueries)
{
    ORDERED_OPEN Open = { Path, STATUS_PENDING };
    PVOID Objects[2];
    PKTHREAD Thread;
    NTSTATUS Status;
    PIRP Irp;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Ordered); i++)
        Ordered[i].Queries = Ordered[i].EarlyQueries = Ordered[i].Creates = 0;
    Ordered[0].Answer = FirstAnswer;
    Ordered[1].Answer = SecondAnswer;
    HoldFirst = Hold;

    if (Hold)
    {
        KeSetSystemAffinityThread(1);
        Thread = KmtStartThread(OrderedOpenThread, &Open);
        Objects[0] = &QueryHeld;
        Objects[1] = Thread;
        Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(Objects), Objects, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
        ok(Status == STATUS_WAIT_0, "%ls: the open ended without asking the first provider\n", Path);
        ok(Ordered[1].Queries == 0, "%ls: the second provider was asked before the first answered\n", Path);
        if (Status == STATUS_WAIT_0)
        {
            Irp = HeldQuery;
            HeldQuery = NULL;
            HoldFirst = FALSE;
            AnswerOrderedQuery(&Ordered[0], Irp);
        }
        KmtFinishThread(Thread, NULL);
        KeRevertToUserAffinityThread();
    }
    else
    {
        Open.Status = OpenUncPath(Path);
    }

    ok(Open.Status == ExpectedStatus, "%ls: Status = 0x%lx, expected 0x%lx\n", Path, Open.Status, ExpectedStatus);
    /* With DFS on, as on Windows, MUP goes through the providers a second time */
    Rounds = FirstQueries + SecondQueries != 0 &&
             Ordered[0].Queries + Ordered[1].Queries == 2 * (FirstQueries + SecondQueries) ? 2 : 1;
    ok(Ordered[0].Queries == Rounds * FirstQueries, "%ls: the first provider was asked %ld times, expected %ld\n", Path, Ordered[0].Queries, FirstQueries);
    ok(Ordered[1].Queries == Rounds * SecondQueries, "%ls: the second provider was asked %ld times, expected %ld\n", Path, Ordered[1].Queries, SecondQueries);
    ok_eq_long(Ordered[1].EarlyQueries, 0L);
}

static
VOID
CheckOrderedCreates(
    IN LONG First,
    IN LONG Second)
{
    ok_eq_long(Ordered[0].Creates, Rounds * First);
    ok_eq_long(Ordered[1].Creates, Rounds * Second);
}

static
VOID
TestProviderOrder(VOID)
{
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\a1\\file", FALSE, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, 1, 0);
    CheckOrderedCreates(1, 0);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\a2\\file", FALSE, STATUS_BAD_NETWORK_NAME, STATUS_SUCCESS, STATUS_SUCCESS, 1, 1);
    CheckOrderedCreates(0, 1);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\a3\\file", TRUE, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, 1, 0);
    CheckOrderedCreates(1, 0);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\a4\\file", TRUE, STATUS_BAD_NETWORK_NAME, STATUS_SUCCESS, STATUS_SUCCESS, 1, 1);
    CheckOrderedCreates(0, 1);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\a5\\file", FALSE, STATUS_BAD_NETWORK_PATH, STATUS_BAD_NETWORK_NAME, STATUS_BAD_NETWORK_NAME, 1, 1);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\a6\\file", FALSE, STATUS_BAD_NETWORK_NAME, STATUS_BAD_NETWORK_PATH, STATUS_BAD_NETWORK_NAME, 1, 1);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\a7\\file", TRUE, STATUS_BAD_NETWORK_PATH, STATUS_BAD_NETWORK_NAME, STATUS_BAD_NETWORK_NAME, 1, 1);
    CheckOrderedCreates(0, 0);
}

static
VOID
MoveSystemTime(
    IN LONGLONG Minutes)
{
    LARGE_INTEGER Time;

    KeQuerySystemTime(&Time);
    Time.QuadPart += Minutes * 60 * 1000 * 1000 * 10;
    ok_eq_hex(ZwSetSystemTime(&Time, NULL), STATUS_SUCCESS);
}

/* MUP remembers a claimed prefix, also when the clock is set, and asks again once its provider is gone */
static
VOID
TestRememberedPrefix(VOID)
{
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\b1\\file", FALSE, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, 1, 0);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\b1\\other", FALSE, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, 0, 0);
    CheckOrderedCreates(1, 0);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\b2\\file", FALSE, STATUS_BAD_NETWORK_NAME, STATUS_BAD_NETWORK_NAME, STATUS_BAD_NETWORK_NAME, 1, 1);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\b2\\file", FALSE, STATUS_BAD_NETWORK_NAME, STATUS_BAD_NETWORK_NAME, STATUS_BAD_NETWORK_NAME, 1, 1);

    MoveSystemTime(16);
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\b1\\file", FALSE, STATUS_BAD_NETWORK_NAME, STATUS_SUCCESS, STATUS_SUCCESS, 0, 0);
    CheckOrderedCreates(1, 0);
    MoveSystemTime(-16);

    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\b3\\file", FALSE, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, 1, 0);
    FsRtlDeregisterUncProvider(Ordered[0].Handle);
    Ordered[0].Handle = NULL;
    CheckOrderedOpen(L"\\??\\UNC\\kmtuncorder\\b3\\file", FALSE, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, 0, 1);
    CheckOrderedCreates(0, 1);
}

static
VOID
TestOrderedProviders(VOID)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    KeInitializeEvent(&QueryHeld, SynchronizationEvent, FALSE);
    for (i = 0; i < RTL_NUMBER_OF(Ordered) && NT_SUCCESS(Status); i++)
    {
        Status = IoCreateDevice(TestDriverObject, 0, NULL, FILE_DEVICE_NETWORK_FILE_SYSTEM, FILE_REMOTE_DEVICE, FALSE,
                                &Ordered[i].Device);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;
        Ordered[i].Device->Flags &= ~DO_DEVICE_INITIALIZING;
        KmtRegisterIrpHandler(IRP_MJ_DEVICE_CONTROL, Ordered[i].Device, TestOrderedQuery);
        KmtRegisterIrpHandler(IRP_MJ_CREATE, Ordered[i].Device, TestOrderedCreate);
        KmtRegisterIrpHandler(IRP_MJ_FILE_SYSTEM_CONTROL, Ordered[i].Device, TestOrderedFsControl);
        KmtRegisterIrpHandler(IRP_MJ_CLEANUP, Ordered[i].Device, TestCleanupClose);
        KmtRegisterIrpHandler(IRP_MJ_CLOSE, Ordered[i].Device, TestCleanupClose);
        Status = FsRtlRegisterUncProviderEx(&Ordered[i].Handle, &Ordered[i].Name, Ordered[i].Device, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            Ordered[i].Handle = NULL;
    }

    if (NT_SUCCESS(Status))
    {
        TestProviderOrder();
        TestRememberedPrefix();
    }

    for (i = 0; i < RTL_NUMBER_OF(Ordered); i++)
    {
        if (Ordered[i].Device == NULL)
            continue;
        if (Ordered[i].Handle != NULL)
            FsRtlDeregisterUncProvider(Ordered[i].Handle);
        ok_eq_long(Ordered[i].Device->ReferenceCount, 0L);
        KmtUnregisterIrpHandler(IRP_MJ_CLOSE, Ordered[i].Device, TestCleanupClose);
        KmtUnregisterIrpHandler(IRP_MJ_CLEANUP, Ordered[i].Device, TestCleanupClose);
        KmtUnregisterIrpHandler(IRP_MJ_FILE_SYSTEM_CONTROL, Ordered[i].Device, TestOrderedFsControl);
        KmtUnregisterIrpHandler(IRP_MJ_CREATE, Ordered[i].Device, TestOrderedCreate);
        KmtUnregisterIrpHandler(IRP_MJ_DEVICE_CONTROL, Ordered[i].Device, TestOrderedQuery);
        IoDeleteDevice(Ordered[i].Device);
        Ordered[i].Device = NULL;
    }
}

static
VOID
TestRun(VOID)
{
    NTSTATUS Status;

    Status = IoCreateDevice(TestDriverObject, 0, &UncDeviceName, FILE_DEVICE_NETWORK_FILE_SYSTEM, 0, FALSE,
                            &UncDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    UncDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    KmtRegisterIrpHandler(IRP_MJ_DEVICE_CONTROL, UncDevice, TestDeviceControl);
    KmtRegisterIrpHandler(IRP_MJ_CREATE, UncDevice, TestCreate);

    Status = IoCreateDevice(TestDriverObject, 0, NULL, FILE_DEVICE_NETWORK_FILE_SYSTEM, FILE_REMOTE_DEVICE, FALSE,
                            &RedirDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ExInitializeFastMutex(&RedirFcbMutex);
        RtlZeroMemory(&RedirFcb, sizeof(RedirFcb));
        FsRtlSetupAdvancedHeader(&RedirFcb, &RedirFcbMutex);
        RedirDevice->StackSize = 2;
        RedirDevice->Flags &= ~DO_DEVICE_INITIALIZING;
        KmtRegisterIrpHandler(IRP_MJ_DEVICE_CONTROL, RedirDevice, TestDeviceControl);
        KmtRegisterIrpHandler(IRP_MJ_CREATE, RedirDevice, TestCreate);
        KmtRegisterIrpHandler(IRP_MJ_QUERY_INFORMATION, RedirDevice, TestQueryInformation);
        KmtRegisterIrpHandler(IRP_MJ_CLEANUP, RedirDevice, TestCleanupClose);
        KmtRegisterIrpHandler(IRP_MJ_CLOSE, RedirDevice, TestCleanupClose);

        TestParameters();
        TestRegisterEx();
        TestRegisterEx2();
        TestRegisterLegacy();
        TestRegisterExUnnamed();
        TestOrderedProviders();

        ok_eq_long(RedirDevice->ReferenceCount, 0L);

        KmtUnregisterIrpHandler(IRP_MJ_CLOSE, RedirDevice, TestCleanupClose);
        KmtUnregisterIrpHandler(IRP_MJ_CLEANUP, RedirDevice, TestCleanupClose);
        KmtUnregisterIrpHandler(IRP_MJ_QUERY_INFORMATION, RedirDevice, TestQueryInformation);
        KmtUnregisterIrpHandler(IRP_MJ_CREATE, RedirDevice, TestCreate);
        KmtUnregisterIrpHandler(IRP_MJ_DEVICE_CONTROL, RedirDevice, TestDeviceControl);
        IoDeleteDevice(RedirDevice);
        RedirDevice = NULL;
    }

    /* every registration is gone: nothing may still hold the device (it would keep the driver loaded) */
    ok_eq_long(UncDevice->ReferenceCount, 0L);

    KmtUnregisterIrpHandler(IRP_MJ_CREATE, UncDevice, TestCreate);
    KmtUnregisterIrpHandler(IRP_MJ_DEVICE_CONTROL, UncDevice, TestDeviceControl);
    IoDeleteDevice(UncDevice);
    UncDevice = NULL;
}

static
NTSTATUS
TestMessageHandler(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG ControlCode,
    IN PVOID Buffer OPTIONAL,
    IN SIZE_T InLength,
    IN OUT PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    if (ControlCode == IOCTL_UNCPROVIDER_RUN)
        TestRun();
    return STATUS_SUCCESS;
}
