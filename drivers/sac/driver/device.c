/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and teardown of the console device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"
#include <ndk/obfuncs.h>

#define POLL_MILLISECONDS 4
#define REQUEST_STACK_SIZE 16

static
VOID
NTAPI
RunWorker(
    _In_ PVOID Context)
{
    ConMgrWorkerProcessEvents(Context);
}

static
VOID
StopWorker(
    _Inout_ PSAC_DEVICE_EXTENSION Extension)
{
    HANDLE Thread = Extension->WorkerThreadHandle;

    Extension->WorkerThreadHandle = NULL;
    Extension->RundownInProgress = TRUE;
    KeSetEvent(&Extension->Event, Extension->PriorityBoost, FALSE);

    ZwWaitForSingleObject(Thread, FALSE, NULL);
    ZwClose(Thread);
}

static
NTSTATUS
StartWorker(
    _Inout_ PSAC_DEVICE_EXTENSION Extension)
{
    KPRIORITY Priority = HIGH_PRIORITY;
    HANDLE Thread;
    NTSTATUS Status;

    Extension->RundownInProgress = FALSE;
    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, RunWorker, Extension);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension->WorkerThreadHandle = Thread;
    Status = ZwSetInformationThread(Thread, ThreadPriority, &Priority, sizeof(Priority));
    if (!NT_SUCCESS(Status))
        StopWorker(Extension);

    return Status;
}

static
NTSTATUS
EnableTerminal(
    _In_ BOOLEAN Enable)
{
    return HeadlessDispatch(HeadlessCmdEnableTerminal, &Enable, sizeof(Enable), NULL, NULL);
}

static
NTSTATUS
ProtectDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PSID SystemSid = SeExports->SeLocalSystemSid;
    SECURITY_DESCRIPTOR SecurityDescriptor;
    NTSTATUS Status;
    ULONG Size;
    PACL Dacl;

    Size = sizeof(*Dacl) + FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + RtlLengthSid(SystemSid);
    Dacl = SacAllocatePool(Size, GLOBAL_BLOCK_TAG);
    if (!Dacl)
        return STATUS_NO_MEMORY;

    Status = RtlCreateAcl(Dacl, Size, ACL_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAce(Dacl, ACL_REVISION, GENERIC_READ | GENERIC_WRITE, SystemSid);

    if (NT_SUCCESS(Status))
        Status = RtlCreateSecurityDescriptor(&SecurityDescriptor, SECURITY_DESCRIPTOR_REVISION);

    if (NT_SUCCESS(Status))
        Status = RtlSetDaclSecurityDescriptor(&SecurityDescriptor, TRUE, Dacl, FALSE);

    if (NT_SUCCESS(Status))
        Status = ObSetSecurityObjectByPointer(DeviceObject, DACL_SECURITY_INFORMATION, &SecurityDescriptor);

    SacFreePool(Dacl);
    return Status;
}

static
VOID
SendMachineInformation(VOID)
{
    PWCHAR Description;

    if (NT_SUCCESS(TranslateMachineInformationXML(&Description, NULL)))
    {
        UTF8EncodeAndSend(L"<?xml version=\"1.0\"?>\r\n");
        UTF8EncodeAndSend(Description);
        SacFreePool(Description);
    }
}

static
NTSTATUS
StartConsole(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PSAC_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    Status = ProtectDevice(DeviceObject);
    if (NT_SUCCESS(Status))
        Status = StartWorker(Extension);

    if (!NT_SUCCESS(Status))
        return Status;

    SendMachineInformation();

    Status = ConMgrInitialize();
    if (!NT_SUCCESS(Status))
        StopWorker(Extension);

    return Status;
}

/* TODO: poll every 5 ms only while characters arrive, and once a second after 5 seconds without any */
static
VOID
StartPolling(
    _Inout_ PSAC_DEVICE_EXTENSION Extension)
{
    LARGE_INTEGER FirstPoll = { .QuadPart = -10000LL * POLL_MILLISECONDS };

    KeSetTimerEx(&Extension->Timer, FirstPoll, POLL_MILLISECONDS, &Extension->Dpc);
}

BOOLEAN
NTAPI
InitializeDeviceData(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PSAC_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    if (Extension->Initialized)
        return TRUE;

    SetFlag(DeviceObject->Flags, DO_DIRECT_IO);
    DeviceObject->StackSize = REQUEST_STACK_SIZE;

    Extension->Process = IoGetCurrentProcess();
    Extension->DeviceObject = DeviceObject;
    Extension->PriorityBoost = IO_SERIAL_INCREMENT;
    KeInitializeEvent(&Extension->Event, SynchronizationEvent, FALSE);
    KeInitializeDpc(&Extension->Dpc, TimerDpcRoutine, Extension);
    KeInitializeTimer(&Extension->Timer);

    if (!NT_SUCCESS(EnableTerminal(TRUE)))
        return FALSE;

    Status = StartConsole(DeviceObject);
    if (!NT_SUCCESS(Status))
    {
        SAC_DBG(SAC_DBG_INIT, "unable to start the console: %X\n", Status);
        EnableTerminal(FALSE);
        return FALSE;
    }

    StartPolling(Extension);
    Extension->Initialized = TRUE;
    return TRUE;
}

VOID
NTAPI
FreeDeviceData(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PSAC_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;

    if (!Extension->Initialized)
        return;

    Extension->Initialized = FALSE;
    IoUnregisterShutdownNotification(DeviceObject);

    /* The timer routine wakes the worker, so it has to be over before the worker is */
    KeCancelTimer(&Extension->Timer);
    KeFlushQueuedDpcs();
    StopWorker(Extension);
}
