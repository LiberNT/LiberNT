/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that an error log entry written as the log worker stops is still sent
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

static VOID (NTAPI * const RealReleaseSpinLock)(PKSPIN_LOCK, KIRQL) = KeReleaseSpinLock;
static VOID TestReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL OldIrql);

#undef KeReleaseSpinLock
#define KeReleaseSpinLock TestReleaseSpinLock
#include "ntos/io/iomgr/ioerrlog.c"
#include <hostrt.h>

static DRIVER_OBJECT Driver;
static ULONG Requests;
static BOOLEAN WriteAtStop;

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { (void)Object; return 1; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { (void)Object; return 0; }

NTSTATUS NTAPI ZwConnectPort(PHANDLE PortHandle, PUNICODE_STRING PortName, PSECURITY_QUALITY_OF_SERVICE SecurityQos,
                             PPORT_VIEW ClientView, PREMOTE_PORT_VIEW ServerView, PULONG MaxMessageLength,
                             PVOID ConnectionInformation, PULONG ConnectionInformationLength)
{
    (void)PortName; (void)SecurityQos; (void)ClientView; (void)ServerView;
    (void)MaxMessageLength; (void)ConnectionInformation; (void)ConnectionInformationLength;
    *PortHandle = (HANDLE)(ULONG_PTR)0x10;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwRequestPort(HANDLE PortHandle, PPORT_MESSAGE LpcRequest)
{
    (void)PortHandle; (void)LpcRequest;
    Requests++;
    return STATUS_SUCCESS;
}

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    (void)QueueType;
    WorkItem->WorkerRoutine(WorkItem->Parameter);
}

static void Write(void)
{
    PIO_ERROR_LOG_PACKET Packet = IoAllocateErrorLogEntry(&Driver, sizeof(IO_ERROR_LOG_PACKET));

    HOST_CHECK(Packet != NULL);
    IoWriteErrorLogEntry(Packet);
}

static VOID TestReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL OldIrql)
{
    BOOLEAN Stopping = WriteAtStop && SpinLock == &IopLogListLock && IopLogPortConnected &&
                       Requests == 1 && IsListEmpty(&IopErrorLogListHead);

    RealReleaseSpinLock(SpinLock, OldIrql);
    if (Stopping)
    {
        WriteAtStop = FALSE;
        Write();
    }
}

int main(void)
{
    Driver.Type = IO_TYPE_DRIVER;
    InitializeListHead(&IopErrorLogListHead);

    WriteAtStop = TRUE;
    Write();
    HOST_CHECK(!WriteAtStop);
    HOST_CHECK_MSG(Requests == 2, "%lu of 2 entries were sent", (unsigned long)Requests);
    HOST_CHECK(IsListEmpty(&IopErrorLogListHead));
    HOST_CHECK(!IopLogWorkerRunning);
    HOST_CHECK(IopTotalLogSize == 0);
    return HOST_CHECK_DONE();
}
