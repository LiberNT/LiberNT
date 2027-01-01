/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An ATA device is started, stopped, disabled, enabled again and removed while its port works
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The port thread, the queues and the disks of the port state test */
#define main PortCases
#define AtaPortIdentifyDevice PortIdentifyDevice
#define AtaPdoWmiRegistration PortWmiRegistration
#define PoRegisterDeviceForIdleDetection PortRegisterIdle
#define PoSetPowerState PortPoSetPowerState
#define PoRequestPowerIrp PortPoRequestPowerIrp
#define ExFreePoolWithTag PortFreePool
#include "submodules/host-tests/atapi/t_port_state.c"
#undef main
#undef AtaPortIdentifyDevice
#undef AtaPdoWmiRegistration
#undef PoRegisterDeviceForIdleDetection
#undef PoSetPowerState
#undef PoRequestPowerIrp
#undef ExFreePoolWithTag

/* A scan wakes a disk that sleeps */
ATA_DEVICE_STATUS AtaPortIdentifyDevice(PATAPORT_PORT_DATA PortData, PATAPORT_DEVICE_EXTENSION DevExt)
{
    if (AtaPortCheckDevicePowerState(PortData, DevExt) == STATUS_ADAPTER_HARDWARE_ERROR)
        return DEV_STATUS_FAILED;
    return PortIdentifyDevice(PortData, DevExt);
}

/* What a start sets up and a removal takes back */
static ULONG IdleCounters[DEVICES];
static LONG WmiCount[DEVICES], IdleCount[DEVICES];
static ULONG DataSets, TaskFileQueries, PowerRequests, FreedRequests;
static UCHAR InitTaskFile[4];

static ULONG IndexOf(PDEVICE_OBJECT DeviceObject) { return (ULONG)(DeviceObject - Pdo); }
NTSTATUS AtaPdoWmiRegistration(PATAPORT_DEVICE_EXTENSION DevExt, BOOLEAN Register)
{
    if (Register)
        WmiCount[DevExt - Devices]++;
    else
        WmiCount[DevExt - Devices] = 0;
    return STATUS_SUCCESS;
}
PULONG PoRegisterDeviceForIdleDetection(PDEVICE_OBJECT DeviceObject, ULONG ConservationIdleTime, ULONG PerformanceIdleTime, DEVICE_POWER_STATE State)
{
    ULONG i = IndexOf(DeviceObject);

    HOST_CHECK(ConservationIdleTime == PerformanceIdleTime && (!ConservationIdleTime || ConservationIdleTime == MAXULONG) && State == PowerDeviceD3);
    IdleCount[i] = ConservationIdleTime != 0;
    return ConservationIdleTime ? &IdleCounters[i] : NULL;
}
static DEVICE_POWER_STATE KnownState[DEVICES];
POWER_STATE PoSetPowerState(PDEVICE_OBJECT DeviceObject, POWER_STATE_TYPE Type, POWER_STATE State)
{
    if (Type == DevicePowerState)
        KnownState[IndexOf(DeviceObject)] = State.DeviceState;
    return State;
}
NTSTATUS PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR Minor, POWER_STATE State, PREQUEST_POWER_COMPLETE Routine, PVOID Context, PIRP *Irp)
{
    PowerRequests++;
    return STATUS_PENDING;
}
VOID ExFreePoolWithTag(PVOID Pointer, ULONG Tag) { FreedRequests += Pointer == Requests[1]; }
static VOID NTAPI SetDeviceData(PVOID Context, PDEVICE_OBJECT DeviceObject, PIDENTIFY_DEVICE_DATA Data)
{
    HOST_CHECK(Data == &Devices[IndexOf(DeviceObject)].IdentifyDeviceData);
    DataSets++;
}
static PVOID NTAPI GetInitTaskFile(PVOID Context, PDEVICE_OBJECT DeviceObject) { TaskFileQueries++; return InitTaskFile; }

/* Disk 1 has been found, and it is not started yet */
static VOID StartPortOnly(ULONG Depth)
{
    StartPort(Depth, 0);
    Port->SetDeviceData = SetDeviceData;
    Port->GetInitTaskFile = GetInitTaskFile;
    Devices[1].Device.DeviceFlags &= ~DEVICE_PNP_STARTED;
    AtaReqFreezeQueue(&Devices[1], QUEUE_FLAG_FROZEN_PNP);
}
static VOID ExpectStatus(int Line, UCHAR Minor, NTSTATUS Expected)
{
    NTSTATUS Status = Pnp(&Pdo[1], Minor)->IoStatus.Status;

    HOST_CHECK_MSG(Status == Expected, "line %d: status %x, expected %x", Line, Status, Expected);
}
#define PNP(Minor, Status) ExpectStatus(__LINE__, Minor, Status)
/* The start has its answer before the port thread lets the devices go */
#define START() do { PNP(IRP_MN_START_DEVICE, STATUS_SUCCESS); REST("the start"); } while (0)
#define REMOVE() PNP(IRP_MN_REMOVE_DEVICE, STATUS_SUCCESS)
#define SURPRISE() PNP(IRP_MN_SURPRISE_REMOVAL, STATUS_SUCCESS)

static VOID ExpectState(int Line, ULONG QueueFlags, BOOLEAN IsSetUp)
{
    REST("a PnP request");
    HOST_CHECK_MSG((ULONG)Devices[1].Device.QueueFlags == QueueFlags, "line %d: queue flags %#x, expected %#x", Line, (unsigned)Devices[1].Device.QueueFlags, QueueFlags);
    HOST_CHECK_MSG(Devices[1].Common.RemoveLock.Common.IoCount == 1, "line %d: %d references are left", Line, (int)Devices[1].Common.RemoveLock.Common.IoCount - 1);
    HOST_CHECK_MSG(WmiCount[1] == IsSetUp && IdleCount[1] == IsSetUp, "line %d: WMI registered %d times, idle detection %d times", Line, (int)WmiCount[1], (int)IdleCount[1]);
    HOST_CHECK_MSG((Devices[1].Device.PowerIdleCounter != NULL) == IsSetUp, "line %d: the idle counter is %s", Line, IsSetUp ? "missing" : "still used");
    HOST_CHECK(IsListEmpty(&Devices[1].Device.DeviceQueueList) && Devices[1].Device.FreeRequestsBitmap == Devices[1].Device.MaxRequestsBitmap);
}
#define DISABLED() ExpectState(__LINE__, QUEUE_FLAG_FROZEN_PNP | QUEUE_FLAG_FROZEN_REMOVED, FALSE)
#define STARTED() ExpectState(__LINE__, 0, TRUE)

static VOID ExpectWork(int Line)
{
    PTEST_IO Io = Send(1, 0);

    HOST_CHECK_MSG(Io->Starts == 1, "line %d: a command is not sent: queue flags %#x, status %x", Line, (unsigned)Devices[1].Device.QueueFlags, Io->Srb.SrbStatus);
    if (Io->Starts)
        End(Io, SRB_STATUS_SUCCESS);
    REST("a command");
    HOST_CHECK_MSG(Io->Done == 1 && Io->Srb.SrbStatus == SRB_STATUS_SUCCESS, "line %d: the command ended %u times, status %x", Line, Io->Done, Io->Srb.SrbStatus);
}
#define WORKS() ExpectWork(__LINE__)
static VOID ExpectRefusal(int Line)
{
    PTEST_IO Io = Send(1, 0);

    HOST_CHECK_MSG(!Io->Starts && Io->Done == 1 && Io->Srb.SrbStatus == SRB_STATUS_NO_DEVICE && Io->Irp->IoStatus.Status == STATUS_NO_SUCH_DEVICE,
                   "line %d: a disabled disk takes a command: %u starts, status %x", Line, Io->Starts, Io->Srb.SrbStatus);
}
#define REFUSES() ExpectRefusal(__LINE__)

/* The disk is there, whoever looks for it */
static VOID ExpectReported(int Line, ULONG Count, BOOLEAN IsMissing)
{
    PDEVICE_RELATIONS Relations = (PDEVICE_RELATIONS)Pnp(&Fdo, IRP_MN_QUERY_DEVICE_RELATIONS)->IoStatus.Information;
    BOOLEAN IsReported = FALSE;
    ULONG i;

    for (i = 0; Relations && i < Relations->Count; i++)
        IsReported |= Relations->Objects[i] == &Pdo[1];
    HOST_CHECK_MSG(Relations && Relations->Count == Count, "line %d: %d disks are reported, expected %u", Line, Relations ? (int)Relations->Count : -1, Count);
    HOST_CHECK_MSG(IsReported == !IsMissing && Devices[1].ReportedMissing == IsMissing, "line %d: the disk is %sreported%s", Line, IsReported ? "" : "not ",
                   Devices[1].ReportedMissing ? " and counts as missing" : "");
    REST("the scan");
    Log[0] = 0;
}
#define REPORTED() ExpectReported(__LINE__, DEVICES, FALSE)
#define MISSING() ExpectReported(__LINE__, DEVICES - 1, TRUE)

/* Whoever gets a request back may still use the device */
static LONG HoldersAtEnd;
static NTSTATUS NTAPI ControlDone(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    HoldersAtEnd = Devices[1].Common.RemoveLock.Common.IoCount;
    return Completed(DeviceObject, Irp, Context);
}
static UCHAR Control(UCHAR Function)
{
    PTEST_IO Io = calloc(1, sizeof(*Io));
    PIO_STACK_LOCATION Stack;

    Io->Device = 1;
    Io->Irp = HostAllocateIrp(2);
    Io->Srb.Length = sizeof(Io->Srb);
    Io->Srb.Function = Function;
    Io->Srb.OriginalRequest = Io->Irp;
    Stack = IoGetNextIrpStackLocation(Io->Irp);
    Stack->MajorFunction = IRP_MJ_SCSI;
    Stack->Parameters.Scsi.Srb = &Io->Srb;
    IoSetCompletionRoutine(Io->Irp, ControlDone, Io, TRUE, TRUE, TRUE);
    IofCallDriver(&Pdo[1], Io->Irp);
    return Io->Srb.SrbStatus;
}

/* START AND STOP **************************************************************/

static VOID TestStart(VOID)
{
    PTEST_IO Early;

    StartPortOnly(DEPTH);
    Early = Send(1, 0);
    HOST_CHECK(!Early->Starts && !Early->Done);
    START();
    REST("start");
    EXPECT("cmd(1:ef)");
    HOST_CHECK(DataSets == 1 && TaskFileQueries == 1 && Devices[1].GtfDataBuffer == InitTaskFile);
    HOST_CHECK((Devices[1].Device.DeviceFlags & DEVICE_PNP_STARTED) && Early->Starts == 1);
    End(Early, SRB_STATUS_SUCCESS);
    STARTED();
    WORKS();

    /* New requirements restart a device in place */
    START();
    EXPECT("");
    STARTED();
    HOST_CHECK(DataSets == 1 && TaskFileQueries == 1);
    WORKS();
}

static VOID EndWhilePnpWaits(PVOID Object);
static PTEST_IO AtDrive;
static VOID TestStop(VOID)
{
    PTEST_IO Waits;

    StartPortOnly(1);
    START();
    AtDrive = Send(1, 0);
    Waits = Send(1, 0);
    WhilePnpWaits = EndWhilePnpWaits;
    PNP(IRP_MN_STOP_DEVICE, STATUS_SUCCESS);
    REST("stop");
    HOST_CHECK(AtDrive->Done == 1 && AtDrive->Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(!Waits->Starts && !Waits->Done && Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_PNP);

    /* A reset costs the disk its settings, and nothing else makes them before the next start */
    Log[0] = 0;
    ChangeLink();
    REST("reset of a disk that is stopped");
    EXPECT(RESET);
    HOST_CHECK(!Waits->Starts);
    START();
    REST("start after a stop");
    EXPECT("");
    HOST_CHECK(Waits->Starts == 1);
    End(Waits, SRB_STATUS_SUCCESS);
    STARTED();
    WORKS();
}

/* The upper driver has locked the queue, and it opens it by itself */
static VOID TestStopKeepsLock(VOID)
{
    PTEST_IO Waits;

    StartPortOnly(DEPTH);
    START();
    HOST_CHECK(Control(SRB_FUNCTION_LOCK_QUEUE) == SRB_STATUS_SUCCESS);
    PNP(IRP_MN_STOP_DEVICE, STATUS_SUCCESS);
    START();
    Waits = Send(1, 0);
    HOST_CHECK(!Waits->Starts && !Waits->Done);
    HOST_CHECK(Control(SRB_FUNCTION_UNLOCK_QUEUE) == SRB_STATUS_SUCCESS && Waits->Starts == 1);
}

/* The link changes after the disk was configured, and before the PnP manager goes on with the start */
static BOOLEAN IsConfigured;
static BOOLEAN ResetAfterConfiguration(PVOID Object)
{
    if (Object != &Devices[1].Worker.ConfigureEvent)
        return TRUE;
    if (!IsConfigured)
    {
        if (Settle() != &Port->Worker.ThreadEvent)
            return FALSE;
        IsConfigured = TRUE;
        EXPECT("cmd(1:ef)");
        ChangeLink();
    }
    return Settle() == &Port->Worker.ThreadEvent;
}
static VOID TestStartMeetsReset(VOID)
{
    StartPortOnly(DEPTH);
    PnpMayGoOn = ResetAfterConfiguration;
    START();
    REST("start");
    HOST_CHECK_MSG(strstr(Log, "reset") && strstr(strstr(Log, "reset"), "cmd(1:ef)"), "a disk works without its settings after a reset: %s", Log);
    WORKS();
}

/* DISABLE AND ENABLE **********************************************************/

static VOID TestDisableAndEnable(VOID)
{
    ULONG i;

    StartPortOnly(DEPTH);
    START();
    WORKS();
    for (i = 1; i <= 3; i++)
    {
        PNP(IRP_MN_QUERY_REMOVE_DEVICE, STATUS_SUCCESS);
        REMOVE();
        DISABLED();
        HOST_CHECK(!Deleted[1] && !Devices[1].ReportedMissing && !Devices[1].RemovalPending);
        REFUSES();
        Log[0] = 0;
        START();
        REST("enable");
        EXPECT("cmd(1:ef)");
        HOST_CHECK(DataSets == 1 + i && TaskFileQueries == 1);
        STARTED();
        WORKS();
        START();
        STARTED();
        WORKS();
    }
    IDLE();
}

/* The class driver claims the disk before the start, and does not release it with its removal */
static VOID TestClaim(VOID)
{
    StartPortOnly(DEPTH);
    HOST_CHECK(Control(SRB_FUNCTION_CLAIM_DEVICE) == SRB_STATUS_SUCCESS);
    HOST_CHECK(Control(SRB_FUNCTION_CLAIM_DEVICE) == SRB_STATUS_BUSY);
    START();
    PNP(IRP_MN_STOP_DEVICE, STATUS_SUCCESS);
    START();
    HOST_CHECK(Control(SRB_FUNCTION_CLAIM_DEVICE) == SRB_STATUS_BUSY);
    REMOVE();
    HOST_CHECK_MSG(Control(SRB_FUNCTION_CLAIM_DEVICE) == SRB_STATUS_SUCCESS, "nobody can claim a disk that was disabled");
    HOST_CHECK(Control(SRB_FUNCTION_CLAIM_DEVICE) == SRB_STATUS_BUSY);
    START();
    WORKS();
}

/* The drive answers the command while the PnP manager waits */
static VOID EndWhilePnpWaits(PVOID Object)
{
    if (Object != &Devices[1].Device.QueueStoppedEvent)
        return;
    WhilePnpWaits = NULL;
    End(AtDrive, SRB_STATUS_SUCCESS);
}
static VOID TestDisableWithRequests(VOID)
{
    PTEST_IO InQueue, ForSlot, Other;

    /* One slot: the command at the drive has it, the next one has a request, and the last one waits in the queue */
    StartPortOnly(2);
    Port->FreeSlotsBitmap = Port->MaxSlotsBitmap = 1;
    START();
    AtDrive = Send(1, 0);
    ForSlot = Send(1, 0);
    InQueue = Send(1, 0);
    Other = Send(0, 0);
    HOST_CHECK(AtDrive->Starts == 1 && !ForSlot->Starts && ForSlot->Request && !InQueue->Request);
    WhilePnpWaits = EndWhilePnpWaits;
    REMOVE();
    HOST_CHECK_MSG(AtDrive->Done == 1 && AtDrive->Srb.SrbStatus == SRB_STATUS_SUCCESS, "the disk is disabled while a command is at the drive");
    HOST_CHECK(!ForSlot->Starts && ForSlot->Done == 1 && ForSlot->Srb.SrbStatus == SRB_STATUS_ABORTED);
    HOST_CHECK(!InQueue->Starts && InQueue->Done == 1 && InQueue->Srb.SrbStatus == SRB_STATUS_ABORTED);
    DISABLED();
    HOST_CHECK(Other->Starts == 1);
    End(Other, SRB_STATUS_SUCCESS);
    REST("a command of another disk");
    WhilePnpWaits = NULL;
    START();
    STARTED();
    WORKS();
    IDLE();
}

/* The drive does not answer. The port is reset, and the command does not go to the drive again */
static VOID TimeOutWhilePnpWaits(PVOID Object)
{
    if (Object != &Devices[1].Device.QueueStoppedEvent)
        return;
    WhilePnpWaits = NULL;
    Tick(10);
}
static VOID TestDisableWithDeafDrive(VOID)
{
    StartPortOnly(DEPTH);
    START();
    AtDrive = Send(1, 0);
    Log[0] = 0;
    WhilePnpWaits = TimeOutWhilePnpWaits;
    REMOVE();
    REST("disable");
    HOST_CHECK_MSG(AtDrive->Done == 1 && AtDrive->Starts == 1, "the disk is disabled while a command is at the drive: %u starts, ended %u times", AtDrive->Starts, AtDrive->Done);
    if (AtDrive->Done)
        HOST_CHECK(AtDrive->Srb.SrbStatus != SRB_STATUS_SUCCESS && AtDrive->Irp->IoStatus.Status != STATUS_SUCCESS);
    HOST_CHECK(!Devices[1].RemovalPending && !Rescans);
    DISABLED();
    WhilePnpWaits = NULL;
    REPORTED();
    START();
    STARTED();
    WORKS();
}

/* An error has frozen the queue, and the upper driver goes without a word */
static VOID TestDisableWithFrozenQueue(VOID)
{
    PTEST_IO Failed;

    StartPortOnly(DEPTH);
    START();
    Failed = Send(1, 0);
    End(Failed, SRB_STATUS_ERROR);
    REST("a command that fails");
    HOST_CHECK(Failed->Done == 1 && (Devices[1].Device.QueueFlags & QUEUE_FLAG_FROZEN_QUEUE_FREEZE));
    HOST_CHECK(Control(SRB_FUNCTION_LOCK_QUEUE) == SRB_STATUS_SUCCESS);
    REMOVE();
    DISABLED();
    START();
    STARTED();
    WORKS();
}

/* THE PORT GOES ON WHILE THE DISK IS DISABLED *********************************/

static VOID TestScanWhileDisabled(VOID)
{
    StartPortOnly(DEPTH);
    START();
    REMOVE();
    REPORTED();
    REPORTED();
    DISABLED();
    HOST_CHECK(!Devices[1].RemovalPending && !Rescans);
    REFUSES();
    START();
    STARTED();
    WORKS();
    REPORTED();
    IDLE();
}

static VOID TestResetWhileDisabled(VOID)
{
    StartPortOnly(DEPTH);
    START();
    REMOVE();
    Log[0] = 0;
    ChangeLink();
    REST("reset");
    /* The disk is identified, for it shares the cable. Its settings come with the start */
    EXPECT("reset count slow " SCAN " timings cmd(0:ef) cmd(2:ef)");
    HOST_CHECK_MSG(!Devices[1].RemovalPending && !Rescans, "a disabled disk counts as gone after a reset");
    DISABLED();
    REPORTED();
    START();
    REST("enable");
    EXPECT("cmd(1:ef)");
    STARTED();
    WORKS();
    ChangeLink();
    REST("reset");
    EXPECT(RESET);
    IDLE();
}

/* The disk is unplugged while it is disabled: the PnP manager removes it once more, and then it goes */
static VOID TestUnplugWhileDisabled(VOID)
{
    StartPortOnly(DEPTH);
    START();
    REMOVE();
    IdentifyStatus[1] = DEV_STATUS_NO_DEVICE;
    ChangeLink();
    REST("unplug");
    HOST_CHECK_MSG(Devices[1].RemovalPending && Rescans == 1, "%u scans are asked for", Rescans);
    PNP(IRP_MN_START_DEVICE, STATUS_NO_SUCH_DEVICE);
    HOST_CHECK((Devices[1].Device.QueueFlags & QUEUE_FLAG_FROZEN_REMOVED) && !WmiCount[1] && !IdleCount[1]);
    REFUSES();
    MISSING();
    PNP(IRP_MN_START_DEVICE, STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(!Deleted[1] && Channel.PdoList.Next->Next == &Devices[1].ListEntry);
    REMOVE();
    HOST_CHECK(Deleted[1] && Waited[1] == 1 && FreedRequests == 1);
    HOST_CHECK(Channel.PdoList.Next->Next == &Devices[2].ListEntry && !WmiCount[1] && !IdleCount[1]);
    REST("the rest");
}

/* Another disk is in the place of the one that is disabled */
static VOID TestSwapWhileDisabled(VOID)
{
    StartPortOnly(DEPTH);
    START();
    REMOVE();
    IdentifyStatus[1] = DEV_STATUS_NEW_DEVICE;
    Request(ACTION_ENUM_DEVICE, 1);
    REST("swap");
    HOST_CHECK(Devices[1].RemovalPending && Rescans == 1);
    PNP(IRP_MN_START_DEVICE, STATUS_NO_SUCH_DEVICE);
    REFUSES();

    /* The port thread does not look at a device that was reported missing, so nobody would answer the start */
    Devices[1].RemovalPending = FALSE;
    Devices[1].ReportedMissing = TRUE;
    PNP(IRP_MN_START_DEVICE, STATUS_NO_SUCH_DEVICE);
    REFUSES();
}

/* The disk goes while it is configured */
static VOID TestUnplugDuringStart(VOID)
{
    StartPortOnly(DEPTH);
    START();
    REMOVE();
    IdentifyStatus[1] = DEV_STATUS_NO_DEVICE;
    CommandHook = ChangeLink;
    PNP(IRP_MN_START_DEVICE, STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(!CommandHook && Devices[1].RemovalPending);
    REFUSES();
    REST("start");
    REMOVE();
    MISSING();
    REMOVE();
    HOST_CHECK(Deleted[1] && !WmiCount[1] && !IdleCount[1]);
}

/* POWER ***********************************************************************/

static PIRP Power(UCHAR Minor, POWER_STATE_TYPE Type, ULONG State)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = &Pdo[1];
    Stack->Parameters.Power.Type = Type;
    Stack->Parameters.Power.State.DeviceState = State;
    Stack->Parameters.Power.ShutdownType = PowerActionSleep;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    AtaDispatchPower(&Pdo[1], Irp);
    REST("a power request");
    return Irp;
}
static VOID TestSleepWhileDisabled(VOID)
{
    PIRP Irp;

    StartPortOnly(DEPTH);
    START();
    REMOVE();
    Log[0] = 0;
    HOST_CHECK(Power(IRP_MN_QUERY_POWER, SystemPowerState, PowerSystemSleeping3)->IoStatus.Status == STATUS_SUCCESS);
    Irp = Power(IRP_MN_SET_POWER, SystemPowerState, PowerSystemSleeping3);
    HOST_CHECK_MSG(Irp->IoStatus.Status == STATUS_SUCCESS && !PowerRequests, "the system waits for a disabled disk: status %x, %u requests", Irp->IoStatus.Status, PowerRequests);
    EXPECT("");
    DISABLED();

    /* The disk is enabled after the system has woken up, and nobody has told it */
    START();
    HOST_CHECK(Devices[1].Common.SystemPowerState == PowerSystemWorking && Devices[1].Common.DevicePowerState == PowerDeviceD0);
    STARTED();
    WORKS();
    HOST_CHECK(!PowerRequests);
}

/* The disk sleeps already when it is disabled. The drivers that wake it are gone then */
static VOID TestDisableWhileAsleep(VOID)
{
    StartPortOnly(DEPTH);
    START();
    HOST_CHECK(Power(IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3)->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_POWER && Devices[1].Common.DevicePowerState == PowerDeviceD3);
    HOST_CHECK(KnownState[1] == PowerDeviceD3);
    REMOVE();
    REFUSES();
    START();
    REST("enable");
    HOST_CHECK(Devices[1].Common.DevicePowerState == PowerDeviceD0 && !PowerRequests);
    HOST_CHECK_MSG(KnownState[1] == PowerDeviceD0, "the power manager is not told that the disk works again");
    STARTED();
    WORKS();
}
/* A scan wakes the disk, and nobody configures it before its next start */
static VOID TestScanOfSleepingDisk(VOID)
{
    StartPortOnly(DEPTH);
    START();
    Power(IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3);
    REMOVE();
    Log[0] = 0;
    Request(ACTION_ENUM_DEVICE, 1);
    REST("scan");
    EXPECT("cmd(1:e1) cmd(1:ec)");
    HOST_CHECK(Devices[1].Common.DevicePowerState == PowerDeviceD0);
    DISABLED();
    START();
    EXPECT("cmd(1:ef)");
    STARTED();
    WORKS();
}

/* A stop does not wake the disk, and its next command does */
static VOID TestStopWhileAsleep(VOID)
{
    PTEST_IO Io;

    StartPortOnly(DEPTH);
    START();
    Power(IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3);
    PNP(IRP_MN_STOP_DEVICE, STATUS_SUCCESS);
    START();
    HOST_CHECK(Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_POWER);
    Io = Send(1, 0);
    HOST_CHECK(!Io->Starts && PowerRequests == 1);
    Power(IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0);
    HOST_CHECK(Io->Starts == 1);
}

/* REMOVAL *********************************************************************/

static VOID TestSurpriseRemoval(VOID)
{
    PTEST_IO Waits;

    StartPortOnly(1);
    START();
    AtDrive = Send(1, 0);
    Waits = Send(1, 0);
    SURPRISE();
    HOST_CHECK(Waits->Done == 1 && !Waits->Starts && !AtDrive->Done && !WmiCount[1] && !IdleCount[1]);
    REFUSES();
    End(AtDrive, SRB_STATUS_SUCCESS);
    REST("the command at the drive");
    HOST_CHECK(AtDrive->Done == 1);
    IdentifyStatus[1] = DEV_STATUS_NO_DEVICE;
    MISSING();
    REMOVE();
    HOST_CHECK(Deleted[1] && Waited[1] == 1 && FreedRequests == 1);
}

/* A driver has said that the disk failed. It is still there, and it can be started again */
static VOID TestFailedDeviceRestarts(VOID)
{
    StartPortOnly(DEPTH);
    START();
    AtDrive = Send(1, 0);
    SURPRISE();
    WhilePnpWaits = EndWhilePnpWaits;
    REMOVE();
    HOST_CHECK(AtDrive->Done == 1 && !Deleted[1]);
    DISABLED();
    REPORTED();
    WhilePnpWaits = NULL;
    START();
    STARTED();
    WORKS();
}

/* The disk is gone, and its last command never ends by itself. The disk stays until the port has given up */
static VOID TestRemovalWithDeafDrive(VOID)
{
    StartPortOnly(DEPTH);
    START();
    AtDrive = Send(1, 0);
    SURPRISE();
    Devices[1].ReportedMissing = TRUE;
    WhilePnpWaits = TimeOutWhilePnpWaits;
    REMOVE();
    HOST_CHECK_MSG(AtDrive->Done == 1 && AtDrive->Starts == 1, "the disk is deleted while a command is at the drive");
    HOST_CHECK(Deleted[1] && FreedRequests == 1);
}

/* The disk is gone and its last command has ended, but the end is not reported yet when the PnP manager removes it */
static VOID TestRemovalMeetsCompletion(VOID)
{
    StartPortOnly(DEPTH);
    START();
    AtDrive = Send(1, 0);
    Devices[1].ReportedMissing = TRUE;
    End(AtDrive, SRB_STATUS_SUCCESS);
    HOST_CHECK(!AtDrive->Done && AtapCompletionDpc.DpcData);
    REMOVE();
    HOST_CHECK(Deleted[1]);
    HOST_CHECK_MSG(AtDrive->Done == 1, "a device is deleted before its last command ends");
}

/* Another processor cancels a command, and has not come to the queue of the disk yet when the PnP manager removes it */
static BOOLEAN CancelStarts;
static VOID WaitInCancel(VOID)
{
    ULONG Tries;

    __atomic_store_n(&CancelStarts, TRUE, __ATOMIC_SEQ_CST);
    for (Tries = 0; !__atomic_load_n(&RemovalWaits, __ATOMIC_SEQ_CST) && !__atomic_load_n(&Deleted[1], __ATOMIC_SEQ_CST) && Tries < 100000; Tries++)
        usleep(20);
}
static void *CancelThread(void *Context)
{
    IsPortThread = TRUE;
    IoCancelIrp(Context);
    return NULL;
}
static VOID TestRemovalMeetsCancel(VOID)
{
    pthread_t Canceller;
    PTEST_IO Io;

    StartPortOnly(DEPTH);
    START();
    AtaReqFreezeQueue(&Devices[1], QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    Io = Send(1, 0);
    HOST_CHECK(!Io->Starts && !Io->Done);
    HookedLock = &Devices[1].Device.QueueLock;
    LockHook = WaitInCancel;
    pthread_create(&Canceller, NULL, CancelThread, Io->Irp);
    while (!__atomic_load_n(&CancelStarts, __ATOMIC_SEQ_CST))
        usleep(20);
    Devices[1].ReportedMissing = TRUE;
    REMOVE();
    pthread_join(Canceller, NULL);
    HOST_CHECK(Deleted[1] && Io->Done == 1 && Io->Irp->IoStatus.Status == STATUS_CANCELLED);
}

/* A request holds the disk until it is completed, however it ends */
static VOID TestReferences(VOID)
{
    LONG *Count = (LONG *)&Devices[1].Common.RemoveLock.Common.IoCount;
    PTEST_IO Io[3];

    StartPortOnly(1);
    START();
    Io[0] = Send(1, 0);
    Io[1] = Send(1, 0);
    Io[2] = Send(1, 0);
    HOST_CHECK_MSG(*Count == 4, "%d references for three commands", (int)*Count - 1);
    IoCancelIrp(Io[2]->Irp);
    HOST_CHECK(Io[2]->Done == 1 && *Count == 3);
    HOST_CHECK(Control(SRB_FUNCTION_FLUSH_QUEUE) == SRB_STATUS_SUCCESS && Io[1]->Done == 1 && *Count == 2);
    End(Io[0], SRB_STATUS_SUCCESS);
    REST("a command");
    HOST_CHECK(Io[0]->Done == 1 && *Count == 1);

    Io[0] = Send(1, 0);
    HOST_CHECK(Control(SRB_FUNCTION_LOCK_QUEUE) == SRB_STATUS_SUCCESS && *Count == 2);
    HOST_CHECK(Control(SRB_FUNCTION_QUIESCE_DEVICE) == SRB_STATUS_PENDING && *Count == 3);
    End(Io[0], SRB_STATUS_SUCCESS);
    REST("quiesce");
    HOST_CHECK(*Count == 1 && Control(SRB_FUNCTION_UNLOCK_QUEUE) == SRB_STATUS_SUCCESS);
    HOST_CHECK(Control(0x7F) == SRB_STATUS_INVALID_REQUEST && *Count == 1);
    HOST_CHECK_MSG(HoldersAtEnd == 2, "the disk can go before a request ends");

    Devices[1].Common.RemoveLock.Common.Removed = TRUE;
    REFUSES();
    HOST_CHECK(*Count == 1);
}

/* The PnP manager may take the resources of a device only when nothing depends on it */
static VOID TestQueries(VOID)
{
    volatile LONG *Files[] = { (LONG *)&Devices[1].Common.PageFiles, (LONG *)&Devices[1].Common.HibernateFiles, (LONG *)&Devices[1].Common.DumpFiles };
    ULONG i;

    StartPortOnly(DEPTH);
    START();
    for (i = 0; i < 3; i++)
    {
        *Files[i] = 1;
        PNP(IRP_MN_QUERY_REMOVE_DEVICE, STATUS_DEVICE_BUSY);
        PNP(IRP_MN_QUERY_STOP_DEVICE, STATUS_DEVICE_BUSY);
        *Files[i] = 0;
        PNP(IRP_MN_QUERY_REMOVE_DEVICE, STATUS_SUCCESS);
        PNP(IRP_MN_CANCEL_REMOVE_DEVICE, STATUS_SUCCESS);
        PNP(IRP_MN_QUERY_STOP_DEVICE, STATUS_SUCCESS);
        PNP(IRP_MN_CANCEL_STOP_DEVICE, STATUS_SUCCESS);
    }
    STARTED();
    WORKS();

    /* A request that arrives after the last one */
    Devices[1].Common.RemoveLock.Common.Removed = TRUE;
    PNP(IRP_MN_QUERY_REMOVE_DEVICE, STATUS_DELETE_PENDING);
    HOST_CHECK(Devices[1].Common.RemoveLock.Common.IoCount == 1);
}

int main(void)
{
    RUN_CASE(TestStart);
    RUN_CASE(TestStop);
    RUN_CASE(TestStopKeepsLock);
    RUN_CASE(TestStartMeetsReset);
    RUN_CASE(TestDisableAndEnable);
    RUN_CASE(TestClaim);
    RUN_CASE(TestDisableWithRequests);
    RUN_CASE(TestDisableWithDeafDrive);
    RUN_CASE(TestDisableWithFrozenQueue);
    RUN_CASE(TestScanWhileDisabled);
    RUN_CASE(TestResetWhileDisabled);
    RUN_CASE(TestUnplugWhileDisabled);
    RUN_CASE(TestSwapWhileDisabled);
    RUN_CASE(TestUnplugDuringStart);
    RUN_CASE(TestSleepWhileDisabled);
    RUN_CASE(TestDisableWhileAsleep);
    RUN_CASE(TestScanOfSleepingDisk);
    RUN_CASE(TestStopWhileAsleep);
    RUN_CASE(TestSurpriseRemoval);
    RUN_CASE(TestFailedDeviceRestarts);
    RUN_CASE(TestRemovalWithDeafDrive);
    RUN_CASE(TestRemovalMeetsCompletion);
    RUN_CASE(TestRemovalMeetsCancel);
    RUN_CASE(TestReferences);
    RUN_CASE(TestQueries);
    return HOST_CHECK_DONE();
}
