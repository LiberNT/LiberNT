/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A PS/2 keyboard and mouse work again after a sleep that made the controller forget its setup
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/input/i8042prt/i8042prt.h"
#include <hostrt.h>
#include <ucontext.h>

static UCHAR ReadPort(PUCHAR Port);
static VOID WritePort(PUCHAR Port, UCHAR Value);
#undef READ_PORT_UCHAR
#undef WRITE_PORT_UCHAR
#define READ_PORT_UCHAR ReadPort
#define WRITE_PORT_UCHAR WritePort

#include "drivers/input/i8042prt/i8042prt.c"
#include "drivers/input/i8042prt/keyboard.c"
#include "drivers/input/i8042prt/mouse.c"
#include "drivers/input/i8042prt/misc.c"
#include "drivers/input/i8042prt/packet.c"
#include "drivers/input/i8042prt/pnp.c"
#include "drivers/input/i8042prt/readwrite.c"
#include "drivers/input/i8042prt/sync_core.c"

#define DATA ((PUCHAR)0x60)
#define CONTROL ((PUCHAR)0x64)

ULONG i8042HwFlags;

/* The controller and the two devices behind it */
static struct { UCHAR Mode, Command; int Silent; ULONG Stuck, StuckAfterMode; int MouseSilent; BOOLEAN Busy, Endless; struct { UCHAR Value; BOOLEAN Mouse; } Out[64]; int Count; } Chip;
static struct { UCHAR Lights, Repeat, Command; int Refuse; } Keys;
static struct { UCHAR Id, Command, Rates[3]; BOOLEAN Streaming; int Resets; } Mice;

static I8042_DRIVER_EXTENSION DriverData;
#define Port DriverData.Port
static I8042_KEYBOARD_EXTENSION KeyboardFdo;
static I8042_MOUSE_EXTENSION MouseFdo;
static DEVICE_OBJECT KeyboardDevice, MouseDevice, Lower, MouseLower;
static DRIVER_OBJECT Driver, LowerDriver;
static KEYBOARD_INPUT_DATA KeyBuffer[8], LastKey;
static MOUSE_INPUT_DATA MouseBuffer[8], LastMove;
static int KeyCount, MoveCount, Locked, Deleted, Tries;
static ULONG StatusReads, LockedReads;
static BOOLEAN LateKey;

static VOID Answer(UCHAR Value, BOOLEAN Mouse);

/* A removal on another processor runs up to its first wait when the worker uses the controller for the SwitchAt-th time */
static ucontext_t Worker, Remover;
static char RemoverStack[256 * 1024];
static PDEVICE_OBJECT Unplugged;
static ULONG Accesses, SwitchAt, AccessesAfter;
static BOOLEAN InRemover, IsRemoverWaiting;

static VOID SurpriseRemove(PDEVICE_OBJECT Device);

static VOID RemoverThread(VOID)
{
    SurpriseRemove(Unplugged);
    AccessesAfter = Accesses;
    IsRemoverWaiting = InRemover = FALSE;
    setcontext(&Worker);
}

static VOID RunRemover(VOID)
{
    KIRQL Irql = HostIrql;
    int WasLocked = Locked;

    HostIrql = PASSIVE_LEVEL;
    Locked = 0;
    InRemover = TRUE;
    swapcontext(&Worker, &Remover);
    HostIrql = Irql;
    Locked = WasLocked;
}

static VOID SendSystemPower(PDEVICE_OBJECT Device, SYSTEM_POWER_STATE State);
static ULONG SleepAt;

static VOID SleepNow(VOID)
{
    KIRQL Irql = HostIrql;
    int WasLocked = Locked;

    Locked = 0;
    HostIrql = PASSIVE_LEVEL;
    SendSystemPower(&MouseDevice, PowerSystemSleeping3);
    SendSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    HostIrql = Irql;
    Locked = WasLocked;
}

static VOID CountAccess(VOID)
{
    if (SleepAt && --SleepAt == 0)
        SleepNow();
    if (++Accesses != SwitchAt)
        return;
    getcontext(&Remover);
    Remover.uc_stack.ss_sp = RemoverStack;
    Remover.uc_stack.ss_size = sizeof(RemoverStack);
    Remover.uc_link = NULL;
    makecontext(&Remover, RemoverThread, 0);
    RunRemover();
}

static VOID Answer(UCHAR Value, BOOLEAN Mouse)
{
    HOST_CHECK(Chip.Count < 64);
    Chip.Out[Chip.Count].Value = Value;
    Chip.Out[Chip.Count++].Mouse = Mouse;
}

/* A device whose clock is off keeps its bytes; the controller's own answers always come */
static int Next(VOID)
{
    int i;
    for (i = 0; i < Chip.Count; i++)
        if (!(Chip.Mode & (Chip.Out[i].Mouse ? CCB_MOUSE_DISAB : CCB_KBD_DISAB)) || Chip.Out[i].Mouse == 2)
            return i;
    return -1;
}

static UCHAR ReadPort(PUCHAR Address)
{
    int Index = Next();
    UCHAR Value;

    CountAccess();
    if (Address == CONTROL)
    {
        HOST_CHECK_MSG(++StatusReads < 1000000, "the status is read without end");
        LockedReads += Locked;
        if (Chip.Stuck)
        {
            Chip.Stuck--;
            return KBD_IBF;
        }
        return Chip.Endless ? KBD_OBF : Chip.Busy ? KBD_IBF : Index < 0 ? 0 : KBD_OBF | (Chip.Out[Index].Mouse == 1 ? MOU_OBF : 0);
    }
    HOST_CHECK(Address == DATA);
    if (Index < 0)
        return 0;
    Value = Chip.Out[Index].Value;
    memmove(&Chip.Out[Index], &Chip.Out[Index + 1], (--Chip.Count - Index) * sizeof(Chip.Out[0]));
    return Value;
}

static VOID ToKeyboard(UCHAR Value)
{
    UCHAR Command = Keys.Command;
    Keys.Command = 0;
    if (Keys.Refuse > 0)
    {
        Keys.Refuse--;
        Answer(KBD_RESEND, FALSE);
        return;
    }
    if (Command == KBD_CMD_SET_LEDS)
        Keys.Lights = Value;
    else if (Command == KBD_CMD_SET_TYPEMATIC)
        Keys.Repeat = Value;
    else
        Keys.Command = Value;
    Answer(KBD_ACK, FALSE);
}

static VOID ToMouse(UCHAR Value)
{
    UCHAR Command = Mice.Command;
    Mice.Command = 0;
    if (Chip.MouseSilent > 0)
    {
        Chip.MouseSilent--;
        return;
    }
    Answer(MOUSE_ACK, TRUE);
    if (Command == 0xF3)
    {
        Mice.Rates[0] = Mice.Rates[1];
        Mice.Rates[1] = Mice.Rates[2];
        Mice.Rates[2] = Value;
        if (Mice.Rates[0] == 200 && Mice.Rates[1] == 100 && Value == 80)
            Mice.Id = 3;
        if (Mice.Id == 3 && Mice.Rates[0] == 200 && Mice.Rates[1] == 200 && Value == 80)
            Mice.Id = 4;
        return;
    }
    if (Command == 0xE8)
        return;
    switch (Value)
    {
        case MOU_CMD_RESET:
            memset(&Mice.Id, 0, FIELD_OFFSET(__typeof__(Mice), Resets));
            Mice.Resets++;
            Answer(0xAA, TRUE);
            Answer(0, TRUE);
            break;
        case 0xF2: Answer(Mice.Id, TRUE); break;
        case 0xE9: Answer(0, TRUE); Answer(0, TRUE); Answer(0, TRUE); break;
        case MOU_ENAB: Mice.Streaming = TRUE; break;
        case 0xF3: case 0xE8: Mice.Command = Value; break;
    }
}

static VOID WritePort(PUCHAR Address, UCHAR Value)
{
    UCHAR Command = Chip.Command;

    CountAccess();
    if (Address == CONTROL)
    {
        switch (Value)
        {
            case KBD_READ_MODE:
                Tries++;
                if (Chip.Silent > 0)
                    Chip.Silent--;
                else
                    Answer(Chip.Mode, 2);
                break;
            case MOUSE_DISAB: Chip.Mode |= CCB_MOUSE_DISAB; break;
            case MOUSE_ENAB: Chip.Mode &= ~CCB_MOUSE_DISAB; break;
            case KBD_CLK_DISABLE: Chip.Mode |= CCB_KBD_DISAB; break;
            case KBD_CLK_ENABLE: Chip.Mode &= ~CCB_KBD_DISAB; break;
            default: Chip.Command = Value; break;
        }
        return;
    }
    HOST_CHECK(Address == DATA);
    Chip.Command = 0;
    if (Command == KBD_WRITE_MODE)
    {
        Chip.Mode = Value;
        Chip.Stuck = Chip.StuckAfterMode;
        Chip.StuckAfterMode = 0;
    }
    else if (Command == CTRL_WRITE_MOUSE)
        ToMouse(Value);
    else
        ToKeyboard(Value);
}

VOID KeStallExecutionProcessor(ULONG MicroSeconds) { (void)MicroSeconds; }
VOID i8042MouHandlePs2pp(PI8042_MOUSE_EXTENSION DeviceExtension, UCHAR Input) { (void)DeviceExtension; (void)Input; HOST_CHECK(0); }

KIRQL KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt)
{
    HOST_CHECK(Interrupt && !Locked);
    if (LateKey)
    {
        /* 0x24 is E on the keyboard, but J for whoever takes it for a translated byte */
        LateKey = FALSE;
        Answer(0x24, FALSE);
        i8042KbdInterruptService(Interrupt, &KeyboardFdo);
    }
    Locked = 1;
    return DISPATCH_LEVEL;
}

VOID KeReleaseInterruptSpinLock(PKINTERRUPT Interrupt, KIRQL OldIrql)
{
    HOST_CHECK(Interrupt && OldIrql == DISPATCH_LEVEL && Locked);
    Locked = 0;
}

static VOID NTAPI TakeKeys(PDEVICE_OBJECT Object, PKEYBOARD_INPUT_DATA Start, PKEYBOARD_INPUT_DATA End, PULONG Count)
{
    (void)Object;
    *Count = (ULONG)(End - Start);
    KeyCount += *Count;
    LastKey = End[-1];
}

static VOID NTAPI TakeMoves(PDEVICE_OBJECT Object, PMOUSE_INPUT_DATA Start, PMOUSE_INPUT_DATA End, PULONG Count)
{
    (void)Object;
    *Count = (ULONG)(End - Start);
    MoveCount += *Count;
    LastMove = End[-1];
}

BOOLEAN KeInsertQueueDpc(PRKDPC Dpc, PVOID Argument1, PVOID Argument2)
{
    (void)Argument1;
    (void)Argument2;
    Dpc->DpcData = (PVOID)1;
    return TRUE;
}

/* Interrupts and their DPCs until the devices have nothing more to say */
static VOID Interrupts(VOID)
{
    KIRQL Old = HostIrql;
    int i, Index;
    for (i = 0; i < 1000 && (Index = Next()) >= 0; i++)
    {
        BOOLEAN Mouse = Chip.Out[Index].Mouse != 0;
        PKDPC Dpc = Mouse ? &MouseFdo.DpcMouse : &KeyboardFdo.DpcKeyboard;
        if (!(Chip.Mode & (Mouse ? CCB_MOUSE_INT_ENAB : CCB_KBD_INT_ENAB)))
            break;
        HOST_CHECK(!Locked);
        HostIrql = DISPATCH_LEVEL;
        if (Mouse)
            i8042MouInterruptService((PKINTERRUPT)1, &MouseFdo);
        else
            i8042KbdInterruptService((PKINTERRUPT)1, &KeyboardFdo);
        if (Dpc->DpcData)
        {
            Dpc->DpcData = NULL;
            Dpc->DeferredRoutine(Dpc, Dpc->DeferredContext, NULL, NULL);
        }
        HostIrql = Old;
    }
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    DISPATCHER_HEADER *Header = Object;
    (void)WaitReason;
    (void)WaitMode;
    (void)Alertable;
    (void)Timeout;
    HOST_CHECK(!Locked && HostIrql == PASSIVE_LEVEL);
    while (InRemover && Header->SignalState <= 0)
    {
        IsRemoverWaiting = TRUE;
        InRemover = FALSE;
        swapcontext(&Remover, &Worker);
    }
    if (Object != &Port.PnpMutex && !InRemover)
    {
        Interrupts();
        if (Header->SignalState <= 0)
            HostRunWorkItems();
    }
    HOST_CHECK_MSG(Header->SignalState > 0, "wait that nothing ends");
    if (Object == &Port.PnpMutex || Object == &KeyboardFdo.Common.ResumeSemaphore || Object == &MouseFdo.Common.ResumeSemaphore)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

PIRP IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength,
                                   BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK IoStatus)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    (void)Device;
    HOST_CHECK(Internal && !Output && !OutputLength);
    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Irp->AssociatedIrp.SystemBuffer = Input;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatus;
    return Irp;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT Object, ULONG Size, PUNICODE_STRING Name, DEVICE_TYPE Type, ULONG Characteristics, BOOLEAN Exclusive,
                        PDEVICE_OBJECT *Device)
{
    (void)Name;
    (void)Type;
    (void)Characteristics;
    (void)Exclusive;
    HOST_CHECK(Size >= sizeof(KeyboardFdo) && Size >= sizeof(MouseFdo));
    *Device = KeyboardDevice.DriverObject ? &MouseDevice : &KeyboardDevice;
    HOST_CHECK(!(*Device)->DriverObject);
    (*Device)->DriverObject = Object;
    (*Device)->DeviceExtension = *Device == &KeyboardDevice ? (PVOID)&KeyboardFdo : (PVOID)&MouseFdo;
    (*Device)->StackSize = 2;
    return STATUS_SUCCESS;
}

VOID IoDeleteDevice(PDEVICE_OBJECT Device)
{
    HOST_CHECK_MSG(!HostQueuedWorkItems(), "the device goes away before its work is done");
    HostRunWorkItems();
    Device->DriverObject = NULL;
    Deleted++;
}

VOID IoDisconnectInterrupt(PKINTERRUPT Interrupt) { HOST_CHECK(Interrupt && !Locked); }

PVOID IoGetDriverObjectExtension(PDRIVER_OBJECT Object, PVOID Id)
{
    (void)Object;
    (void)Id;
    return &DriverData;
}

static NTSTATUS NTAPI LowerPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    (void)Device;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI LowerPower(PDEVICE_OBJECT Device, PIRP Irp)
{
    (void)Device;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static IO_STATUS_BLOCK Result;

static VOID SendSystemPower(PDEVICE_OBJECT Device, SYSTEM_POWER_STATE State)
{
    PIRP Irp = HostAllocateIrp(3);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    Result.Status = STATUS_PENDING;
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    Irp->UserIosb = &Result;
    PoCallDriver(Device, Irp);
}

static VOID SetSystemPower(PDEVICE_OBJECT Device, SYSTEM_POWER_STATE State)
{
    ULONG Before = HostCompletedIrps;

    SendSystemPower(Device, State);
    HostRunWorkItems();
    HOST_CHECK_MSG(HostCompletedIrps > Before && Result.Status == STATUS_SUCCESS, "power request not completed");
    Interrupts();
    HOST_CHECK(Port.PnpMutex.Header.SignalState == 1 && !Locked);
    HOST_CHECK(State == PowerSystemWorking || !HostTimerSet(&((PFDO_DEVICE_EXTENSION)Device->DeviceExtension)->RetryTimer));
}

static BOOLEAN IsRetryDue(PDEVICE_OBJECT Device)
{
    return HostTimerSet(&((PFDO_DEVICE_EXTENSION)Device->DeviceExtension)->RetryTimer);
}

static VOID QueueRetry(PDEVICE_OBJECT Device)
{
    PFDO_DEVICE_EXTENSION Fdo = Device->DeviceExtension;

    HOST_CHECK(IsRetryDue(Device));
    if (!IsRetryDue(Device))
        return;
    HostExpireTimer(&Fdo->RetryTimer);
    HOST_CHECK(Fdo->RetryDpc.DpcData != NULL);
    HostRunDpc(&Fdo->RetryDpc);
}

/* Lets both devices retry in turn until neither wants to, and returns how often they did */
static int Retry(PDEVICE_OBJECT First, PDEVICE_OBJECT Second)
{
    ULONGLONG Total[2] = { 0 };
    int i, Count = 0;

    while (Count < 100 && (IsRetryDue(First) || IsRetryDue(Second)))
    {
        for (i = 0; i < 2; i++)
        {
            PDEVICE_OBJECT Device = i ? Second : First;
            if (!IsRetryDue(Device))
                continue;
            Total[i] += (ULONGLONG)-(LONGLONG)((PFDO_DEVICE_EXTENSION)Device->DeviceExtension)->RetryTimer.DueTime.QuadPart / 10000;
            QueueRetry(Device);
            HostRunWorkItems();
            Interrupts();
            Count++;
            HOST_CHECK(Port.PnpMutex.Header.SignalState == 1 && !Locked);
        }
    }
    HOST_CHECK_MSG(Count <= 21 && Total[0] <= 102400 && Total[1] <= 102400, "%d retries over %llu and %llu ms", Count,
                   (unsigned long long)Total[0], (unsigned long long)Total[1]);
    return Count;
}

static VOID Remove(PDEVICE_OBJECT Device)
{
    PIRP Irp = HostAllocateIrp(3);
    int Before = Deleted;

    IoGetNextIrpStackLocation(Irp)->MajorFunction = IRP_MJ_PNP;
    IoGetNextIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    IoCallDriver(Device, Irp);
    HOST_CHECK(Deleted == Before + 1 && Port.PnpMutex.Header.SignalState == 1 && !Locked);
}

static VOID SurpriseRemove(PDEVICE_OBJECT Device)
{
    PIRP Irp = HostAllocateIrp(3);
    ULONG Before = HostCompletedIrps;

    IoGetNextIrpStackLocation(Irp)->MajorFunction = IRP_MJ_PNP;
    IoGetNextIrpStackLocation(Irp)->MinorFunction = IRP_MN_SURPRISE_REMOVAL;
    IoCallDriver(Device, Irp);
    HOST_CHECK(HostCompletedIrps > Before);
}

/* The way the machine is before a sleep: started, lights on, wheel mouse running */
static VOID Start(BOOLEAN WithMouse)
{
    memset(&Chip, 0, sizeof(Chip));
    memset(&Keys, 0, sizeof(Keys));
    memset(&Mice, 0, sizeof(Mice));
    memset(&Port, 0, sizeof(Port));
    KeyboardDevice.DriverObject = MouseDevice.DriverObject = NULL;
    KeyCount = MoveCount = 0;
    HostIrql = PASSIVE_LEVEL;

    Driver.MajorFunction[IRP_MJ_POWER] = i8042Power;
    Driver.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = i8042InternalDeviceControl;
    Driver.DriverStartIo = i8042StartIo;
    Driver.MajorFunction[IRP_MJ_PNP] = i8042Pnp;
    LowerDriver.MajorFunction[IRP_MJ_POWER] = LowerPower;
    LowerDriver.MajorFunction[IRP_MJ_PNP] = LowerPnp;
    Lower.DriverObject = MouseLower.DriverObject = &LowerDriver;
    Lower.AttachedDevice = MouseLower.AttachedDevice = NULL;
    InitializeListHead(&DriverData.DeviceListHead);
    KeInitializeSpinLock(&DriverData.DeviceListLock);
    HOST_CHECK(i8042AddDevice(&Driver, &Lower) == STATUS_SUCCESS && i8042AddDevice(&Driver, &MouseLower) == STATUS_SUCCESS);
    KeInitializeDeviceQueue(&KeyboardDevice.DeviceQueue);

    KeInitializeMutex(&Port.PnpMutex, 0);
    KeInitializeTimer(&Port.PacketTimer);
    KeInitializeDpc(&Port.PacketTimeoutDpc, i8042PacketTimeoutDpc, &Port);
    Port.DataPort = DATA;
    Port.ControlPort = CONTROL;
    Port.Settings.PollingIterations = 100;
    Port.Settings.PollStatusIterations = 10;
    Port.Settings.ResendIterations = 3;
    Port.Settings.KeyboardDataQueueSize = 8;
    Port.Settings.MouseDataQueueSize = 8;
    Port.Settings.SampleRate = 60;
    Port.Settings.MouseResolution = 3;
    Port.Settings.MouseSynchIn100ns = 10000000;
    Port.HighestDIRQLInterrupt = Port.KeyboardInterrupt.Object = (PKINTERRUPT)1;
    Port.KeyboardExtension = &KeyboardFdo;
    Port.Flags = KEYBOARD_PRESENT | KEYBOARD_CONNECTED | KEYBOARD_STARTED | KEYBOARD_INITIALIZED;

    KeyboardFdo.Common.Type = Keyboard;
    KeyboardFdo.KeyboardBuffer = KeyBuffer;
    KeyboardFdo.KeyboardData.ClassService = (PVOID)TakeKeys;
    KeyboardFdo.KeyboardHook.QueueKeyboardPacket = i8042KbdQueuePacket;
    KeyboardFdo.KeyboardHook.CallContext = &KeyboardFdo;
    KeyboardFdo.KeyboardIndicators.LedFlags = KEYBOARD_NUM_LOCK_ON;
    KeInitializeDpc(&KeyboardFdo.DpcKeyboard, i8042KbdDpcRoutine, &KeyboardFdo);
    i8042InitializeKeyboardAttributes(&KeyboardFdo);
    KeyboardFdo.KeyboardTypematic.Rate = 30;
    KeyboardFdo.KeyboardTypematic.Delay = 250;

    MouseFdo.Common.Type = Mouse;
    MouseFdo.MouseBuffer = MouseBuffer;
    MouseFdo.MouseData.ClassService = (PVOID)TakeMoves;
    MouseFdo.MouseHook.IsrWritePort = i8042MouIsrWritePort;
    MouseFdo.MouseHook.QueueMousePacket = i8042MouQueuePacket;
    MouseFdo.MouseHook.CallContext = &MouseFdo;
    KeInitializeDpc(&MouseFdo.DpcMouse, i8042MouDpcRoutine, &MouseFdo);
    KeInitializeDpc(&MouseFdo.DpcMouseTimeout, i8042DpcRoutineMouseTimeout, &MouseFdo);
    KeInitializeTimer(&MouseFdo.TimerMouseTimeout);

    Chip.Mode = CCB_TRANSLATE | CCB_SYSTEM_FLAG | CCB_KBD_INT_ENAB | CCB_MOUSE_DISAB;
    if (WithMouse)
    {
        Port.MouseExtension = &MouseFdo;
        Port.MouseInterrupt.Object = (PKINTERRUPT)2;
        Port.Flags |= MOUSE_PRESENT | MOUSE_CONNECTED | MOUSE_STARTED | MOUSE_INITIALIZED;
        Chip.Mode ^= CCB_MOUSE_DISAB | CCB_MOUSE_INT_ENAB;
        MouseFdo.MouseState = MouseResetting;
        MouseFdo.MouseResetState = ExpectingReset;
        i8042IsrWritePort(&Port, MOU_CMD_RESET, CTRL_WRITE_MOUSE);
        Interrupts();
        HOST_CHECK(MouseFdo.MouseState == MouseIdle && Mice.Streaming && Mice.Id == 4);
    }
    Keys.Lights = KBD_LED_NUM;
}

static VOID LosePower(UCHAR Mode)
{
    memset(&Chip, 0, sizeof(Chip));
    memset(&Keys, 0, sizeof(Keys));
    memset(&Mice, 0, FIELD_OFFSET(__typeof__(Mice), Resets));
    Chip.Mode = Mode;
}

static VOID PressEnter(const char *What)
{
    int Before = KeyCount;
    /* 0x5A is what the keyboard sends; the controller makes 0x1C of it only while translation is on */
    Answer((Chip.Mode & CCB_TRANSLATE) ? 0x1C : 0x5A, FALSE);
    Interrupts();
    HOST_CHECK_MSG(KeyCount == Before + 1 && LastKey.MakeCode == 0x1C && LastKey.Flags == KEY_MAKE, "%s: Enter does not arrive", What);
}

static VOID MoveMouse(const char *What)
{
    int Before = MoveCount;
    if (Mice.Streaming)
    {
        Answer(0x08, TRUE);
        Answer(5, TRUE);
        Answer(0, TRUE);
        if (Mice.Id)
            Answer(0, TRUE);
    }
    Interrupts();
    HOST_CHECK_MSG(MoveCount == Before + 1 && LastMove.LastX == 5, "%s: a mouse move does not arrive", What);
}

/* No worker of a device that is gone may use the controller, whether it is queued, running or due, and its wake still ends */
static ULONG RemoveBySurprise(PDEVICE_OBJECT Gone, BOOLEAN IsRetry, ULONG At)
{
    PDEVICE_OBJECT Stays = Gone == &MouseDevice ? &KeyboardDevice : &MouseDevice;
    ULONG Used;

    Start(TRUE);
    SetSystemPower(&MouseDevice, PowerSystemSleeping3);
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    LosePower(0);
    Chip.Silent = IsRetry ? 1 : 0;
    SendSystemPower(Gone, PowerSystemWorking);
    if (IsRetry)
    {
        HostRunWorkItems();
        QueueRetry(Gone);
    }
    HOST_CHECK(HostQueuedWorkItems() == 1);
    Unplugged = Gone;
    Accesses = 0;
    SwitchAt = At;
    if (At == 0)
    {
        SurpriseRemove(Gone);
        AccessesAfter = Accesses;
    }
    HostRunWorkItems();
    if (IsRemoverWaiting)
        RunRemover();
    HOST_CHECK(!IsRemoverWaiting);
    Used = Accesses;
    if (At <= Used)
        HOST_CHECK_MSG(Used == AccessesAfter, "%s worker at %u: the controller is used %u times after the %s is gone",
                       IsRetry ? "retry" : "first", At, Used - AccessesAfter, Gone == &MouseDevice ? "mouse" : "keyboard");
    SwitchAt = 0;
    HOST_CHECK_MSG(Result.Status == STATUS_SUCCESS && !IsRetryDue(Gone) && !HostQueuedWorkItems(), "work is left for a device that is gone");
    Interrupts();
    SetSystemPower(Stays, PowerSystemWorking);
    HOST_CHECK(!IsRetryDue(Gone));
    if (Gone == &MouseDevice)
        PressEnter("after the mouse was unplugged");
    else
        MoveMouse("after the keyboard was unplugged");
    Remove(Gone);
    Remove(Stays);
    return Used;
}

static VOID Sleep(PDEVICE_OBJECT First, PDEVICE_OBJECT Second, UCHAR Mode)
{
    SetSystemPower(Second, PowerSystemSleeping3);
    SetSystemPower(First, PowerSystemSleeping3);
    LosePower(Mode);
    SetSystemPower(First, PowerSystemWorking);
    SetSystemPower(Second, PowerSystemWorking);
}

int main(void)
{
    static const UCHAR Modes[] = { CCB_KBD_INT_ENAB | CCB_MOUSE_INT_ENAB, CCB_KBD_DISAB | CCB_MOUSE_DISAB, 0 };
    ULONG i;
    ULONG Memory = 0;
    int Resets;

    for (i = 0; i < 6; i++)
    {
        PDEVICE_OBJECT First = i & 1 ? &MouseDevice : &KeyboardDevice, Second = i & 1 ? &KeyboardDevice : &MouseDevice;
        Start(TRUE);
        PressEnter("before the sleep");
        MoveMouse("before the sleep");
        Sleep(First, Second, Modes[i / 2]);
        PressEnter("after the sleep");
        MoveMouse("after the sleep");
        HOST_CHECK_MSG(Keys.Lights == KBD_LED_NUM, "lights %x after the sleep", Keys.Lights);
        HOST_CHECK_MSG(Keys.Repeat == i8042KbdTypematicByte(&KeyboardFdo.KeyboardTypematic), "repeat rate %x after the sleep", Keys.Repeat);
        HOST_CHECK_MSG(Mice.Id == 4 && Mice.Resets == 2, "mouse type %u after %d resets", Mice.Id, Mice.Resets);
        Sleep(Second, First, Modes[i / 2]);
        PressEnter("after a second sleep");
        MoveMouse("after a second sleep");
    }

    /* Half a mouse packet and half a key are forgotten with the power */
    Start(TRUE);
    Answer(0x08, TRUE);
    Answer(0xE0, FALSE);
    Interrupts();
    Sleep(&KeyboardDevice, &MouseDevice, Modes[0]);
    PressEnter("after a sleep in the middle of a key");
    MoveMouse("after a sleep in the middle of a packet");

    /* A byte that waits in the controller is not taken for its mode */
    Start(TRUE);
    SetSystemPower(&MouseDevice, PowerSystemSleeping3);
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    LosePower(0);
    Answer(0xFF, FALSE);
    SetSystemPower(&KeyboardDevice, PowerSystemWorking);
    SetSystemPower(&MouseDevice, PowerSystemWorking);
    HOST_CHECK_MSG(Chip.Mode == (CCB_TRANSLATE | CCB_SYSTEM_FLAG | CCB_KBD_INT_ENAB | CCB_MOUSE_INT_ENAB), "mode %02x", Chip.Mode);
    PressEnter("after a waiting byte");

    /* A key pressed before the controller is set up comes untranslated: 0x24 is E, translated it would be J */
    Start(TRUE);
    SetSystemPower(&MouseDevice, PowerSystemSleeping3);
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    LosePower(Modes[0]);
    Answer(0x24, FALSE);
    Answer(0xF0, FALSE);
    Answer(0x24, FALSE);
    Interrupts();
    HOST_CHECK_MSG(KeyCount == 0, "%d wrong keys while the machine wakes", KeyCount);
    SetSystemPower(&KeyboardDevice, PowerSystemWorking);
    SetSystemPower(&MouseDevice, PowerSystemWorking);
    HOST_CHECK(KeyCount == 0);
    PressEnter("after a key while the machine wakes");

    /* Without a mouse its port stays off */
    Start(FALSE);
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    LosePower(Modes[0]);
    SetSystemPower(&KeyboardDevice, PowerSystemWorking);
    PressEnter("without a mouse");
    HOST_CHECK(Mice.Resets == 0 && (Chip.Mode & CCB_MOUSE_DISAB));

    /* A machine whose mouse must not be reset again */
    Start(TRUE);
    i8042HwFlags = FL_INITHACK;
    Resets = Mice.Resets;
    Sleep(&KeyboardDevice, &MouseDevice, Modes[1]);
    PressEnter("on a machine without the second reset");
    HOST_CHECK(Mice.Streaming && Mice.Resets == Resets);
    i8042HwFlags = 0;

    /* The mouse does not answer at first, or the controller is busy when the mouse is due; the keyboard works meanwhile */
    for (i = 0; i < 8; i++)
    {
        PDEVICE_OBJECT First = i & 1 ? &MouseDevice : &KeyboardDevice, Second = i & 1 ? &KeyboardDevice : &MouseDevice;
        const char *What = i & 2 ? "a mouse that answers late" : "a controller that is busy when the mouse is due";

        Start(TRUE);
        i8042HwFlags = i & 6 ? FL_INITHACK : 0;
        SetSystemPower(&MouseDevice, PowerSystemSleeping3);
        SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
        LosePower(Modes[0]);
        if (i & 2)
            Chip.MouseSilent = 2;
        else
            Chip.StuckAfterMode = Port.Settings.PollingIterations * (i8042HwFlags ? 2 : 1) + 2;
        SetSystemPower(First, PowerSystemWorking);
        SetSystemPower(Second, PowerSystemWorking);
        PressEnter(What);
        HOST_CHECK_MSG(Keys.Lights == KBD_LED_NUM, "%s: lights %x", What, Keys.Lights);
        Retry(First, Second);
        HOST_CHECK_MSG(Mice.Streaming, "%s: the mouse stays dead", What);
        PressEnter(What);
        i8042HwFlags = 0;
    }

    /* A mouse that never answers again is given up, and the keyboard is left alone */
    Start(TRUE);
    i8042HwFlags = FL_INITHACK;
    SetSystemPower(&MouseDevice, PowerSystemSleeping3);
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    LosePower(Modes[0]);
    Chip.MouseSilent = 1000;
    SetSystemPower(&KeyboardDevice, PowerSystemWorking);
    SetSystemPower(&MouseDevice, PowerSystemWorking);
    Tries = 0;
    HOST_CHECK(Retry(&KeyboardDevice, &MouseDevice) == 10);
    HOST_CHECK_MSG(Tries == 0, "the mode of the keyboard is set %d times for the mouse", Tries);
    PressEnter("after the mouse was given up");
    i8042HwFlags = 0;

    /* The system sleeps again at any moment of a later try */
    for (i = 1; i < 400; i++)
    {
        PDEVICE_OBJECT Tries = i & 1 ? &MouseDevice : &KeyboardDevice, Other = i & 1 ? &KeyboardDevice : &MouseDevice;

        Start(TRUE);
        SetSystemPower(&MouseDevice, PowerSystemSleeping3);
        SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
        LosePower(0);
        Chip.Silent = 1;
        SetSystemPower(Tries, PowerSystemWorking);
        QueueRetry(Tries);
        SleepAt = i;
        HostRunWorkItems();
        if (SleepAt)
        {
            SleepAt = 0;
            Remove(&KeyboardDevice);
            Remove(&MouseDevice);
            break;
        }
        LosePower(Modes[0]);
        SetSystemPower(Tries, PowerSystemWorking);
        SetSystemPower(Other, PowerSystemWorking);
        PressEnter("after a sleep during a later try");
        MoveMouse("after a sleep during a later try");
        Remove(&KeyboardDevice);
        Remove(&MouseDevice);
    }
    HOST_CHECK_MSG(i > 20 && i < 400, "%u moments", i);

    /* The keyboard refuses its lights at first, or always */
    for (i = 0; i < 2; i++)
    {
        Start(TRUE);
        SetSystemPower(&MouseDevice, PowerSystemSleeping3);
        SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
        LosePower(Modes[0]);
        Keys.Refuse = i ? 100000 : (int)Port.Settings.ResendIterations + 1;
        SetSystemPower(&KeyboardDevice, PowerSystemWorking);
        SetSystemPower(&MouseDevice, PowerSystemWorking);
        HOST_CHECK(Keys.Lights == 0);
        Retry(&KeyboardDevice, &MouseDevice);
        if (i == 0)
            HOST_CHECK_MSG(Keys.Lights == KBD_LED_NUM && Keys.Repeat == i8042KbdTypematicByte(&KeyboardFdo.KeyboardTypematic),
                           "lights %x and repeat rate %x after a retry", Keys.Lights, Keys.Repeat);
        PressEnter("after the lights were refused");
        MoveMouse("after the lights were refused");
    }

    /* Nobody waits for a busy controller with the interrupts held */
    Start(TRUE);
    SetSystemPower(&MouseDevice, PowerSystemSleeping3);
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    LosePower(Modes[0]);
    Chip.Busy = TRUE;
    LockedReads = 0;
    SetSystemPower(&KeyboardDevice, PowerSystemWorking);
    SetSystemPower(&MouseDevice, PowerSystemWorking);
    Retry(&KeyboardDevice, &MouseDevice);
    HOST_CHECK_MSG(LockedReads == 0, "a busy controller is read %u times with the interrupts held", LockedReads);

    /* Working again without a sleep leaves a running mouse alone */
    Start(TRUE);
    Resets = Mice.Resets;
    SetSystemPower(&MouseDevice, PowerSystemWorking);
    HOST_CHECK(Mice.Resets == Resets);
    MoveMouse("without a sleep");

    /* A controller that has no interrupt yet is left alone */
    Start(FALSE);
    Port.HighestDIRQLInterrupt = NULL;
    Port.Flags = 0;
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    SetSystemPower(&KeyboardDevice, PowerSystemWorking);
    HOST_CHECK(Chip.Count == 0);

    /* Waking needs no memory, whichever request for it would fail */
    for (i = 0; i < 8; i++)
    {
        Start(i & 1);
        PressEnter("before a sleep without memory");
        SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
        if (i >= 4)
            LosePower(Modes[0]);
        HostPoolFailAfter = (i & 3) / 2;
        SetSystemPower(&KeyboardDevice, PowerSystemWorking);
        HostPoolFailAfter = -1;
        PressEnter("after a wake without memory");
        PressEnter("the second key after a wake without memory");
        HOST_CHECK_MSG(Keys.Lights == KBD_LED_NUM, "lights %x after a wake without memory", Keys.Lights);
        if (i & 1)
            MoveMouse("after a wake without memory");
    }

    /* A byte that comes just before the controller is set up is still untranslated */
    Start(FALSE);
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    LosePower(Modes[0]);
    LateKey = TRUE;
    SetSystemPower(&KeyboardDevice, PowerSystemWorking);
    HOST_CHECK_MSG(!LateKey && KeyCount == 0, "%d wrong keys just before the setup", KeyCount);
    PressEnter("after a key just before the setup");

    /* A controller that answers late is set up later, and one that never does is left alone after a while */
    for (i = 0; i <= 30 * 2 + 1; i++)
    {
        PDEVICE_OBJECT First = i & 1 ? &MouseDevice : &KeyboardDevice, Second = i & 1 ? &KeyboardDevice : &MouseDevice;
        int Failures = i / 2;
        Start(TRUE);
        SetSystemPower(&MouseDevice, PowerSystemSleeping3);
        SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
        LosePower(Modes[0]);
        Chip.Silent = Failures;
        Tries = 0;
        SetSystemPower(First, PowerSystemWorking);
        SetSystemPower(Second, PowerSystemWorking);
        HOST_CHECK_MSG((IsRetryDue(First) || IsRetryDue(Second)) == (Failures > 0), "%d failures and no retry", Failures);
        Retry(First, Second);
        if (Failures >= 22)
        {
            HOST_CHECK_MSG(Tries == 22 && Port.ControllerFailed, "tried %d times", Tries);
            Sleep(First, Second, Modes[0]);
            HOST_CHECK(!IsRetryDue(First) && !IsRetryDue(Second));
        }
        HOST_CHECK_MSG(!Port.ControllerFailed && Keys.Lights == KBD_LED_NUM &&
                       Keys.Repeat == i8042KbdTypematicByte(&KeyboardFdo.KeyboardTypematic), "%d failures: lights %x", Failures, Keys.Lights);
        PressEnter("after a late controller");
        MoveMouse("after a late controller");
        HOST_CHECK_MSG(Mice.Id == 4, "%d failures: mouse type %u", Failures, Mice.Id);
    }

    /* A controller that takes no command at first */
    Start(TRUE);
    SetSystemPower(&MouseDevice, PowerSystemSleeping3);
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    LosePower(Modes[0]);
    Chip.Busy = TRUE;
    SetSystemPower(&KeyboardDevice, PowerSystemWorking);
    SetSystemPower(&MouseDevice, PowerSystemWorking);
    HOST_CHECK(IsRetryDue(&KeyboardDevice) && IsRetryDue(&MouseDevice));
    Chip.Busy = FALSE;
    Retry(&KeyboardDevice, &MouseDevice);
    PressEnter("after a busy controller");
    MoveMouse("after a busy controller");
    HOST_CHECK(Keys.Lights == KBD_LED_NUM);

    /* A controller that stays busy, or never runs out of bytes, does not stop the machine */
    for (i = 0; i < 2; i++)
    {
        Start(FALSE);
        Chip.Busy = i == 0;
        Chip.Endless = i == 1;
        StatusReads = 0;
        i8042Flush(&Port);
        HOST_CHECK_MSG(StatusReads <= Port.Settings.PollingIterations + 1, "%u reads of the status", StatusReads);
    }

    /* The next sleep ends the retries, also one that is queued */
    for (i = 0; i < 2; i++)
    {
        Start(TRUE);
        SetSystemPower(&MouseDevice, PowerSystemSleeping3);
        SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
        LosePower(Modes[0]);
        Chip.Silent = 100;
        SetSystemPower(&KeyboardDevice, PowerSystemWorking);
        SetSystemPower(&MouseDevice, PowerSystemWorking);
        if (i)
            QueueRetry(&KeyboardDevice);
        SendSystemPower(&KeyboardDevice, PowerSystemSleeping3);
        Tries = 0;
        HostRunWorkItems();
        HOST_CHECK_MSG(Tries == 0 && !IsRetryDue(&KeyboardDevice), "the controller is used in the sleep");
        SetSystemPower(&MouseDevice, PowerSystemSleeping3);
        LosePower(Modes[0]);
        SetSystemPower(&KeyboardDevice, PowerSystemWorking);
        SetSystemPower(&MouseDevice, PowerSystemWorking);
        HOST_CHECK(!IsRetryDue(&KeyboardDevice) && !IsRetryDue(&MouseDevice));
        PressEnter("after a sleep that ended the retries");
        MoveMouse("after a sleep that ended the retries");
    }

    /* Many sleeps use the same memory */
    Start(TRUE);
    for (i = 0; i < 50; i++)
    {
        Sleep(&KeyboardDevice, &MouseDevice, Modes[i % 3]);
        PressEnter("after many sleeps");
        MoveMouse("after many sleeps");
        if (i == 0)
            Memory = HostPoolAllocations - HostPoolFrees;
    }
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Memory, "sleeps keep memory");

    /* A device can go while it sleeps, and while its wake waits for a worker */
    for (i = 0; i < 8; i++)
    {
        PDEVICE_OBJECT Gone = i & 1 ? &MouseDevice : &KeyboardDevice, Stays = i & 1 ? &KeyboardDevice : &MouseDevice;
        Memory = HostPoolAllocations - HostPoolFrees;
        Start(TRUE);
        SetSystemPower(&MouseDevice, PowerSystemSleeping3);
        SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
        LosePower(Modes[0]);
        if (i >= 4)
            Chip.Silent = 1;
        if (i >= 2)
            SendSystemPower(Gone, PowerSystemWorking);
        if (i >= 4)
        {
            HostRunWorkItems();
            HOST_CHECK(IsRetryDue(Gone));
        }
        if (i >= 6)
            QueueRetry(Gone);
        Remove(Gone);
        HOST_CHECK_MSG(i < 2 || Result.Status == STATUS_SUCCESS, "the wake of a removed device is lost");
        SetSystemPower(Stays, PowerSystemWorking);
        if (i & 1)
            PressEnter("after the mouse was removed");
        else
            MoveMouse("after the keyboard was removed");
        Remove(Stays);
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Memory, "a removed device keeps memory");
    }

    for (i = 0; i < 4; i++)
    {
        PDEVICE_OBJECT Gone = i & 1 ? &MouseDevice : &KeyboardDevice;
        ULONG At, Most = 1;

        for (At = 0; At <= Most; At++)
            Most = max(Most, RemoveBySurprise(Gone, i >= 2, At));
        HOST_CHECK_MSG(At > 10, "the worker uses the controller only %u times", At);
    }

    /* A device that is unplugged while it sleeps is not set up after the sleep */
    Start(TRUE);
    SetSystemPower(&MouseDevice, PowerSystemSleeping3);
    SetSystemPower(&KeyboardDevice, PowerSystemSleeping3);
    SurpriseRemove(&KeyboardDevice);
    Accesses = 0;
    SetSystemPower(&KeyboardDevice, PowerSystemWorking);
    HOST_CHECK_MSG(!Accesses, "the controller is used %u times for a device that is gone", Accesses);
    SetSystemPower(&MouseDevice, PowerSystemWorking);
    Remove(&KeyboardDevice);
    Remove(&MouseDevice);

    /* A device without memory for its wake is not added */
    for (i = 0; i < 4; i++)
    {
        KeyboardDevice.DriverObject = MouseDevice.DriverObject = NULL;
        Lower.AttachedDevice = NULL;
        InitializeListHead(&DriverData.DeviceListHead);
        Memory = HostPoolAllocations - HostPoolFrees;
        Resets = Deleted;
        HostPoolFailAfter = i;
        if (i8042AddDevice(&Driver, &Lower) == STATUS_SUCCESS)
        {
            HOST_CHECK(i == 3 && !IsListEmpty(&DriverData.DeviceListHead));
        }
        else
        {
            HOST_CHECK(i < 3 && Deleted == Resets + 1 && IsListEmpty(&DriverData.DeviceListHead));
            HOST_CHECK(HostPoolAllocations - HostPoolFrees == Memory);
        }
        HostPoolFailAfter = -1;
    }
    return HOST_CHECK_DONE();
}
