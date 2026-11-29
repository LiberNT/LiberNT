/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests requests and packets that reach a completion port after its last handle is closed
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <kmt_test.h>
#include "IoCompletionRundown.h"

NTSYSAPI
NTSTATUS
NTAPI
ZwCreateIoCompletion(
    _Out_ PHANDLE IoCompletionHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ULONG NumberOfConcurrentThreads);

NTSYSAPI
NTSTATUS
NTAPI
ZwRemoveIoCompletion(
    _In_ HANDLE IoCompletionHandle,
    _Out_ PVOID *CompletionKey,
    _Out_ PVOID *CompletionContext,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_opt_ PLARGE_INTEGER Timeout);

NTKERNELAPI
NTSTATUS
NTAPI
IoSetIoCompletion(
    _In_ PVOID IoCompletion,
    _In_ PVOID KeyContext,
    _In_ PVOID ApcContext,
    _In_ NTSTATUS IoStatus,
    _In_ ULONG_PTR IoStatusInformation,
    _In_ BOOLEAN Quota);

#define TEST_KEY ((PVOID)(ULONG_PTR)0x1234)
#define TEST_CONTEXT ((PVOID)(ULONG_PTR)0x5678)
#define TEST_INFORMATION 7
#define UNWRITTEN_STATUS ((NTSTATUS)0x1badf00d)

static KMT_IRP_HANDLER TestIrpHandler;
static KMT_MESSAGE_HANDLER TestMessageHandler;
static PDEVICE_OBJECT ProbeDevice;
static PIRP PendingIrp;
static PFILE_OBJECT ClosedFiles[8];
static LONG ClosedCount;

static
VOID
ForgetCloses(VOID)
{
    RtlZeroMemory(ClosedFiles, sizeof(ClosedFiles));
    InterlockedExchange(&ClosedCount, 0);
}

static
BOOLEAN
WaitForClose(
    _In_ PFILE_OBJECT FileObject)
{
    LARGE_INTEGER Interval;
    ULONG Tries;
    LONG Index;

    Interval.QuadPart = -10 * 1000 * 10;
    for (Tries = 0; Tries < 200; Tries++)
    {
        for (Index = 0; Index < min(ClosedCount, (LONG)RTL_NUMBER_OF(ClosedFiles)); Index++)
        {
            if (InterlockedCompareExchangePointer((PVOID volatile *)&ClosedFiles[Index], NULL, NULL) == FileObject)
                return TRUE;
        }
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }
    return FALSE;
}

static
BOOLEAN
ReleaseAndWaitForClose(
    _Inout_ PFILE_OBJECT *FileObject,
    _Inout_ PHANDLE File)
{
    PFILE_OBJECT Object = *FileObject;

    ObDereferenceObject(Object);
    *FileObject = NULL;
    ok_eq_hex(ZwClose(*File), STATUS_SUCCESS);
    *File = NULL;
    return WaitForClose(Object);
}

static
NTSTATUS
OpenProbe(
    _Out_ PHANDLE File,
    _In_ HANDLE Port)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\" IO_COMPLETION_RUNDOWN_DEVICE);
    FILE_COMPLETION_INFORMATION Completion;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(File, GENERIC_READ | GENERIC_WRITE, &Attributes, &Iosb, NULL, 0, 0, FILE_OPEN, 0, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;

    Completion.Port = Port;
    Completion.Key = TEST_KEY;
    Status = ZwSetInformationFile(*File, &Iosb, &Completion, sizeof(Completion), FileCompletionInformation);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        ZwClose(*File);
    return Status;
}

static
NTSTATUS
PendRequest(
    _In_ HANDLE File,
    _Out_ PIO_STATUS_BLOCK Iosb,
    _Out_ PIRP *Irp)
{
    NTSTATUS Status;

    PendingIrp = NULL;
    *Irp = NULL;
    Iosb->Status = UNWRITTEN_STATUS;
    Iosb->Information = 0;
    Status = ZwDeviceIoControlFile(File, NULL, NULL, TEST_CONTEXT, Iosb, IOCTL_IO_COMPLETION_RUNDOWN_PEND, NULL, 0, NULL, 0);
    ok_eq_hex(Status, STATUS_PENDING);
    ok(PendingIrp != NULL, "the request was not pended\n");
    *Irp = PendingIrp;
    PendingIrp = NULL;
    return (Status == STATUS_PENDING && *Irp != NULL) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static
VOID
CompleteAtDispatch(
    _In_ PIRP Irp)
{
    KIRQL OldIrql;

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = TEST_INFORMATION;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    KeLowerIrql(OldIrql);
}

static
VOID
CheckRequest(
    _In_ PCSTR Case,
    _In_ BOOLEAN ClosePort,
    _In_ BOOLEAN Duplicate)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb, Dequeued;
    LARGE_INTEGER Timeout;
    PFILE_OBJECT FileObject = NULL;
    HANDLE Port = NULL, Waiter = NULL, File = NULL;
    PVOID Key = NULL, Context = NULL;
    PIRP Irp;
    NTSTATUS Status;

    ForgetCloses();

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, &Attributes, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Waiter = Port;
    if (Duplicate)
    {
        Status = ZwDuplicateObject(ZwCurrentProcess(), Port, ZwCurrentProcess(), &Waiter, 0, OBJ_KERNEL_HANDLE,
                                   DUPLICATE_SAME_ACCESS);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }

    if (!NT_SUCCESS(OpenProbe(&File, Port)))
        goto Cleanup;
    Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (FileObject == NULL)
        goto Cleanup;

    if (!NT_SUCCESS(PendRequest(File, &Iosb, &Irp)))
        goto Cleanup;

    if (ClosePort)
    {
        if (Waiter == Port)
            Waiter = NULL;
        ok_eq_hex(ZwClose(Port), STATUS_SUCCESS);
        Port = NULL;
    }
    CompleteAtDispatch(Irp);

    if (Port != NULL || Duplicate)
    {
        Timeout.QuadPart = -10 * 1000 * 1000;
        Dequeued.Status = UNWRITTEN_STATUS;
        Status = ZwRemoveIoCompletion(Waiter, &Key, &Context, &Dequeued, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_pointer(Key, TEST_KEY);
        ok_eq_pointer(Context, TEST_CONTEXT);
        ok_eq_hex(Dequeued.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Dequeued.Information, TEST_INFORMATION);
        ok_eq_hex(Iosb.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Iosb.Information, TEST_INFORMATION);
        ok_eq_long(KeReadStateEvent(&FileObject->Event), 1);
    }
    else
    {
        Timeout.QuadPart = -200 * 1000 * 10;
        KeDelayExecutionThread(KernelMode, FALSE, &Timeout);
        ok(Iosb.Status == UNWRITTEN_STATUS, "%s: the status block was written with 0x%lx\n", Case, Iosb.Status);
        ok_eq_long(KeReadStateEvent(&FileObject->Event), 0);
    }

    ok(ReleaseAndWaitForClose(&FileObject, &File), "%s: the completed request still holds the file object\n", Case);

Cleanup:
    if (FileObject != NULL)
        ObDereferenceObject(FileObject);
    if (File != NULL)
        ZwClose(File);
    if (Waiter != NULL && Waiter != Port)
        ZwClose(Waiter);
    if (Port != NULL)
        ZwClose(Port);
}

static
VOID
CheckRejectedHandoff(
    _In_ PCSTR Case,
    _In_ BOOLEAN WaitBetween)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb[2];
    PFILE_OBJECT FileObject[2] = { NULL, NULL };
    HANDLE Port = NULL, File[2] = { NULL, NULL };
    PIRP Irp[2] = { NULL, NULL };
    NTSTATUS Status;
    ULONG Index;

    ForgetCloses();
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, &Attributes, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    for (Index = 0; Index < 2; Index++)
    {
        if (!NT_SUCCESS(OpenProbe(&File[Index], Port)))
            goto Cleanup;
        Status = ObReferenceObjectByHandle(File[Index], 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject[Index], NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status) || !NT_SUCCESS(PendRequest(File[Index], &Iosb[Index], &Irp[Index])))
            goto Cleanup;
    }

    ok_eq_hex(ZwClose(Port), STATUS_SUCCESS);
    Port = NULL;

    CompleteAtDispatch(Irp[0]);
    Irp[0] = NULL;
    if (WaitBetween)
    {
        ok(ReleaseAndWaitForClose(&FileObject[0], &File[0]), "%s: the first rejected request still holds its file\n", Case);
    }
    CompleteAtDispatch(Irp[1]);
    Irp[1] = NULL;

    for (Index = 0; Index < 2; Index++)
    {
        if (FileObject[Index] == NULL)
            continue;
        ok(Iosb[Index].Status == UNWRITTEN_STATUS, "%s: status block %lu was written with 0x%lx\n", Case, Index,
           Iosb[Index].Status);
        ok(ReleaseAndWaitForClose(&FileObject[Index], &File[Index]), "%s: rejected request %lu still holds its file\n",
           Case, Index);
    }

Cleanup:
    for (Index = 0; Index < 2; Index++)
    {
        if (Irp[Index] != NULL)
            CompleteAtDispatch(Irp[Index]);
        if (FileObject[Index] != NULL)
            ObDereferenceObject(FileObject[Index]);
        if (File[Index] != NULL)
            ZwClose(File[Index]);
    }
    if (Port != NULL)
        ZwClose(Port);
}

static
VOID
CheckPacket(
    _In_ BOOLEAN ClosePort)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Dequeued;
    LARGE_INTEGER Timeout;
    PVOID Object = NULL, Key = NULL, Context = NULL;
    HANDLE Port;
    KIRQL OldIrql;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, &Attributes, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ObReferenceObjectByHandle(Port, 0, NULL, KernelMode, &Object, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Port);
        return;
    }
    if (ClosePort)
    {
        ZwClose(Port);
        Port = NULL;
    }

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Status = IoSetIoCompletion(Object, TEST_KEY, TEST_CONTEXT, STATUS_SUCCESS, TEST_INFORMATION, TRUE);
    KeLowerIrql(OldIrql);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(KeReadStateQueue(Object), ClosePort ? 0 : 1);

    if (Port != NULL)
    {
        Timeout.QuadPart = -10 * 1000 * 1000;
        Status = ZwRemoveIoCompletion(Port, &Key, &Context, &Dequeued, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_pointer(Key, TEST_KEY);
        ok_eq_pointer(Context, TEST_CONTEXT);
        ok_eq_hex(Dequeued.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Dequeued.Information, TEST_INFORMATION);
        ZwClose(Port);
    }
    ObDereferenceObject(Object);
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    UNICODE_STRING ProbeName = RTL_CONSTANT_STRING(L"\\Device\\" IO_COMPLETION_RUNDOWN_DEVICE);
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    *DeviceName = L"IoCompletionRundown";

    Status = IoCreateDevice(DriverObject, 0, &ProbeName, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &ProbeDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return Status;
    ProbeDevice->Flags &= ~DO_DEVICE_INITIALIZING;

    Status = KmtRegisterIrpHandler(IRP_MJ_CLOSE, ProbeDevice, TestIrpHandler);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        Status = KmtRegisterIrpHandler(IRP_MJ_DEVICE_CONTROL, ProbeDevice, TestIrpHandler);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(ProbeDevice);
        ProbeDevice = NULL;
        return Status;
    }

    Status = KmtRegisterMessageHandler(IO_COMPLETION_RUNDOWN_RUN, NULL, TestMessageHandler);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        KmtUnregisterIrpHandler(IRP_MJ_DEVICE_CONTROL, ProbeDevice, TestIrpHandler);
        KmtUnregisterIrpHandler(IRP_MJ_CLOSE, ProbeDevice, TestIrpHandler);
        IoDeleteDevice(ProbeDevice);
        ProbeDevice = NULL;
    }

    return Status;
}

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_opt_ PVOID Buffer,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    ok_irql(PASSIVE_LEVEL);
    if (ControlCode != IO_COMPLETION_RUNDOWN_RUN)
        return STATUS_INVALID_DEVICE_REQUEST;

    CheckRequest("open port", FALSE, FALSE);
    CheckRequest("duplicate port handle", TRUE, TRUE);
    CheckRequest("closed port", TRUE, FALSE);
    CheckRejectedHandoff("back-to-back rejections", FALSE);
    CheckRejectedHandoff("rejection after the first rejected file closed", TRUE);
    CheckPacket(FALSE);
    CheckPacket(TRUE);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    if (ProbeDevice != NULL)
    {
        KmtUnregisterMessageHandler(IO_COMPLETION_RUNDOWN_RUN, NULL, TestMessageHandler);
        KmtUnregisterIrpHandler(IRP_MJ_DEVICE_CONTROL, ProbeDevice, TestIrpHandler);
        KmtUnregisterIrpHandler(IRP_MJ_CLOSE, ProbeDevice, TestIrpHandler);
        IoDeleteDevice(ProbeDevice);
        ProbeDevice = NULL;
    }
}

static
NTSTATUS
TestIrpHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStackLocation)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    if (IoStackLocation->MajorFunction == IRP_MJ_CLOSE)
    {
        LONG Index = InterlockedIncrement(&ClosedCount) - 1;

        if (Index < (LONG)RTL_NUMBER_OF(ClosedFiles))
            InterlockedExchangePointer((PVOID volatile *)&ClosedFiles[Index], IoStackLocation->FileObject);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    }

    if (IoStackLocation->Parameters.DeviceIoControl.IoControlCode == IOCTL_IO_COMPLETION_RUNDOWN_PEND &&
        PendingIrp == NULL)
    {
        IoMarkIrpPending(Irp);
        PendingIrp = Irp;
        return STATUS_PENDING;
    }

    Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_INVALID_DEVICE_REQUEST;
}
