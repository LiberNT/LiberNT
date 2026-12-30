/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ATA devices follow the power requests of the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The port thread, the queues and the disks of the port state test */
#define main PortCases
#define PoSetPowerState PortPoSetPowerState
#define PoRequestPowerIrp PortPoRequestPowerIrp
#define AtaPortIdentifyDevice PortIdentifyDevice
#include "submodules/host-tests/atapi/t_port_state.c"
#undef main
#undef PoSetPowerState
#undef PoRequestPowerIrp
#undef AtaPortIdentifyDevice

/* What the power manager is told and asked */
static ULONG Asked;
static DEVICE_POWER_STATE AskedState;
static PREQUEST_POWER_COMPLETE AskedRoutine;
static PVOID AskedContext;
static NTSTATUS AskStatus = STATUS_PENDING;

POWER_STATE PoSetPowerState(PDEVICE_OBJECT DeviceObject, POWER_STATE_TYPE Type, POWER_STATE State)
{
    if (Type == DevicePowerState)
        Note("D%d(%u)", State.DeviceState - 1, (unsigned)(DeviceObject - Pdo));
    return State;
}
NTSTATUS PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR Minor, POWER_STATE State, PREQUEST_POWER_COMPLETE Routine, PVOID Context, PIRP *Irp)
{
    HOST_CHECK(DeviceObject == &Pdo[1] && Minor == IRP_MN_SET_POWER && !Irp);
    Asked++;
    AskedState = State.DeviceState;
    AskedRoutine = Routine;
    AskedContext = Context;
    return AskStatus;
}
#define ASKED(Count, State) HOST_CHECK_MSG(Asked == (Count) && (!Asked || AskedState == (State)), "%u requests, the last for D%d", Asked, AskedState - 1)

ATA_DEVICE_STATUS AtaPortIdentifyDevice(PATAPORT_PORT_DATA PortData, PATAPORT_DEVICE_EXTENSION DevExt)
{
    if (AtaPortCheckDevicePowerState(PortData, DevExt) == STATUS_ADAPTER_HARDWARE_ERROR)
        return DEV_STATUS_FAILED;
    return PortIdentifyDevice(PortData, DevExt);
}

static NTSTATUS LastStatus;
static PIRP Power(PDEVICE_OBJECT DeviceObject, UCHAR Minor, POWER_STATE_TYPE Type, ULONG State, POWER_ACTION Action)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = DeviceObject;
    Stack->Parameters.Power.Type = Type;
    Stack->Parameters.Power.State.DeviceState = State;
    Stack->Parameters.Power.ShutdownType = Action;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    LastStatus = AtaDispatchPower(DeviceObject, Irp);
    return Irp;
}
static PIRP DevicePower(DEVICE_POWER_STATE State) { return Power(&Pdo[1], IRP_MN_SET_POWER, DevicePowerState, State, PowerActionNone); }
static PIRP SystemPower(SYSTEM_POWER_STATE State, POWER_ACTION Action) { return Power(&Pdo[1], IRP_MN_SET_POWER, SystemPowerState, State, Action); }

static VOID ExpectDone(int Line, PIRP Irp, NTSTATUS Status)
{
    BOOLEAN IsDone = Irp->CurrentLocation == Irp->StackCount + 1;

    if (Status == STATUS_PENDING)
        HOST_CHECK_MSG(!IsDone, "line %d: completed too early, status %x", Line, Irp->IoStatus.Status);
    else
        HOST_CHECK_MSG(IsDone && Irp->IoStatus.Status == Status, "line %d: %s, status %x", Line, IsDone ? "completed" : "not completed", Irp->IoStatus.Status);
}
#define COMPLETED(Irp, Code) ExpectDone(__LINE__, Irp, Code)
#define PENDING(Irp) ExpectDone(__LINE__, Irp, STATUS_PENDING)

static VOID GiveCache(ULONG Device) { Devices[Device].IdentifyDeviceData.CommandSetSupport.WordValid = Devices[Device].IdentifyDeviceData.CommandSetSupport.FlushCache = 1; }

/* PORT THREAD: these hold for requests that are in the queue ******************/

static VOID TestQueuedRequests(VOID)
{
    PTEST_IO Io;
    PIRP Down, Up;

    StartPort(DEPTH, 0);
    GiveCache(1);
    Down = SetPower(1, PowerDeviceD3);
    REST("power down");
    EXPECT("D3(1) cmd(1:e7) cmd(1:e0)");
    COMPLETED(Down, STATUS_SUCCESS);
    HOST_CHECK(Devices[1].Common.DevicePowerState == PowerDeviceD3 && Devices[1].Device.QueueFlags == QUEUE_FLAG_FROZEN_POWER);
    Io = Send(1, 0);
    ASKED(1, PowerDeviceD0);
    HOST_CHECK(!Io->Starts && !AskedRoutine);
    Up = SetPower(1, PowerDeviceD0);
    REST("power up");
    EXPECT("cmd(1:e1) D0(1) cmd(1:ef)");
    COMPLETED(Up, STATUS_SUCCESS);
    HOST_CHECK(Io->Starts == 1);
    End(Io, SRB_STATUS_SUCCESS);
    IDLE();
    Up = SetPower(1, PowerDeviceD0);
    REST("the state it has already");
    EXPECT("");
    COMPLETED(Up, STATUS_SUCCESS);
    IDLE();
}

static VOID TestFlushCommand(VOID)
{
    PIDENTIFY_DEVICE_DATA Data = &Devices[1].IdentifyDeviceData;

    StartPort(DEPTH, 0);
    HOST_CHECK(AtaDeviceGetFlushCacheCommand(&Devices[1]) == 0);
    GiveCache(1);
    Data->CommandSetSupport.FlushCacheExt = 1;
    HOST_CHECK(AtaDeviceGetFlushCacheCommand(&Devices[1]) == IDE_COMMAND_FLUSH_CACHE);
    Devices[1].Device.DeviceFlags |= DEVICE_LBA48;
    HOST_CHECK(AtaDeviceGetFlushCacheCommand(&Devices[1]) == IDE_COMMAND_FLUSH_CACHE_EXT);
    Data->CommandSetSupport.FlushCacheExt = 0;
    HOST_CHECK(AtaDeviceGetFlushCacheCommand(&Devices[1]) == IDE_COMMAND_FLUSH_CACHE);
    Devices[1].Device.TransportFlags |= DEVICE_IS_ATAPI;
    HOST_CHECK(AtaDeviceGetFlushCacheCommand(&Devices[1]) == 0);
}

/* What the command before has left in the registers is not sent again */
static ULONG Leftovers;
static VOID LookAtRegisters(VOID)
{
    ATA_TASKFILE Copy = Port->Worker.InternalRequest.TaskFile;
    ULONG i;

    Copy.Command = 0;
    for (i = 0; i < sizeof(Copy); i++)
        Leftovers += ((PUCHAR)&Copy)[i] != 0;
}
static VOID TestRegisters(VOID)
{
    StartPort(DEPTH, 0);
    memset(&Port->Worker.InternalRequest.TaskFile, 0xFF, sizeof(ATA_TASKFILE));
    PrepareHook = LookAtRegisters;
    SetPower(1, PowerDeviceD3);
    REST("power down");
    HOST_CHECK_MSG(!Leftovers, "%u bytes are left from the command before", Leftovers);
}

/* Two requests come before the port thread runs */
static VOID TestTwoRequests(VOID)
{
    PIRP Down, Up;

    StartPort(DEPTH, 0);
    Down = SetPower(1, PowerDeviceD3);
    Up = SetPower(1, PowerDeviceD0);
    REST("down and up");
    COMPLETED(Down, STATUS_SUCCESS);
    COMPLETED(Up, STATUS_SUCCESS);
    HOST_CHECK(Devices[1].Common.DevicePowerState == PowerDeviceD0 && !Devices[1].Device.QueueFlags);
}

/* A device that refuses the commands follows all the same */
static VOID TestRefusedCommands(VOID)
{
    PIRP Irp;

    StartPort(DEPTH, 0);
    GiveCache(1);
    Answer = Fails;
    Irp = SetPower(1, PowerDeviceD3);
    REST("power down");
    EXPECT("D3(1) cmd(1:e7) cmd(1:e0)");
    COMPLETED(Irp, STATUS_SUCCESS);
    HOST_CHECK(Devices[1].Common.DevicePowerState == PowerDeviceD3);
    Irp = SetPower(1, PowerDeviceD0);
    REST("power up");
    COMPLETED(Irp, STATUS_SUCCESS);
    HOST_CHECK(Devices[1].Common.DevicePowerState == PowerDeviceD0);
    Answer = Succeeds;
    IDLE();
}

static VOID LoseLinkOnce(VOID) { Unanswered = FALSE; ChangeLink(); }
static VOID PowerLosesLink(DEVICE_POWER_STATE First, DEVICE_POWER_STATE Second)
{
    PIRP Irp;

    StartPort(DEPTH, 0);
    if (First != PowerDeviceD0)
    {
        SetPower(1, First);
        REST("first state");
    }
    CommandHook = LoseLinkOnce;
    Irp = SetPower(1, Second);
    REST("a power request that loses the link");
    HOST_CHECK_MSG(Irp->IoStatus.Status != STATUS_NOT_SUPPORTED, "the request is lost: queue %s, remove lock count %d", IsListEmpty(&Devices[1].PowerIrpQueueList) ? "empty" : "not empty",
                   (int)Devices[1].Common.RemoveLock.Common.IoCount);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS && Devices[1].Common.DevicePowerState == Second);
    HOST_CHECK_MSG(strstr(Log, "reset") && strstr(strstr(Log, "reset"), Second == PowerDeviceD3 ? "cmd(1:e0)" : "cmd(1:e1)"),
                   "the command is not repeated after the reset: %s", Log);
}
static VOID TestPowerDownLosesLink(VOID) { PowerLosesLink(PowerDeviceD0, PowerDeviceD3); }
static VOID TestFlushLosesLink(VOID)
{
    PIRP Irp;

    StartPort(DEPTH, 0);
    GiveCache(1);
    CommandHook = LoseLinkOnce;
    Irp = SetPower(1, PowerDeviceD3);
    REST("the flush loses the link");
    COMPLETED(Irp, STATUS_SUCCESS);
    HOST_CHECK_MSG(strstr(Log, "reset") && !strncmp(Log, "D3(1) cmd(1:e7) ", 16) &&
                   strstr(strstr(Log, "reset"), "cmd(1:e7) cmd(1:e0)"), "%s", Log);
    HOST_CHECK_MSG(strstr(Log, "cmd(1:e0)") > strstr(Log, "reset"), "%s", Log);
}
static VOID TestPowerUpLosesLink(VOID) { PowerLosesLink(PowerDeviceD3, PowerDeviceD0); }

/* A command comes while the device goes to sleep, when it still counts as awake */
static PTEST_IO LateIo;
static VOID SendLate(VOID)
{
    IsPortThread = FALSE;
    LateIo = Send(1, 0);
    IsPortThread = TRUE;
}
static VOID TestCommandWhilePowerDown(VOID)
{
    StartPort(DEPTH, 0);
    PrepareHook = SendLate;
    SetPower(1, PowerDeviceD3);
    REST("power down");
    HOST_CHECK(LateIo && !LateIo->Starts);
    ASKED(1, PowerDeviceD0);
    SetPower(1, PowerDeviceD0);
    REST("power up");
    HOST_CHECK(LateIo->Starts == 1);
}

static VOID TestCommandWhileSystemSleeps(VOID)
{
    StartPort(DEPTH, 0);
    PrepareHook = SendLate;
    Devices[1].Common.SystemPowerState = PowerSystemSleeping3;
    SetPower(1, PowerDeviceD3);
    REST("power down");
    HOST_CHECK(LateIo && !LateIo->Starts);
    ASKED(0, 0);
}

/* A scan powers the device up, and commands go on after it */
static VOID TestScanOfSleepingDevice(VOID)
{
    PTEST_IO Io;

    StartPort(DEPTH, 0);
    Request(ACTION_ENUM_DEVICE, 1);
    REST("scan of a device that is awake");
    EXPECT("cmd(1:ec)");
    SetPower(1, PowerDeviceD3);
    REST("power down");
    Log[0] = 0;
    Request(ACTION_ENUM_DEVICE, 1);
    REST("scan");
    HOST_CHECK(!strncmp(Log, "cmd(1:e1) ", 10) && strstr(Log, "cmd(1:ec)"));
    Io = Send(1, 0);
    HOST_CHECK(strstr(Log, "cmd(1:ef)"));
    HOST_CHECK_MSG(Io->Starts == 1 || Asked, "a command waits for power and nobody asks for it: queue flags %#x, state D%d", (unsigned)Devices[1].Device.QueueFlags,
                   Devices[1].Common.DevicePowerState - 1);
}

/* The settings are made with the start of a device */
static VOID TestScanBeforeStart(VOID)
{
    StartPort(DEPTH, 0);
    SetPower(1, PowerDeviceD3);
    REST("power down");
    Log[0] = 0;
    Devices[1].Device.DeviceFlags &= ~DEVICE_PNP_STARTED;
    Request(ACTION_ENUM_DEVICE, 1);
    REST("scan");
    HOST_CHECK_MSG(strstr(Log, "cmd(1:ec)") && !strstr(Log, "cmd(1:ef)"), "%s", Log);
}

/* DEVICE OBJECT ***************************************************************/

static VOID TestDeviceRequests(VOID)
{
    PTEST_IO Io;
    PIRP Irp;

    StartPort(DEPTH, 0);
    GiveCache(1);
    Irp = DevicePower(PowerDeviceD3);
    HOST_CHECK(LastStatus == STATUS_PENDING);
    HOST_CHECK(IoGetNextIrpStackLocation(Irp) != NULL);
    REST("power down");
    EXPECT("D3(1) cmd(1:e7) cmd(1:e0)");
    COMPLETED(Irp, STATUS_SUCCESS);
    Io = Send(1, 0);
    ASKED(1, PowerDeviceD0);
    HOST_CHECK(!Io->Starts);
    Irp = DevicePower(PowerDeviceD0);
    REST("power up");
    EXPECT("cmd(1:e1) D0(1) cmd(1:ef)");
    COMPLETED(Irp, STATUS_SUCCESS);
    HOST_CHECK(Io->Starts == 1);
    End(Io, SRB_STATUS_SUCCESS);
    IDLE();

    /* The port thread has not seen the first request when the second one comes */
    DevicePower(PowerDeviceD3);
    Irp = DevicePower(PowerDeviceD0);
    REST("down and up");
    COMPLETED(Irp, STATUS_SUCCESS);
    HOST_CHECK(Devices[1].Common.DevicePowerState == PowerDeviceD0);
    IDLE();
}

static VOID TestSleep(VOID)
{
    PTEST_IO Io;
    PIRP Sleep, Irp;

    StartPort(DEPTH, 0);
    Sleep = SystemPower(PowerSystemSleeping3, PowerActionSleep);
    HOST_CHECK(LastStatus == STATUS_PENDING);
    PENDING(Sleep);
    ASKED(1, PowerDeviceD3);
    DevicePower(PowerDeviceD3);
    REST("power down");
    PENDING(Sleep);

    /* A command does not wake the device of a system that goes to sleep */
    Io = Send(1, 0);
    ASKED(1, PowerDeviceD3);
    HOST_CHECK(!Io->Starts);
    if (AskedRoutine)
        AskedRoutine(&Pdo[1], IRP_MN_SET_POWER, (POWER_STATE){.DeviceState = PowerDeviceD3}, AskedContext, &(IO_STATUS_BLOCK){.Status = STATUS_SUCCESS});
    COMPLETED(Sleep, STATUS_SUCCESS);
    ASKED(1, PowerDeviceD3);

    /* The system does not wait for the device when it wakes */
    Irp = SystemPower(PowerSystemWorking, PowerActionSleep);
    COMPLETED(Irp, STATUS_SUCCESS);
    ASKED(2, PowerDeviceD0);
    HOST_CHECK(!AskedRoutine);
    DevicePower(PowerDeviceD0);
    REST("power up");
    HOST_CHECK(Io->Starts == 1);
    End(Io, SRB_STATUS_SUCCESS);
    IDLE();
}

/* Without work the device sleeps on */
static VOID TestWakeWithoutWork(VOID)
{
    StartPort(DEPTH, 0);
    SystemPower(PowerSystemHibernate, PowerActionHibernate);
    ASKED(1, PowerDeviceD3);
    DevicePower(PowerDeviceD3);
    REST("power down");
    COMPLETED(SystemPower(PowerSystemWorking, PowerActionHibernate), STATUS_SUCCESS);
    ASKED(1, PowerDeviceD3);
    HOST_CHECK(!Send(1, 0)->Starts);
    ASKED(2, PowerDeviceD0);
}

/* The queue waits for something else than power */
static VOID TestWakeOfDeviceThatIsAwake(VOID)
{
    StartPort(DEPTH, 0);
    COMPLETED(SystemPower(PowerSystemWorking, PowerActionSleep), STATUS_SUCCESS);
    ASKED(0, 0);
    AtaReqFreezeQueue(&Devices[1], QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    HOST_CHECK(!Send(1, 0)->Starts);
    PENDING(SystemPower(PowerSystemSleeping3, PowerActionSleep));
    ASKED(1, PowerDeviceD3);
    COMPLETED(SystemPower(PowerSystemHibernate, PowerActionHibernate), STATUS_SUCCESS);
    COMPLETED(SystemPower(PowerSystemWorking, PowerActionSleep), STATUS_SUCCESS);
    ASKED(1, PowerDeviceD3);
}

static VOID TestShutdown(VOID)
{
    StartPort(DEPTH, 0);
    PENDING(SystemPower(PowerSystemShutdown, PowerActionShutdownOff));
    ASKED(1, PowerDeviceD3);
}
static VOID TestRestartOfSystem(VOID)
{
    StartPort(DEPTH, 0);
    PENDING(SystemPower(PowerSystemShutdown, PowerActionShutdownReset));
    ASKED(1, PowerDeviceD0);
    Devices[1].Common.SystemPowerState = PowerSystemWorking;
    PENDING(SystemPower(PowerSystemHibernate, PowerActionShutdownReset));
    ASKED(2, PowerDeviceD3);
}

static VOID TestFailedRequests(VOID)
{
    PIRP Irp;

    StartPort(DEPTH, 0);
    AskStatus = STATUS_INSUFFICIENT_RESOURCES;
    Irp = SystemPower(PowerSystemSleeping3, PowerActionSleep);
    COMPLETED(Irp, STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Devices[1].Common.RemoveLock.Common.IoCount == 1);
    AskStatus = STATUS_PENDING;
    COMPLETED(SystemPower(PowerSystemWorking, PowerActionSleep), STATUS_SUCCESS);

    Irp = SystemPower(PowerSystemSleeping3, PowerActionSleep);
    PENDING(Irp);
    if (AskedRoutine)
        AskedRoutine(&Pdo[1], IRP_MN_SET_POWER, (POWER_STATE){.DeviceState = PowerDeviceD3}, AskedContext, &(IO_STATUS_BLOCK){.Status = STATUS_NO_SUCH_DEVICE});
    COMPLETED(Irp, STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(Devices[1].Common.RemoveLock.Common.IoCount == 1);
}

static VOID TestOtherRequests(VOID)
{
    StartPort(DEPTH, 0);
    COMPLETED(Power(&Pdo[1], IRP_MN_QUERY_POWER, SystemPowerState, PowerSystemSleeping3, PowerActionSleep), STATUS_SUCCESS);
    COMPLETED(Power(&Pdo[1], IRP_MN_QUERY_POWER, DevicePowerState, PowerDeviceD3, PowerActionSleep), STATUS_SUCCESS);
    COMPLETED(Power(&Pdo[1], IRP_MN_WAIT_WAKE, 0, 0, PowerActionNone), STATUS_NOT_SUPPORTED);
    COMPLETED(Power(&Pdo[1], IRP_MN_POWER_SEQUENCE, 0, 0, PowerActionNone), STATUS_NOT_SUPPORTED);
    HOST_CHECK(Devices[1].Common.RemoveLock.Common.IoCount == 1);
    ASKED(0, 0);

    Devices[1].Device.DeviceFlags &= ~DEVICE_PNP_STARTED;
    COMPLETED(DevicePower(PowerDeviceD3), STATUS_SUCCESS);
    COMPLETED(SystemPower(PowerSystemSleeping3, PowerActionSleep), STATUS_SUCCESS);
    ASKED(0, 0);
    REST("a device that is not started");
    EXPECT("");
}

/* Nobody serves the queue of a device that is gone, and its removal waits for the request */
static VOID TestGoneDevice(VOID)
{
    PIRP Irp;

    StartPort(DEPTH, 0);
    Irp = DevicePower(PowerDeviceD3);
    IdentifyStatus[1] = DEV_STATUS_NO_DEVICE;
    ChangeLink();
    REST("the device goes");
    COMPLETED(Irp, STATUS_NO_SUCH_DEVICE);
    Devices[1].ReportedMissing = TRUE;
    Irp = DevicePower(PowerDeviceD3);
    REST("a request for a device that is gone");
    COMPLETED(Irp, STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(Devices[1].Common.RemoveLock.Common.IoCount == 1);
    Devices[1].Common.RemoveLock.Common.Removed = TRUE;
    Irp = DevicePower(PowerDeviceD3);
    COMPLETED(Irp, STATUS_DELETE_PENDING);
    HOST_CHECK(LastStatus == STATUS_DELETE_PENDING);
}

/* CHANNEL OBJECT **************************************************************/

static NTSTATUS StatusBelow;
static ULONG CallsBelow;
static NTSTATUS NTAPI LowerPower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    StatusBelow = Irp->IoStatus.Status;
    CallsBelow++;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}
static VOID TestChannelRequests(VOID)
{
    StartPort(DEPTH, 0);
    LowerDriver.MajorFunction[IRP_MJ_POWER] = LowerPower;
    COMPLETED(Power(&Fdo, IRP_MN_QUERY_POWER, SystemPowerState, PowerSystemSleeping3, PowerActionSleep), STATUS_SUCCESS);
    HOST_CHECK_MSG(CallsBelow == 1 && StatusBelow == STATUS_SUCCESS, "%u calls, status %x", CallsBelow, StatusBelow);
    COMPLETED(Power(&Fdo, IRP_MN_SET_POWER, SystemPowerState, PowerSystemSleeping3, PowerActionSleep), STATUS_SUCCESS);
    COMPLETED(Power(&Fdo, IRP_MN_WAIT_WAKE, 0, 0, PowerActionNone), STATUS_SUCCESS);
    HOST_CHECK_MSG(CallsBelow == 3 && StatusBelow == STATUS_NOT_SUPPORTED, "%u calls, status %x", CallsBelow, StatusBelow);
    HOST_CHECK(Channel.Common.RemoveLock.Common.IoCount == 1);
    Channel.Common.RemoveLock.Common.Removed = TRUE;
    COMPLETED(Power(&Fdo, IRP_MN_SET_POWER, SystemPowerState, PowerSystemWorking, PowerActionSleep), STATUS_DELETE_PENDING);
    HOST_CHECK(CallsBelow == 3);
}

int main(void)
{
    RUN_CASE(TestQueuedRequests);
    RUN_CASE(TestFlushCommand);
    RUN_CASE(TestRegisters);
    RUN_CASE(TestTwoRequests);
    RUN_CASE(TestRefusedCommands);
    RUN_CASE(TestPowerDownLosesLink);
    RUN_CASE(TestFlushLosesLink);
    RUN_CASE(TestPowerUpLosesLink);
    RUN_CASE(TestCommandWhilePowerDown);
    RUN_CASE(TestCommandWhileSystemSleeps);
    RUN_CASE(TestScanOfSleepingDevice);
    RUN_CASE(TestScanBeforeStart);
    RUN_CASE(TestDeviceRequests);
    RUN_CASE(TestSleep);
    RUN_CASE(TestWakeWithoutWork);
    RUN_CASE(TestWakeOfDeviceThatIsAwake);
    RUN_CASE(TestShutdown);
    RUN_CASE(TestRestartOfSystem);
    RUN_CASE(TestFailedRequests);
    RUN_CASE(TestOtherRequests);
    RUN_CASE(TestGoneDevice);
    RUN_CASE(TestChannelRequests);
    return HOST_CHECK_DONE();
}
