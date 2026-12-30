/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB controller interrupts, their DPC, soft interrupts and the end of endpoint state changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define ENDPOINTS 4

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipes[ENDPOINTS];
static PUSBPORT_ENDPOINT Endpoints[ENDPOINTS];
static PKINTERRUPT InterruptObject = (PKINTERRUPT)0x1000;
static BOOLEAN IsMine, LocksInterrupts;
static LONG Asked, Disables, Enables, Dpcs, Wakes, Transports, TimeSyncs, Synchronized;
static BOOLEAN DpcEnabled;
static ULONG States[ENDPOINTS], Polled;
static VOID (*DpcHook)(VOID);
static volatile LONG WaitEntered;

/* What the port driver calls outside the files of the fixture */
VOID NTAPI USBPORT_CompletePdoWaitWake(PDEVICE_OBJECT FdoDevice)
{
    HOST_CHECK(FdoDevice == &Fdo);
    Wakes++;
}

VOID NTAPI USBPORT_SignalTransportChange(PUSBPORT_DEVICE_EXTENSION FdoExtension, ULONG Flags)
{
    HOST_CHECK(FdoExtension == Extension);
    HOST_CHECK(Flags == (USB_REGISTER_FOR_TRANSPORT_LATENCY_CHANGE | USB_REGISTER_FOR_TRANSPORT_BANDWIDTH_CHANGE));
    Transports++;
}

VOID NTAPI USBPORT_InvalidateTimeSyncGeneration(PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    HOST_CHECK(FdoExtension == Extension);
    TimeSyncs++;
}

BOOLEAN NTAPI KeSynchronizeExecution(PKINTERRUPT Interrupt, PKSYNCHRONIZE_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK((ULONG_PTR)Interrupt >= 0x1000 && (ULONG_PTR)Interrupt < 0x1010);
    HOST_CHECK_MSG(!!(Extension->IsrDpcRundownState & USBPORT_ISR_DPC_RUNDOWN_STOPPING), "an interrupt can still queue the DPC");
    Synchronized++;
    return Routine(Context);
}

/* All DPCs that are queued run before it returns */
VOID NTAPI KeFlushQueuedDpcs(VOID)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    if (Extension->SoftInterruptDpc.DpcData)
        HostRunDpc(&Extension->SoftInterruptDpc);
    if (Extension->IsrDpc.DpcData)
        HostRunDpc(&Extension->IsrDpc);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PRKEVENT Event = Object;
    ULONG Spins = 0;

    HOST_CHECK(Event == &Extension->IsrDpcRundownEvent && KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount && !Timeout);
    while (!__atomic_load_n(&Event->Header.SignalState, __ATOMIC_ACQUIRE))
    {
        InterlockedExchange(&WaitEntered, TRUE);
        sched_yield();
        if (++Spins == 20000000)
            HostFail("nobody says that the last DPC is through");
    }
    return STATUS_SUCCESS;
}

static VOID SetEvent(PRKEVENT Event)
{
    HOST_CHECK_MSG(KeGetCurrentIrql() <= DISPATCH_LEVEL, "an event is set at IRQL %u", KeGetCurrentIrql());
    __atomic_store_n(&Event->Header.SignalState, 1, __ATOMIC_RELEASE);
}

static VOID CheckInterruptLocks(const char *Call)
{
    HOST_CHECK_MSG(IsHeld(&Extension->MiniportInterruptsSpinLock), "%s without the interrupt lock", Call);
    HOST_CHECK_MSG(IsHeld(&Extension->MiniportSpinLock) == LocksInterrupts, "%s with the wrong locks", Call);
}

static VOID NTAPI EnableInterrupts(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CheckInterruptLocks("EnableInterrupts");
    HOST_CHECK_MSG(Extension->Flags & USBPORT_FLAG_INTERRUPT_ENABLED, "the first interrupt can come before the driver takes it");
    Enables++;
}

static VOID NTAPI DisableInterrupts(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    HOST_CHECK_MSG(Extension->Flags & USBPORT_FLAG_INTERRUPT_ENABLED, "the last interrupt is refused");
    if (KeGetCurrentIrql() <= DISPATCH_LEVEL)
        CheckInterruptLocks("DisableInterrupts");
    Disables++;
}

static BOOLEAN NTAPI InterruptService(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    Asked++;
    return IsMine;
}

static VOID NTAPI InterruptDpc(PVOID MiniPortExtension, BOOLEAN IsDoEnableInterrupts)
{
    CHECK_EXTENSION();
    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL && IsHeld(&Extension->MiniportInterruptsSpinLock));
    HOST_CHECK(!IsHeld(&Extension->MiniportSpinLock));
    DpcEnabled = IsDoEnableInterrupts;
    Dpcs++;
    if (DpcHook)
        DpcHook();
}

static ULONG NTAPI GetStateOf(PVOID MiniPortExtension, PVOID MiniPortEndpoint)
{
    ULONG i;

    CHECK_EXTENSION();
    CHECK_LOCKED("GetEndpointState");
    HOST_CHECK_MSG(!USBPORT_IsEndpointLost((PUSBPORT_ENDPOINT)MiniPortEndpoint - 1), "the miniport is asked for an endpoint it does not know");
    for (i = 0; i < ENDPOINTS && Endpoints[i] + 1 != MiniPortEndpoint; i++)
        ;
    return i < ENDPOINTS ? States[i] : USBPORT_ENDPOINT_UNKNOWN;
}

static VOID NTAPI PollOf(PVOID MiniPortExtension, PVOID MiniPortEndpoint)
{
    ULONG i;

    CHECK_EXTENSION();
    CHECK_LOCKED("PollEndpoint");
    for (i = 0; i < ENDPOINTS; i++)
        Polled |= (Endpoints[i] + 1 == MiniPortEndpoint) << i;
}

static BOOLEAN IsVisited(ULONG Mask)
{
    BOOLEAN Result = Polled == Mask;

    if (!Result)
        printf("the endpoints 0x%x are visited, not 0x%x\n", (unsigned)Polled, (unsigned)Mask);
    Polled = 0;
    return Result;
}

static VOID Start(ULONG MiniportFlags)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &Interface.Packet;

    StartController(MiniportFlags, TOTAL_USB20_BUS_BANDWIDTH);
    Packet->EnableInterrupts = EnableInterrupts;
    Packet->DisableInterrupts = DisableInterrupts;
    Packet->InterruptService = InterruptService;
    Packet->InterruptDpc = InterruptDpc;
    LocksInterrupts = !(MiniportFlags & USB_MINIPORT_FLAGS_NOT_LOCK_INT);
    Extension->CommonExtension.SelfDevice = &Fdo;
    Extension->InterruptObject = InterruptObject;
    Extension->MiniPortFlags = USBPORT_MPFLAG_INTERRUPTS_ENABLED;
    Extension->IsrDpcRundownState = USBPORT_ISR_DPC_RUNDOWN_STOPPING;
    KeInitializeEvent(&Extension->IsrDpcRundownEvent, NotificationEvent, TRUE);
    KeInitializeDpc(&Extension->IsrDpc, USBPORT_IsrDpc, &Fdo);
    EventHook = SetEvent;
    DpcHook = NULL;
    IsMine = TRUE;
    Asked = Disables = Enables = Dpcs = Wakes = Transports = TimeSyncs = Synchronized = 0;
    WaitEntered = FALSE;
    USBPORT_StartIsrDpcRundown(Extension);
}

static BOOLEAN InterruptAs(BOOLEAN IsMessage)
{
    KIRQL OldIrql;
    BOOLEAN Result;

    KeRaiseIrql(DISPATCH_LEVEL + 3, &OldIrql);
    Result = IsMessage ? USBPORT_MessageInterruptService(InterruptObject, &Fdo, 5) : USBPORT_InterruptService(InterruptObject, &Fdo);
    KeLowerIrql(OldIrql);
    return Result;
}

static BOOLEAN Interrupt(VOID)
{
    return InterruptAs(FALSE);
}

static VOID Invalidate(ULONG Type)
{
    HOST_CHECK(USBPORT_InvalidateController(Controller.Miniport, Type) == 0);
}

static BOOLEAN IsSoftInterruptSet(VOID)
{
    return Extension->TimerSoftInterrupt.Header.Type && HostTimerSet(&Extension->TimerSoftInterrupt);
}

static VOID TestSwitch(VOID)
{
    static const ULONG Flags[] = { 0, USB_MINIPORT_FLAGS_NOT_LOCK_INT };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
    {
        Start(Flags[i]);
        USBPORT_MiniportInterrupts(&Fdo, TRUE);
        HOST_CHECK(Enables == 1 && !Disables && (Extension->Flags & USBPORT_FLAG_INTERRUPT_ENABLED));
        USBPORT_MiniportInterrupts(&Fdo, FALSE);
        HOST_CHECK(Enables == 1 && Disables == 1 && !(Extension->Flags & USBPORT_FLAG_INTERRUPT_ENABLED));
        HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    }
}

static VOID TestService(VOID)
{
    static const struct
    {
        const char *Name;
        BOOLEAN IsEnabled, IsStarted, IsMine, IsMessage;
        BOOLEAN IsAsked, IsDisabled, IsQueued;
    } Cases[] =
    {
        { "interrupts are off", FALSE, TRUE, TRUE, FALSE, FALSE, FALSE, FALSE },
        { "the controller is not started", TRUE, FALSE, TRUE, FALSE, FALSE, FALSE, FALSE },
        { "of another device", TRUE, TRUE, FALSE, FALSE, TRUE, FALSE, FALSE },
        { "on a line", TRUE, TRUE, TRUE, FALSE, TRUE, TRUE, TRUE },
        { "as a message", TRUE, TRUE, TRUE, TRUE, TRUE, FALSE, TRUE },
        { "as a message of another device", TRUE, TRUE, FALSE, TRUE, TRUE, FALSE, FALSE },
    };
    BOOLEAN Result;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        for (j = 0; j < 2; j++)
        {
            Start(0);
            Extension->Flags |= Cases[i].IsEnabled ? USBPORT_FLAG_INTERRUPT_ENABLED : 0;
            Extension->MiniPortFlags = Cases[i].IsStarted ? USBPORT_MPFLAG_INTERRUPTS_ENABLED : 0;
            Extension->MessageInterruptsEnabled = Cases[i].IsMessage;
            IsMine = Cases[i].IsMine;
            Result = InterruptAs(j);
            HOST_CHECK_MSG(Result == Cases[i].IsQueued && Asked == Cases[i].IsAsked && Disables == Cases[i].IsDisabled &&
                           !!Extension->IsrDpc.DpcData == Cases[i].IsQueued,
                           "%s: returned %u, asked %u, disabled %u, DPC %u", Cases[i].Name, Result, (unsigned)Asked, (unsigned)Disables,
                           Extension->IsrDpc.DpcData != NULL);
            HOST_CHECK(Extension->IsrDpcRundownState == Cases[i].IsQueued);
        }
        if (!Cases[i].IsQueued)
            continue;

        /* More interrupts before the DPC runs, more after it */
        HOST_CHECK(Interrupt() && Interrupt());
        HOST_CHECK(Extension->IsrDpcRundownState == 1);
        HostRunDpc(&Extension->IsrDpc);
        HOST_CHECK(Dpcs == 1 && DpcEnabled && !Extension->IsrDpc.DpcData && !Extension->IsrDpcRundownState);
        HOST_CHECK(Interrupt() && Extension->IsrDpc.DpcData);
        HostRunDpc(&Extension->IsrDpc);
        HOST_CHECK(Dpcs == 2);
    }
}

static VOID TestDpc(VOID)
{
    ULONG i;

    /* The miniport turns the interrupts on again only when the driver wants them */
    Start(0);
    Extension->Flags |= USBPORT_FLAG_INTERRUPT_ENABLED;
    Interrupt();
    InterlockedAnd((PLONG)&Extension->Flags, ~USBPORT_FLAG_INTERRUPT_ENABLED);
    HostRunDpc(&Extension->IsrDpc);
    HOST_CHECK(Dpcs == 1 && !DpcEnabled && !Wakes);

    /* A suspended controller has woken the system */
    for (i = 0; i < 4; i++)
    {
        Start(0);
        Extension->Flags |= USBPORT_FLAG_INTERRUPT_ENABLED | ((i & 1) ? USBPORT_FLAG_HC_SUSPEND : 0);
        Extension->TimerFlags = (i & 2) ? USBPORT_TMFLAG_WAKE : 0;
        Interrupt();
        HostRunDpc(&Extension->IsrDpc);
        HOST_CHECK_MSG(Dpcs == 1 && Wakes == (i == 3), "case %u: %u wakes", (unsigned)i, (unsigned)Wakes);
        HOST_CHECK(!Extension->IsrDpcRundownState && Extension->IsrDpcHandlerCounter == -1);
    }
}

static VOID TestInvalidate(VOID)
{
    USBPORT_DUMP_CONTEXT Context = { 0 };
    ULONG i;

    Start(0);
    Invalidate(USBPORT_INVALIDATE_CONTROLLER_RESET);
    HOST_CHECK(Transports == 1 && TimeSyncs == 1 && !IsSoftInterruptSet());
    Invalidate(USBPORT_INVALIDATE_CONTROLLER_SURPRISE_REMOVE);
    HOST_CHECK(Transports == 2 && TimeSyncs == 2 && !IsSoftInterruptSet());
    Invalidate(0);
    Invalidate(4);
    HOST_CHECK(Transports == 2 && TimeSyncs == 2 && !IsSoftInterruptSet());

    /* One is under way at a time, and each one runs the DPC of the interrupt once */
    for (i = 1; i <= 3; i++)
    {
        Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
        HOST_CHECK(IsSoftInterruptSet());
        HOST_CHECK_MSG(Extension->TimerSoftInterrupt.DueTime.QuadPart == (ULONGLONG)-20000, "a soft interrupt comes after %lld",
                       (long long)Extension->TimerSoftInterrupt.DueTime.QuadPart);
        Extension->TimerSoftInterrupt.DueTime.QuadPart = 1;
        Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
        HOST_CHECK(Extension->TimerSoftInterrupt.DueTime.QuadPart == 1);
        HostExpireTimer(&Extension->TimerSoftInterrupt);
        Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
        HOST_CHECK(!IsSoftInterruptSet());
        HostRunDpc(&Extension->SoftInterruptDpc);
        Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
        HOST_CHECK(!IsSoftInterruptSet() && Dpcs == i - 1);
        HostRunDpc(&Extension->IsrDpc);
        HOST_CHECK(Dpcs == i && !Extension->IsrDpcRundownState && !Asked);
    }

    /* The interrupt has queued the DPC already */
    Extension->Flags |= USBPORT_FLAG_INTERRUPT_ENABLED;
    Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
    HostExpireTimer(&Extension->TimerSoftInterrupt);
    Interrupt();
    HostRunDpc(&Extension->SoftInterruptDpc);
    Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
    HOST_CHECK_MSG(IsSoftInterruptSet(), "no soft interrupt comes any more");
    HostRunDpc(&Extension->IsrDpc);
    HOST_CHECK(Dpcs == 4 && !Extension->IsrDpcRundownState);

    /* The crash dump and the debugger poll the controller at HIGH_LEVEL, no timer can be set there */
    for (i = 0; i < 4; i++)
    {
        Start(0);
        Context.DumpMode = !(i & 1);
        *((i & 2) ? &Extension->Aux.KeyboardContext : &Extension->Aux.DumpContext) = &Context;
        Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
        HOST_CHECK(IsSoftInterruptSet() == (i & 1));
    }
}

static pthread_t DpcThread;
static volatile LONG DpcStarted;

static VOID WaitInDpc(VOID)
{
    ULONG Spins = 0;

    InterlockedExchange(&DpcStarted, TRUE);
    while (!WaitEntered)
    {
        sched_yield();
        if (++Spins == 20000000)
            HostFail("nobody waits for the DPC that runs");
    }
}

static void *RunDpc(void *Dpc)
{
    HostRunDpc(Dpc);
    return NULL;
}

static VOID TestStop(VOID)
{
    static const char *Names[] = { "nothing under way", "the DPC of an interrupt queued", "a soft interrupt set", "a soft interrupt expired",
                                   "the DPC of a soft interrupt queued", "the DPC running", "a soft interrupt requested by the DPC" };
    static union
    {
        IO_INTERRUPT_MESSAGE_INFO Info;
        UCHAR Space[sizeof(IO_INTERRUPT_MESSAGE_INFO) + 4 * sizeof(IO_INTERRUPT_MESSAGE_INFO_ENTRY)];
    } Messages;
    ULONG i, j;

    Messages.Info.MessageCount = 3;
    Messages.Info.MessageInfo[0].InterruptObject = InterruptObject;
    Messages.Info.MessageInfo[2].InterruptObject = (PKINTERRUPT)0x1002;

    for (i = 0; i < 2 * RTL_NUMBER_OF(Names); i++)
    {
        const char *Name = Names[i / 2];

        Start(0);
        Extension->Flags |= USBPORT_FLAG_INTERRUPT_ENABLED;
        Extension->InterruptMessageInfo = (i & 1) ? &Messages.Info : NULL;
        Extension->MessageInterruptsEnabled = i & 1;
        if (i / 2 == 1 || i / 2 == 5)
            Interrupt();
        if (i / 2 >= 2 && i / 2 != 5)
            Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
        if (i / 2 == 3 || i / 2 == 4)
            HostExpireTimer(&Extension->TimerSoftInterrupt);
        if (i / 2 == 4)
            HostRunDpc(&Extension->SoftInterruptDpc);
        if (i / 2 == 5)
        {
            DpcStarted = FALSE;
            DpcHook = WaitInDpc;
            pthread_create(&DpcThread, NULL, RunDpc, &Extension->IsrDpc);
            while (!DpcStarted)
                sched_yield();
        }

        USBPORT_StopIsrDpcRundown(Extension);
        HOST_CHECK_MSG(Synchronized == ((i & 1) ? 2 : 1), "%s: %u interrupts are waited for", Name, (unsigned)Synchronized);
        if (i / 2 == 5)
        {
            HOST_CHECK_MSG(WaitEntered && Dpcs == 1 && Extension->IsrDpcHandlerCounter == -1, "%s: the stop has not waited for it", Name);
            pthread_join(DpcThread, NULL);
            DpcHook = NULL;
        }
        HOST_CHECK_MSG(!Extension->IsrDpc.DpcData && Extension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING,
                       "%s: the DPC comes after the stop", Name);
        HOST_CHECK_MSG(!IsSoftInterruptSet() && !Extension->SoftInterruptDpc.DpcData, "%s: a soft interrupt comes after the stop", Name);
        if (Extension->SoftInterruptDpc.DpcData)
            HostRunDpc(&Extension->SoftInterruptDpc);

        /* Nothing begins until the controller is started again */
        HOST_CHECK(Interrupt() && !Extension->IsrDpc.DpcData);
        Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
        HOST_CHECK_MSG(!IsSoftInterruptSet(), "%s: a stopped controller sets a timer", Name);
        if (IsSoftInterruptSet())
        {
            HostExpireTimer(&Extension->TimerSoftInterrupt);
            HostRunDpc(&Extension->SoftInterruptDpc);
        }
        HOST_CHECK(Extension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING);
        USBPORT_StopIsrDpcRundown(Extension);

        USBPORT_StartIsrDpcRundown(Extension);
        for (j = 0; j < 2; j++)
        {
            Dpcs = 0;
            HOST_CHECK(Interrupt() && Extension->IsrDpc.DpcData);
            HostRunDpc(&Extension->IsrDpc);
            Invalidate(USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
            HOST_CHECK_MSG(IsSoftInterruptSet(), "%s: no soft interrupt comes after the next start", Name);
            if (!IsSoftInterruptSet())
                break;
            HostExpireTimer(&Extension->TimerSoftInterrupt);
            HostRunDpc(&Extension->SoftInterruptDpc);
            HostRunDpc(&Extension->IsrDpc);
            HOST_CHECK(Dpcs == 2 && !Extension->IsrDpcRundownState);
        }
        USBPORT_StopIsrDpcRundown(Extension);
        HOST_CHECK(Extension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING);
    }
}

/*
 * An interrupt finds the DPC queued. Before the handler is through, the DPC ends on another processor and the controller is
 * stopped, so the handler is the last one that the stop waits for.
 */
static BOOLEAN StopsInInterrupt;

BOOLEAN NTAPI KeInsertQueueDpc(PRKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
{
    BOOLEAN IsQueued = Dpc->DpcData != NULL;

    if (!IsQueued)
    {
        Dpc->DpcData = (PVOID)1;
        Dpc->SystemArgument1 = SystemArgument1;
        Dpc->SystemArgument2 = SystemArgument2;
    }
    else if (StopsInInterrupt)
    {
        pthread_create(&DpcThread, NULL, RunDpc, Dpc);
        pthread_join(DpcThread, NULL);
        InterlockedOr(&Extension->IsrDpcRundownState, USBPORT_ISR_DPC_RUNDOWN_STOPPING);
    }
    return !IsQueued;
}

static VOID TestStopInInterrupt(VOID)
{
    Start(0);
    Extension->Flags |= USBPORT_FLAG_INTERRUPT_ENABLED;
    HOST_CHECK(Interrupt());
    StopsInInterrupt = TRUE;
    HOST_CHECK(Interrupt());
    StopsInInterrupt = FALSE;
    HOST_CHECK(Dpcs == 1 && Extension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING);
    USBPORT_StopIsrDpcRundown(Extension);
    HOST_CHECK(!Extension->IsrDpc.DpcData && Extension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING);
}

static VOID OpenEndpoints(ULONG MiniportFlags)
{
    static const UCHAR Types[ENDPOINTS] = { USB_ENDPOINT_TYPE_BULK, USB_ENDPOINT_TYPE_INTERRUPT, USB_ENDPOINT_TYPE_BULK, USB_ENDPOINT_TYPE_INTERRUPT };
    ULONG i;

    Start(MiniportFlags);
    InitDevice(&Device, UsbHighSpeed, 1);
    for (i = 0; i < ENDPOINTS; i++)
    {
        InitPipe(&Pipes[i], Types[i], 0x81 + i, 64, 4);
        Endpoints[i] = OpenEndpointOf(&Device, &Pipes[i]);
    }
    /* From here on the miniport answers for every endpoint alone */
    Interface.Packet.GetEndpointState = GetStateOf;
    Interface.Packet.PollEndpoint = PollOf;
    for (i = 0; i < ENDPOINTS; i++)
        States[i] = USBPORT_ENDPOINT_ACTIVE;
    Signals = Polled = 0;
    Calls[0] = 0;
}

static VOID RunStateChanges(BOOLEAN IsInterrupt)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_IsrDpcHandler(&Fdo, IsInterrupt);
    KeLowerIrql(OldIrql);
    HOST_CHECK(Extension->IsrDpcHandlerCounter == -1);
}

static VOID CheckStates(const char *Name, ULONG Reached)
{
    ULONG i;

    for (i = 0; i < ENDPOINTS; i++)
        HOST_CHECK_MSG((StateOf(Endpoints[i]) == USBPORT_ENDPOINT_PAUSED) == ((Reached >> i) & 1), "%s: endpoint %u has the state %u", Name,
                       (unsigned)i, (unsigned)StateOf(Endpoints[i]));
}

/* The miniport is slow with one endpoint, the others do not wait for it */
static VOID TestStateChanges(VOID)
{
    ULONG Slow, i, Expected;
    char Name[64];

    for (Slow = 0; Slow < 1 << ENDPOINTS; Slow++)
    {
        sprintf(Name, "slow endpoints 0x%x", (unsigned)Slow);
        OpenEndpoints(USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE);
        for (i = 0; i < ENDPOINTS; i++)
            SetStateOf(Endpoints[i], USBPORT_ENDPOINT_PAUSED);
        CHECK_CALLS("pause sof pause sof pause sof pause sof ", Name);

        /* No frame has passed, no bulk endpoint has left the schedule: the miniport tells the old state or none */
        States[2] = USBPORT_ENDPOINT_UNKNOWN;
        RunStateChanges(FALSE);
        CheckStates(Name, 0);
        CHECK_CALLS("sof ", Name);
        HOST_CHECK(!Signals && CountList(&Extension->EpStateChangeList) == ENDPOINTS);

        /* An interrupt endpoint waits for a frame, so only a bulk endpoint can be slow */
        Frame++;
        for (i = 0; i < ENDPOINTS; i++)
        {
            if (!(Slow & (1 << i)))
                States[i] = USBPORT_ENDPOINT_PAUSED;
        }
        Expected = 0xF & ~(Slow & 0x5);
        RunStateChanges(FALSE);
        CheckStates(Name, Expected);
        CHECK_CALLS(Expected == 0xF ? "" : "sof ", Name);
        HOST_CHECK(Signals && CountList(&Extension->WorkerList) == CountList(&Extension->EndpointList) - CountList(&Extension->EpStateChangeList));

        for (i = 0; i < ENDPOINTS; i++)
            States[i] = USBPORT_ENDPOINT_PAUSED;
        for (i = 0; i < ENDPOINTS; i++)
            RunStateChanges(FALSE);
        CheckStates(Name, 0xF);
        HOST_CHECK(IsListEmpty(&Extension->EpStateChangeList));
        Calls[0] = 0;
        RunStateChanges(FALSE);
        CHECK_CALLS("", Name);
    }
}

/* The frame number has 32 bits and starts again at 0 */
static VOID TestFrameNumbers(VOID)
{
    static const ULONG Frames[] = { 0, 1, 100, 0x7FFFFFFE, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFD, 0xFFFFFFFE, 0xFFFFFFFF };
    KIRQL OldIrql;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Frames); i++)
    {
        OpenEndpoints(0);
        Frame = Frames[i];
        SetStateOf(Endpoints[0], USBPORT_ENDPOINT_PAUSED);
        for (j = 0; j < 3; j++)
        {
            RunStateChanges(FALSE);
            HOST_CHECK_MSG(StateOf(Endpoints[0]) == USBPORT_ENDPOINT_UNKNOWN, "frame 0x%x: the state is reached in the same frame", (unsigned)Frame);
        }
        for (j = 0; j < 100 && StateOf(Endpoints[0]) != USBPORT_ENDPOINT_PAUSED; j++)
        {
            Frame++;
            RunStateChanges(FALSE);
        }
        HOST_CHECK_MSG(j <= 2, "frame 0x%x: the state is reached after %u frames", (unsigned)Frames[i], (unsigned)j);

        /* The next look may come very late */
        Frame = Frames[i];
        SetStateOf(Endpoints[1], USBPORT_ENDPOINT_PAUSED);
        Frame += 0x7FFFFFF0;
        RunStateChanges(FALSE);
        HOST_CHECK_MSG(StateOf(Endpoints[1]) == USBPORT_ENDPOINT_PAUSED, "frame 0x%x: a late look finds no end", (unsigned)Frames[i]);

        /* A visit that waits for no state comes with the next look */
        Frame = Frames[i];
        USBPORT_WorkerThreadHandler(&Fdo);
        Signals = 0;
        KeAcquireSpinLock(&Endpoints[2]->EndpointSpinLock, &OldIrql);
        USBPORT_VisitAfterFrame(Endpoints[2]);
        KeReleaseSpinLock(&Endpoints[2]->EndpointSpinLock, OldIrql);
        Frame++;
        RunStateChanges(FALSE);
        HOST_CHECK_MSG(Signals && Endpoints[2]->WorkerLink.Flink && StateOf(Endpoints[2]) == USBPORT_ENDPOINT_ACTIVE,
                       "frame 0x%x: the endpoint is not visited", (unsigned)Frames[i]);
    }
}

static VOID TestLostEndpoints(VOID)
{
    ULONG i;

    OpenEndpoints(USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE);
    for (i = 0; i < ENDPOINTS; i++)
        SetStateOf(Endpoints[i], USBPORT_ENDPOINT_PAUSED);
    Calls[0] = 0;
    USBPORT_NukeAllEndpoints(&Fdo);
    RunStateChanges(FALSE);
    CheckStates("the controller was reset", 0xF);
    CHECK_CALLS("", "the controller was reset");
}

static VOID RecordDoneList(PKSPIN_LOCK Lock)
{
    if (Lock == &Extension->DoneTransferSpinLock)
        Record(Polled ? "done-after " : "done-before ");
}

static VOID TestVisits(VOID)
{
    KIRQL OldIrql;
    ULONG i;

    OpenEndpoints(0);
    RunStateChanges(FALSE);
    HOST_CHECK_MSG(IsVisited(0) && !Signals, "the timer visits endpoints");
    AcquireHook = RecordDoneList;
    RunStateChanges(TRUE);
    AcquireHook = NULL;
    CHECK_CALLS("done-before done-after ", "the finished transfers");
    HOST_CHECK(IsVisited(0xF) && !Signals);
    for (i = 0; i < ENDPOINTS; i++)
        HOST_CHECK(Endpoints[i]->LockCounter == -1 && !Endpoints[i]->TimeoutPin && !Endpoints[i]->DispatchLink.Flink);

    /* The visit is the one that others have asked for */
    USBPORT_InvalidateEndpointHandler(&Fdo, NULL, INVALIDATE_ENDPOINT_ONLY);
    HOST_CHECK(CountList(&Extension->WorkerList) == ENDPOINTS && !Signals);
    RunStateChanges(TRUE);
    HOST_CHECK(IsVisited(0xF) && IsListEmpty(&Extension->WorkerList) && !Signals);

    /* An endpoint that is not active is left to the worker thread, and the root hub is */
    SetStateOf(Endpoints[1], USBPORT_ENDPOINT_PAUSED);
    Frame++;
    RunStateChanges(TRUE);
    CHECK_CALLS("pause sof ", "a paused endpoint");
    HOST_CHECK(IsVisited(0xD));
    HOST_CHECK(Endpoints[1]->WorkerLink.Flink && CountList(&Extension->WorkerList) == 1);
    HOST_CHECK_MSG(Signals, "nobody visits the paused endpoint");
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK(IsVisited(0x2));
    Signals = 0;
    InterlockedOr((PLONG)&Endpoints[3]->Flags, ENDPOINT_FLAG_ROOTHUB_EP0);
    RunStateChanges(TRUE);
    HOST_CHECK(IsVisited(0x5) && !Signals);
    USBPORT_InvalidateEndpointHandler(&Fdo, Endpoints[3], INVALIDATE_ENDPOINT_ONLY);
    RunStateChanges(TRUE);
    HOST_CHECK(IsVisited(0x5) && Endpoints[3]->WorkerLink.Flink && Endpoints[3]->LockCounter == -1 && Signals == 2);
    InterlockedAnd((PLONG)&Endpoints[3]->Flags, ~ENDPOINT_FLAG_ROOTHUB_EP0);

    /* The worker thread has looked at the endpoint before the interrupt and still holds it */
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    HOST_CHECK(InterlockedIncrement(&Endpoints[0]->LockCounter) == 0);
    USBPORT_InvalidateEndpointHandler(&Fdo, NULL, INVALIDATE_ENDPOINT_ONLY);
    USBPORT_IsrDpcHandler(&Fdo, TRUE);
    HOST_CHECK(IsVisited(0xC) && Endpoints[0]->LockCounter == 0 && Endpoints[0]->WorkerLink.Flink);
    USBPORT_ReleaseEndpointLock(Endpoints[0]);
    KeLowerIrql(OldIrql);
    for (i = 0; Signals && i < 5; i++)
    {
        Signals = 0;
        USBPORT_WorkerThreadHandler(&Fdo);
    }
    HOST_CHECK_MSG(IsVisited(0x3) && !Signals, "nobody visits the endpoint that was held during the interrupt");
}

/* A request that came while the endpoint was busy is sent with the next interrupt */
static VOID TestPendingTransfer(VOID)
{
    static struct
    {
        USBPORT_TRANSFER Transfer;
        USBPORT_MINIPORT_TRANSFER_HEADER Header;
        UCHAR Miniport[MINIPORT_TRANSFER_SIZE];
    } Block;
    PUSBPORT_TRANSFER Transfer = &Block.Transfer;
    static URB Urb;

    OpenEndpoints(0);
    memset(&Block, 0, sizeof(Block));
    memset(&Urb, 0, sizeof(Urb));
    Transfer->PortTransferLength = sizeof(*Transfer);
    USBPORT_InitializeMiniportTransfer(Transfer);
    InitializeListHead(&Transfer->SplitTransfersList);
    Transfer->Endpoint = Endpoints[0];
    Transfer->FdoDevice = &Fdo;
    Transfer->Urb = &Urb;
    Urb.UrbHeader.UsbdDeviceHandle = &Device;
    Urb.UrbHeader.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    InsertTailList(&Endpoints[0]->PendingTransferList, &Transfer->TransferLink);
    RunStateChanges(FALSE);
    CHECK_CALLS("", "the timer");
    RunStateChanges(TRUE);
    CHECK_CALLS("submit0 ", "an interrupt");
    HOST_CHECK(IsListEmpty(&Endpoints[0]->PendingTransferList) && (Transfer->Flags & TRANSFER_FLAG_SUBMITED));
}

static VOID TestExclusive(VOID)
{
    KIRQL OldIrql;

    /* While somebody else handles state changes the DPC comes again */
    OpenEndpoints(0);
    SetStateOf(Endpoints[0], USBPORT_ENDPOINT_PAUSED);
    Frame++;
    OldIrql = USBPORT_BlockStateChanges(&Fdo);
    USBPORT_IsrDpcHandler(&Fdo, TRUE);
    HOST_CHECK(Extension->IsrDpc.DpcData && !Extension->IsrDpc.SystemArgument2 && Extension->IsrDpcRundownState == 1);
    USBPORT_IsrDpcHandler(&Fdo, FALSE);
    HOST_CHECK(Extension->IsrDpcRundownState == 1);
    HostRunDpc(&Extension->IsrDpc);
    HOST_CHECK(IsVisited(0) && StateOf(Endpoints[0]) == USBPORT_ENDPOINT_UNKNOWN && Extension->IsrDpc.DpcData);
    USBPORT_UnblockStateChanges(&Fdo, OldIrql);
    HostRunDpc(&Extension->IsrDpc);
    HOST_CHECK(StateOf(Endpoints[0]) == USBPORT_ENDPOINT_PAUSED && IsVisited(0xE) && !Extension->IsrDpcRundownState);

    /* The DPC of a request visits endpoints, and nobody while they are blocked */
    KeInsertQueueDpc(&Extension->WorkerRequestDpc, NULL, NULL);
    HostRunDpc(&Extension->WorkerRequestDpc);
    HOST_CHECK(IsVisited(0xE) && Extension->IsrDpcHandlerCounter == -1);
    OldIrql = USBPORT_BlockStateChanges(&Fdo);
    KeInsertQueueDpc(&Extension->WorkerRequestDpc, NULL, NULL);
    HostRunDpc(&Extension->WorkerRequestDpc);
    HOST_CHECK(IsVisited(0) && Extension->IsrDpcHandlerCounter == 0);
    USBPORT_UnblockStateChanges(&Fdo, OldIrql);
}

int main(void)
{
    TestSwitch();
    TestService();
    TestDpc();
    TestInvalidate();
    TestStop();
    TestStopInInterrupt();
    TestStateChanges();
    TestFrameNumbers();
    TestLostEndpoints();
    TestVisits();
    TestPendingTransfer();
    TestExclusive();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
