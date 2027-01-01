/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The scan of a SCSI adapter gets its answers through a miniport that is busy, silent, or needs its unit data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/scsiport.c"
#include <hostrt.h>
#include <sys/wait.h>
#include <unistd.h>

typedef enum { Answers, IsBusyOnce, IsSilent, IsSilentForGood } BEHAVIOUR;

static BEHAVIOUR Behaviour;
static PSCSI_PORT_DEVICE_EXTENSION Adapter;
static PDEVICE_OBJECT AdapterObject;
static DRIVER_OBJECT Driver;
static PORT_CONFIGURATION_INFORMATION Config;
static SCSI_BUS_INFO Bus;
static ULONG Commands, Resets, Seconds, WithoutData;

static VOID Complete(PSCSI_REQUEST_BLOCK Srb, UCHAR SrbStatus, UCHAR ScsiStatus)
{
    Srb->SrbStatus = SrbStatus;
    Srb->ScsiStatus = ScsiStatus;
    ScsiPortNotification(RequestComplete, Adapter->MiniPortDeviceExtension, Srb);
}

static BOOLEAN NTAPI HwStartIo(PVOID Extension, PSCSI_REQUEST_BLOCK Srb)
{
    PINQUIRYDATA Inquiry = Srb->DataBuffer;

    HOST_CHECK(Srb->Cdb[0] == SCSIOP_INQUIRY);
    if (!ScsiPortGetLogicalUnit(Extension, Srb->PathId, Srb->TargetId, Srb->Lun))
        WithoutData++;

    if (++Commands == 1 && Behaviour == IsBusyOnce)
    {
        Complete(Srb, SRB_STATUS_BUSY, SCSISTAT_BUSY);
    }
    else if (Behaviour != IsSilentForGood && (Behaviour != IsSilent || Commands > 1))
    {
        memset(Inquiry, 0, INQUIRYDATABUFFERSIZE);
        Complete(Srb, SRB_STATUS_SUCCESS, SCSISTAT_GOOD);
    }
    ScsiPortNotification(NextRequest, Extension);
    return TRUE;
}

static BOOLEAN NTAPI HwResetBus(PVOID Extension, ULONG PathId)
{
    Resets++;
    ScsiPortCompleteRequest(Extension, (UCHAR)PathId, SP_UNTAGGED, SP_UNTAGGED, SRB_STATUS_BUS_RESET);
    ScsiPortNotification(NextRequest, Extension);
    return TRUE;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength, PVOID OutputBuffer,
                                         ULONG OutputBufferLength, BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(2, FALSE);

    IoGetNextIrpStackLocation(Irp)->MajorFunction = IRP_MJ_SCSI;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    Irp->MdlAddress = IoAllocateMdl(OutputBuffer, OutputBufferLength, FALSE, FALSE, NULL);
    MmBuildMdlForNonPagedPool(Irp->MdlAddress);
    return Irp;
}

/* The scan waits: the DPC runs, and the timer comes once a second */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    KIRQL OldIrql;

    HOST_CHECK(!Timeout);
    while (TRUE)
    {
        while (AdapterObject->Dpc.DpcData)
            HostRunDpc(&AdapterObject->Dpc);
        if (KeReadStateEvent((PRKEVENT)Object))
            return STATUS_SUCCESS;
        if (++Seconds > 120)
        {
            HOST_CHECK_MSG(FALSE, "the scan waits for good after %u commands and %u resets", Commands, Resets);
            fflush(NULL);
            _exit(4);
        }
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        ScsiPortIoTimer(AdapterObject, NULL);
        KeLowerIrql(OldIrql);
    }
}

static VOID Scan(BEHAVIOUR This)
{
    Behaviour = This;
    Driver.MajorFunction[IRP_MJ_SCSI] = ScsiPortDispatchScsi;
    Driver.DriverStartIo = ScsiPortStartIo;
    IoCreateDevice(&Driver, sizeof(*Adapter) + 16, NULL, FILE_DEVICE_CONTROLLER, 0, FALSE, &AdapterObject);
    IoInitializeDpcRequest(AdapterObject, ScsiPortDpcForIsr);
    Adapter = AdapterObject->DeviceExtension;
    Adapter->Common.IsFDO = TRUE;
    Adapter->Common.DeviceObject = AdapterObject;
    Adapter->PortConfig = &Config;
    Config.MaximumNumberOfTargets = Config.MaximumNumberOfLogicalUnits = 1;
    Adapter->MaxLunCount = Adapter->NumberOfBuses = 1;
    Adapter->Buses = &Bus;
    Bus.BusIdentifier = 7;
    InitializeListHead(&Bus.LunsListHead);
    Adapter->LunExtensionSize = 64;
    Adapter->HwStartIo = HwStartIo;
    Adapter->HwResetBus = HwResetBus;
    Adapter->TimerCount = Adapter->ActiveRequestCounter = -1;
    Adapter->Flags = SCSI_PORT_DISCONNECT_ALLOWED;
    KeInitializeSpinLock(&Adapter->SpinLock);
    FdoScanAdapter(Adapter);
}

static VOID CheckUnit(ULONG Units)
{
    HOST_CHECK_MSG(Adapter->TotalLUCount == Units && IsListEmpty(&Bus.LunsListHead) == !Units, "%u units, expected %u", Adapter->TotalLUCount, Units);
    HOST_CHECK_MSG(!WithoutData, "the miniport got no data for its unit in %u of %u commands", WithoutData, Commands);
}

static VOID TestAnswer(VOID) { Scan(Answers); CheckUnit(1); HOST_CHECK(Commands == 1 && !Seconds); }
static VOID TestBusy(VOID) { Scan(IsBusyOnce); CheckUnit(1); HOST_CHECK(Commands == 2 && !Resets); }
static VOID TestSilence(VOID) { Scan(IsSilent); CheckUnit(1); HOST_CHECK(Commands == 2 && Resets == 1 && Seconds <= 20); }
static VOID TestSilenceForGood(VOID) { Scan(IsSilentForGood); CheckUnit(0); HOST_CHECK(Commands == 3 && Resets == 3); }

/* Every case has a process of its own */
static VOID RunCase(PCSTR Name, VOID (*Case)(VOID))
{
    int Pipe[2], Status = 0;
    unsigned int Counts[2] = {0, 0};
    pid_t Child;

    fflush(NULL);
    if (pipe(Pipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        Case();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        fflush(NULL);
        _exit(write(Pipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }
    close(Pipe[1]);
    waitpid(Child, &Status, 0);
    if (read(Pipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        fprintf(stderr, "%s: ended early, status %#x\n", Name, Status);
    }
    close(Pipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
}

#define RUN_CASE(Case) RunCase(#Case, Case)

int main(void)
{
    RUN_CASE(TestAnswer);
    RUN_CASE(TestBusy);
    RUN_CASE(TestSilence);
    RUN_CASE(TestSilenceForGood);
    return HOST_CHECK_DONE();
}
