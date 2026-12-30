/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and teardown of the console device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"
#include <ndk/obfuncs.h>

static
VOID
NTAPI
WorkerThreadStartUp(
    _In_ PVOID Context)
{
    ConMgrWorkerProcessEvents(Context);
}

static
VOID
StopWorkerThread(
    _In_ PSAC_DEVICE_EXTENSION DeviceExtension)
{
    DeviceExtension->RundownInProgress = TRUE;
    KeSetEvent(&DeviceExtension->Event, DeviceExtension->PriorityBoost, FALSE);

    ZwWaitForSingleObject(DeviceExtension->WorkerThreadHandle, FALSE, NULL);
    ZwClose(DeviceExtension->WorkerThreadHandle);
    DeviceExtension->WorkerThreadHandle = NULL;
}

static
NTSTATUS
StartWorkerThread(
    _In_ PSAC_DEVICE_EXTENSION DeviceExtension)
{
    KPRIORITY Priority = HIGH_PRIORITY;
    NTSTATUS Status;

    Status = PsCreateSystemThread(&DeviceExtension->WorkerThreadHandle,
                                  THREAD_ALL_ACCESS,
                                  NULL,
                                  NULL,
                                  NULL,
                                  WorkerThreadStartUp,
                                  DeviceExtension);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwSetInformationThread(DeviceExtension->WorkerThreadHandle,
                                    ThreadPriority,
                                    &Priority,
                                    sizeof(Priority));
    if (!NT_SUCCESS(Status))
        StopWorkerThread(DeviceExtension);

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
    PWCHAR Message;
    NTSTATUS Status;

    Status = TranslateMachineInformationXML(&Message, NULL);
    if (!NT_SUCCESS(Status))
        return;

    UTF8EncodeAndSend(L"<?xml version=\"1.0\"?>\r\n");
    UTF8EncodeAndSend(Message);
    SacFreePool(Message);
}

BOOLEAN
NTAPI
InitializeDeviceData(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PSAC_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
    LARGE_INTEGER DueTime;
    NTSTATUS Status;

    PAGED_CODE();

    if (DeviceExtension->Initialized)
        return TRUE;

    DeviceObject->Flags |= DO_DIRECT_IO;
    DeviceObject->StackSize = 16;

    DeviceExtension->DeviceObject = DeviceObject;
    DeviceExtension->PriorityBoost = IO_SERIAL_INCREMENT;
    DeviceExtension->RundownInProgress = FALSE;

    KeInitializeTimer(&DeviceExtension->Timer);
    KeInitializeDpc(&DeviceExtension->Dpc, TimerDpcRoutine, DeviceExtension);
    KeInitializeSpinLock(&DeviceExtension->Lock);
    KeInitializeEvent(&DeviceExtension->Event, SynchronizationEvent, FALSE);
    InitializeListHead(&DeviceExtension->List);

    Status = EnableTerminal(TRUE);
    if (!NT_SUCCESS(Status))
        return FALSE;

    DeviceExtension->Process = IoGetCurrentProcess();

    Status = ProtectDevice(DeviceObject);
    if (NT_SUCCESS(Status))
        Status = StartWorkerThread(DeviceExtension);

    if (!NT_SUCCESS(Status))
    {
        SAC_DBG(SAC_DBG_INIT, "unable to start the device: %X\n", Status);
        EnableTerminal(FALSE);
        return FALSE;
    }

    SendMachineInformation();

    Status = ConMgrInitialize();
    if (!NT_SUCCESS(Status))
    {
        SAC_DBG(SAC_DBG_INIT, "unable to start the console: %X\n", Status);
        StopWorkerThread(DeviceExtension);
        EnableTerminal(FALSE);
        return FALSE;
    }

    /* TODO: poll every 5 ms only while characters arrive, and once a second after 5 seconds without any */
    DueTime.QuadPart = -4000;
    KeSetTimerEx(&DeviceExtension->Timer, DueTime, 4, &DeviceExtension->Dpc);
    DeviceExtension->Initialized = TRUE;
    return TRUE;
}

VOID
NTAPI
FreeDeviceData(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PSAC_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;

    if (!DeviceExtension->Initialized)
        return;

    KeCancelTimer(&DeviceExtension->Timer);
    KeFlushQueuedDpcs();
    StopWorkerThread(DeviceExtension);

    IoUnregisterShutdownNotification(DeviceObject);
    DeviceExtension->Initialized = FALSE;
}
