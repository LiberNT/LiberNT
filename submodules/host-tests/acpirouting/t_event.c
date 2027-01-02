/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI events on a simulated level-triggered interrupt line, and device initialization order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "event.c"
#include "ec.c"
#include <hostcheck.h>
#include <stdio.h>
#include <stdlib.h>

unsigned int HostChecks, HostCheckFailures;

#define SERVICE_LIMIT 16
#define WORK_ITEMS 8
#define GPE_ADDRESS 0x100
#define FIXED_ADDRESS 0x200

typedef struct
{
    void (*Routine)(void *);
    void *Context;
    int Used, Queued;
} WORK;

typedef void VOID, *PVOID;
typedef unsigned char BOOLEAN, *PBOOLEAN;
typedef unsigned short USHORT;
typedef WORK BUS_WORK;
#define TRUE 1
#define FALSE 0
#define UNREFERENCED_PARAMETER(parameter) ((void)(parameter))

static struct
{
    uint8_t Gpe[8], Source[4], Fixed[4];
    unsigned (*Service)(void *);
    void *Context;
    WORK Work[WORK_ITEMS];
    unsigned Services, Unhandled, Locked, Namespace, Entered, Maps, Allocations, AllocationLimit;
    int InService, Storm;
} Pc;

static uint64_t Heap[8192];
static size_t Used;
static AML_CONTEXT Context;
static AML_NODE *Notified;
static uint64_t NotifiedValue;
static unsigned Buttons, Notifications;

static void *
HeapAllocate(void *Unused, size_t Size)
{
    size_t Offset = Used;

    (void)Unused;
    if (Offset > sizeof(Heap) || Size > sizeof(Heap) - Offset)
        return NULL;
    Used += (Size + 7) & ~(size_t)7;
    return (uint8_t *)Heap + Offset;
}

static int
Asserted(void)
{
    unsigned I;

    for (I = 0; I < 4; ++I)
    {
        Pc.Gpe[I] |= Pc.Source[I];
        if (Pc.Gpe[I] & Pc.Gpe[4 + I])
            return 1;
    }
    return (Pc.Fixed[0] & Pc.Fixed[2]) || (Pc.Fixed[1] & Pc.Fixed[3]);
}

static void
Interrupt(void)
{
    unsigned Count = 0;

    if (!Pc.Service || Pc.InService || Pc.Locked)
        return;
    Pc.InService = 1;
    while (Asserted() && Count < SERVICE_LIMIT)
    {
        ++Count;
        ++Pc.Services;
        if (!Pc.Service(Pc.Context))
            ++Pc.Unhandled;
    }
    if (Asserted())
        Pc.Storm = 1;
    Pc.InService = 0;
}

static void *
HostAllocate(size_t Size)
{
    if (Pc.Allocations == Pc.AllocationLimit)
        return NULL;
    ++Pc.Allocations;
    return malloc(Size);
}

static uintptr_t
HostLock(void)
{
    HOST_CHECK(!Pc.Locked);
    Pc.Locked = 1;
    return 0x5a;
}

static void
HostUnlock(uintptr_t State)
{
    HOST_CHECK(Pc.Locked && State == 0x5a);
    Pc.Locked = 0;
    Interrupt();
}

static void
HostEnter(void)
{
    HOST_CHECK(!Pc.Entered && !Pc.Namespace && !Pc.InService);
    Pc.Entered = 1;
}

static void
HostLeave(void)
{
    HOST_CHECK(Pc.Entered);
    Pc.Entered = 0;
}

static void
HostEnterNamespace(void)
{
    HOST_CHECK(!Pc.Namespace && !Pc.Locked && !Pc.InService);
    Pc.Namespace = 1;
}

static void
HostLeaveNamespace(void)
{
    HOST_CHECK(Pc.Namespace);
    Pc.Namespace = 0;
}

static int
HostMap(unsigned Space, uint64_t Address, unsigned Length, void **Handle)
{
    HOST_CHECK(Space == 1);
    if (Address == GPE_ADDRESS || Address == GPE_ADDRESS + 4)
    {
        HOST_CHECK(Length == 4);
        *Handle = &Pc.Source[Address - GPE_ADDRESS ? 2 : 0];
    }
    else
    {
        HOST_CHECK(Address == FIXED_ADDRESS && Length == 4);
        *Handle = Pc.Fixed;
    }
    ++Pc.Maps;
    return 1;
}

static void
HostUnmap(void *Handle, unsigned Length)
{
    HOST_CHECK(Handle && Length == 4 && Pc.Maps);
    --Pc.Maps;
}

static uint8_t *
Register(void *Handle, unsigned Offset, int *Status)
{
    if (Handle == Pc.Fixed)
    {
        *Status = Offset < 2;
        return &Pc.Fixed[Offset];
    }
    *Status = Offset < 2;
    return &Pc.Gpe[(size_t)((uint8_t *)Handle - Pc.Source) + Offset % 2 + (Offset < 2 ? 0 : 4)];
}

static int
HostRead(void *Handle, unsigned Offset, unsigned Width, uint32_t *Value)
{
    unsigned I;
    int Status;

    (void)Asserted();
    for (*Value = 0, I = 0; I < Width; ++I)
        *Value |= (uint32_t)*Register(Handle, Offset + I, &Status) << (I * 8);
    return 1;
}

static int
HostWrite(void *Handle, unsigned Offset, unsigned Width, uint32_t Value)
{
    uint8_t *Target, Byte;
    unsigned I;
    int Status;

    for (I = 0; I < Width; ++I)
    {
        Target = Register(Handle, Offset + I, &Status);
        Byte = (uint8_t)(Value >> (I * 8));
        *Target = Status ? *Target & ~Byte : Byte;
    }
    Interrupt();
    return 1;
}

static void *
HostCreateWork(void)
{
    unsigned I;

    for (I = 0; I < WORK_ITEMS; ++I)
    {
        if (!Pc.Work[I].Used)
        {
            Pc.Work[I].Used = 1;
            return &Pc.Work[I];
        }
    }
    return NULL;
}

static void
HostDeleteWork(void *Opaque)
{
    WORK *Work = Opaque;

    HOST_CHECK(Work->Used && !Work->Queued);
    Work->Used = 0;
}

static void
HostQueue(void *Opaque, int Notify, void (*Routine)(void *), void *Argument)
{
    WORK *Work = Opaque;

    (void)Notify;
    HOST_CHECK(Work->Used && !Work->Queued && !Pc.Locked);
    Work->Queued = 1;
    Work->Routine = Routine;
    Work->Context = Argument;
}

static unsigned
RunWork(void)
{
    unsigned I, Count = 0;

    for (I = 0; I < WORK_ITEMS; ++I)
    {
        if (Pc.Work[I].Queued)
        {
            Pc.Work[I].Queued = 0;
            ++Count;
            Pc.Work[I].Routine(Pc.Work[I].Context);
        }
    }
    return Count;
}

static void
HostDrain(void)
{
    unsigned Pass;

    HOST_CHECK(!Pc.Locked && !Pc.Namespace);
    for (Pass = 0; Pass < SERVICE_LIMIT && RunWork(); ++Pass)
        ;
    HOST_CHECK(Pass < SERVICE_LIMIT);
}

static int
HostConnect(uint32_t Vector, unsigned (*Service)(void *), void *Argument, void **Handle)
{
    HOST_CHECK(Vector == 9 && !Pc.Service);
    Pc.Service = Service;
    Pc.Context = Argument;
    *Handle = &Pc;
    Interrupt();
    return 1;
}

static void
HostDisconnect(void *Handle)
{
    HOST_CHECK(Handle == &Pc && Pc.Service);
    Pc.Service = NULL;
}

static void
HostEvaluate(AML_NODE *const volatile *Method)
{
    AML_NODE *Node = *Method;
    size_t Start = Used;
    AML_VALUE Value;

    HOST_CHECK(!Pc.Locked && !Pc.InService);
    if (Node)
        HOST_CHECK(AmlEvaluate(&Context, Node, NULL, 0, &Value));
    Used = Start;
}

static int
HostWaitGlobalLock(unsigned Timeout)
{
    (void)Timeout;
    return 0;
}

static void
HostSignalGlobalLock(void)
{
}

static uint32_t
HostExchange(volatile uint32_t *Target, uint32_t Value, uint32_t Expected)
{
    __atomic_compare_exchange_n(Target, &Expected, Value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}

static unsigned Wakes;

static void
HostWake(void)
{
    HOST_CHECK(Pc.Locked);
    ++Wakes;
}

static const AML_EVENT_HOST Host = {
    .Allocate = HostAllocate, .Free = free, .Lock = HostLock, .Unlock = HostUnlock, .Enter = HostEnter, .Leave = HostLeave,
    .EnterNamespace = HostEnterNamespace, .LeaveNamespace = HostLeaveNamespace, .Map = HostMap, .Unmap = HostUnmap,
    .Read = HostRead, .Write = HostWrite, .CreateWork = HostCreateWork, .DeleteWork = HostDeleteWork, .Queue = HostQueue,
    .Drain = HostDrain, .Wake = HostWake, .Connect = HostConnect, .Disconnect = HostDisconnect, .Evaluate = HostEvaluate,
    .WaitGlobalLock = HostWaitGlobalLock, .SignalGlobalLock = HostSignalGlobalLock, .Exchange = HostExchange
};

static const AML_EVENT_HARDWARE Hardware = {
    .Status = {{1, 4, FIXED_ADDRESS}}, .Gpe = {{1, 4, GPE_ADDRESS}, {1, 4, GPE_ADDRESS + 4}}, .Gpe1Base = 16, .Vector = 9
};

static uint64_t
Number(const char *Name)
{
    AML_NODE *Node = AmlChild(Context.Root, Name);

    HOST_CHECK(Node && Node->Value.Kind == AmlInteger);
    return Node ? Node->Value.Number : ~0ULL;
}

static unsigned
Button(void *Argument)
{
    HOST_CHECK(Argument == &Buttons);
    ++Buttons;
    return AML_EVENT_HANDLED;
}

static void
Notify(void *Argument, AML_NODE *Node, uint64_t Value)
{
    HOST_CHECK(Argument == &Notifications);
    ++Notifications;
    Notified = Node;
    NotifiedValue = Value;
}

static AML_EVENTS *LbpEvents;
static struct { BOOLEAN AmlStopping; } TestBus, *LbpEventBus = &TestBus;
static struct
{
    uint8_t Pending[4], Output;
    unsigned Count, Taken, Refused, Methods;
    int Ready, Rearm;
} Ec;

#define LbpAcquireAml HostEnterNamespace
#define LbpReleaseAml HostLeaveNamespace
#define LbpQueueWork HostQueue
typedef int KMUTEX;
typedef unsigned long ULONG;
#define LbpLockController(controller, query, sequence) TestLockController(sequence)
#define LbpUnlockController(controller, depth, query, sequence) TestUnlockController(sequence)

static BOOLEAN
TestLockController(uint32_t *Sequence)
{
    HOST_CHECK(Pc.Namespace && !Ec.Taken);
    if (Ec.Refused || TestBus.AmlStopping)
        return FALSE;
    *Sequence = 77;
    HostLeaveNamespace();
    Ec.Taken = 1;
    return TRUE;
}

static VOID
TestUnlockController(uint32_t Sequence)
{
    HOST_CHECK(!Pc.Namespace && Ec.Taken && Sequence == 77);
    HostEnterNamespace();
    Ec.Taken = 0;
}

static VOID
LbpRunMethod(AML_NODE *Method)
{
    size_t Before = Used;
    AML_VALUE Value;

    HOST_CHECK(Pc.Namespace && !Ec.Taken);
    ++Ec.Methods;
    HOST_CHECK(AmlEvaluate(&Context, Method, NULL, 0, &Value));
    Used = Before;
    if (Ec.Rearm)
    {
        Ec.Rearm = 0;
        Ec.Pending[Ec.Count++] = 0xAF;
        Pc.Gpe[0] |= 0x20;
        Interrupt();
    }
}

#include "controller_query.h"

static int
EcRead(void *Argument, int Command, uint8_t *Value)
{
    HOST_CHECK(!Pc.Namespace && Argument == &Ec && Ec.Taken);
    if (Command)
    {
        *Value = (Ec.Ready ? 0x01 : 0) | (Ec.Count ? 0x20 : 0);
        return 1;
    }
    *Value = Ec.Output;
    Ec.Ready = 0;
    return 1;
}

static int
EcWrite(void *Argument, int Command, uint8_t Value)
{
    HOST_CHECK(!Pc.Namespace && Argument == &Ec && Ec.Taken && Command && Value == 0x84);
    Ec.Output = 0;
    if (Ec.Count)
    {
        Ec.Output = Ec.Pending[0];
        memmove(Ec.Pending, Ec.Pending + 1, --Ec.Count);
    }
    Ec.Ready = 1;
    return 1;
}

static int
EcPause(void *Argument, unsigned Attempt)
{
    HOST_CHECK(Argument == &Ec);
    return Attempt < 8;
}

static AML_EVENTS *
Start(void)
{
    AML_EVENTS *Events = NULL;

    Pc.AllocationLimit = ~0u;
    HOST_CHECK(AmlStartEvents(&Host, &Hardware, Context.Root, &Events) == AmlEventSuccess);
    return Events;
}

static void
Stop(AML_EVENTS *Events)
{
    unsigned I;

    AmlStopEvents(Events);
    HOST_CHECK(!Pc.Service && !Pc.Maps && !Pc.Locked && !Pc.Entered && !Pc.Namespace && !Pc.Storm);
    for (I = 0; I < WORK_ITEMS; ++I)
        HOST_CHECK(!Pc.Work[I].Used && !Pc.Work[I].Queued);
}

static void
TestInitialization(void)
{
    static const uint8_t Expected[16] = {1, 2, 3, 4, 5, 6, 7};
    AML_NODE *Trace = AmlChild(Context.Root, "TRCE");

    HOST_CHECK(AmlInitializeDevices(&Context));
    HOST_CHECK(Number("TCNT") == 7);
    HOST_CHECK(Trace && Trace->Value.Kind == AmlBuffer && !memcmp(Trace->Value.Bytes, Expected, sizeof(Expected)));
}

static void
TestFirmwareLeftovers(void)
{
    AML_EVENTS *Events;

    memset(&Pc, 0, sizeof(Pc));
    Pc.Gpe[0] = Pc.Gpe[4] = 0x02;
    Pc.Source[0] = 0x02;
    Pc.Gpe[2] = Pc.Gpe[6] = 0x08;
    Events = Start();
    HOST_CHECK(!Pc.Storm);
    HOST_CHECK(!Pc.Services);
    HOST_CHECK(!Pc.Gpe[4] && !Pc.Gpe[6]);
    if (Events)
        Stop(Events);
}

static void
TestMethods(void)
{
    uint64_t Level = Number("LVLC"), Edge = Number("EDGC");
    AML_EVENTS *Events;

    memset(&Pc, 0, sizeof(Pc));
    Events = Start();
    if (!Events)
        return;
    AmlFinalizeEvents(Events);
    HOST_CHECK(Pc.Gpe[4] == 0x06 && !Pc.Gpe[5] && Pc.Gpe[6] == 0x08 && !Pc.Gpe[7]);

    Pc.Source[0] = 0x02;
    Interrupt();
    HOST_CHECK(Pc.Services == 1 && !Pc.Unhandled && !Pc.Storm);
    HOST_CHECK(Pc.Gpe[4] == 0x04);
    HOST_CHECK(Number("LVLC") == Level);
    Pc.Source[0] = 0;
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Number("LVLC") == Level + 1);
    HOST_CHECK(Pc.Gpe[4] == 0x06 && !Pc.Gpe[0]);
    HOST_CHECK(!RunWork());

    Pc.Source[0] = 0x02;
    Interrupt();
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Number("LVLC") == Level + 2);
    HOST_CHECK(!Pc.Storm);
    Pc.Source[0] = 0;
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Number("LVLC") == Level + 3 && !RunWork());

    Pc.Gpe[0] = 0x02;
    Interrupt();
    HOST_CHECK(Pc.Gpe[0] == 0x02 && Pc.Gpe[4] == 0x04);
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(!Pc.Gpe[0] && Pc.Gpe[4] == 0x06 && !RunWork());
    ++Level;

    Pc.Gpe[0] = 0x04;
    Interrupt();
    HOST_CHECK(!Pc.Gpe[0] && Pc.Gpe[4] == 0x02);
    Pc.Gpe[0] = 0x04;
    Interrupt();
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Number("EDGC") == Edge + 1);
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Number("EDGC") == Edge + 2 && !RunWork());

    Pc.Gpe[2] = 0x08;
    Interrupt();
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Number("LVLC") == Level + 0x103);
    HOST_CHECK(!Pc.Unhandled && !Pc.Storm);

    Pc.Gpe[0] = 0x04;
    Interrupt();
    Stop(Events);
    HOST_CHECK(Number("EDGC") == Edge + 3);
    HOST_CHECK(!Pc.Gpe[4] && !Pc.Gpe[6]);
}

static void
TestHeldLevel(void)
{
    AML_NODE *Wake = AmlPath(Context.Root, "\\_SB.WAKE", 9);
    uint64_t Level = Number("LVLC"), Edge = Number("EDGC");
    AML_EVENTS *Events;
    unsigned I;

    memset(&Pc, 0, sizeof(Pc));
    Notifications = 0;
    Events = Start();
    if (!Events)
        return;
    AmlFinalizeEvents(Events);
    HOST_CHECK(Wake && AmlInstallNotify(Events, Wake, Notify, &Notifications) == AmlEventSuccess);
    HOST_CHECK(AmlInstallFixedEvent(Events, AmlFixedPowerButton, Button, &Buttons) == AmlEventSuccess);
    Pc.Source[0] = 0x02;
    Interrupt();
    for (I = 0; I < 32; ++I)
    {
        HOST_CHECK(Pc.Gpe[4] == 0x04 && Pc.Gpe[0] == 0x02);
        Pc.Gpe[0] |= 0x04;
        Interrupt();
        HOST_CHECK(AmlSendNotify(Events, Wake, I) == AmlEventSuccess);
        HOST_CHECK(RunWork() == 3);
        HOST_CHECK(Number("LVLC") == Level + 1);
        HOST_CHECK(Number("EDGC") == Edge + 1);
        ++Level;
        ++Edge;
        HOST_CHECK(Notifications == I + 1 && Notified == Wake && NotifiedValue == I);
        HOST_CHECK(Pc.Services == 1 + 2 * (I + 1) && !Pc.Storm && !Pc.Unhandled);
    }

    HOST_CHECK(AmlRemoveFixedEvent(Events, AmlFixedPowerButton) == AmlEventSuccess);
    HOST_CHECK(Number("LVLC") == Level + 1);
    HOST_CHECK(AmlRemoveNotify(Events, Wake, Notify) == AmlEventSuccess);
    HOST_CHECK(Number("LVLC") == Level + 2);
    HOST_CHECK(AmlMaskEvent(Events, NULL, 1, 1) == AmlEventSuccess);
    HOST_CHECK(Number("LVLC") == Level + 3 && !RunWork());
    HOST_CHECK(Pc.Gpe[4] == 0x04);
    HOST_CHECK(AmlMaskEvent(Events, NULL, 1, 0) == AmlEventSuccess);
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Number("LVLC") == Level + 4);
    Pc.Source[2] = 0x08;
    Interrupt();
    HOST_CHECK(AmlMaskEvent(Events, NULL, 2, 1) == AmlEventSuccess);
    HOST_CHECK(Number("LVLC") == Level + 0x105);
    HOST_CHECK(!Pc.Gpe[4] && !Pc.Gpe[6]);
    HOST_CHECK(RunWork() == 2);
    HOST_CHECK(Number("LVLC") == Level + 0x206);
    Stop(Events);
    HOST_CHECK(Number("LVLC") == Level + 0x307);
    HOST_CHECK(!Pc.Gpe[4] && !Pc.Gpe[6]);
}

/* On the way to sleep a wake event that arrives, or that is still being served, is a reason to stay awake */
static void
TestSleepEntry(void)
{
    AML_NODE *Wake = AmlPath(Context.Root, "\\_SB.WAKE", 9);
    AML_EVENTS *Events;

    memset(&Pc, 0, sizeof(Pc));
    Wakes = 0;
    Events = Start();
    if (!Events)
        return;
    AmlFinalizeEvents(Events);
    HOST_CHECK(AmlSetupWakeEvent(Events, NULL, 2, Wake) == AmlEventSuccess);
    HOST_CHECK(AmlEnableEvent(Events, NULL, 2) == AmlEventSuccess);
    HOST_CHECK(AmlEnableWakeEvent(Events, NULL, 2, 1) == AmlEventSuccess);

    /* While the system works it is an event like any other */
    Pc.Gpe[0] |= 0x04;
    Interrupt();
    HOST_CHECK(RunWork() == 1 && !Wakes);

    /* Nothing arrives: only the wake events stay on */
    HOST_CHECK(AmlEnableAllEvents(Events, 1) == AmlEventSuccess && !Wakes && Pc.Gpe[4] == 0x04);
    Pc.Gpe[0] |= 0x02;
    Interrupt();
    HOST_CHECK(!RunWork() && !Wakes);
    Pc.Gpe[0] = 0;

    /* The event arrives after the switch */
    Pc.Gpe[0] |= 0x04;
    Interrupt();
    HOST_CHECK(Wakes == 1 && RunWork() == 1 && Pc.Gpe[4] == 0x04);
    HOST_CHECK(AmlResumeEvents(Events) == AmlEventSuccess && Pc.Gpe[4] == 0x06);
    Pc.Gpe[0] |= 0x04;
    Interrupt();
    HOST_CHECK(Wakes == 1 && RunWork() == 1);

    /* The events were taken before the switch and their methods have not run: only the wake event counts */
    Pc.Gpe[0] |= 0x02;
    Interrupt();
    HOST_CHECK(AmlEnableAllEvents(Events, 1) == AmlEventSuccess && Wakes == 1);
    HOST_CHECK(RunWork() == 1 && Pc.Gpe[4] == 0x04);
    HOST_CHECK(AmlResumeEvents(Events) == AmlEventSuccess);
    Pc.Gpe[0] |= 0x04;
    Interrupt();
    HOST_CHECK(AmlEnableAllEvents(Events, 1) == AmlEventSuccess && Wakes == 2);
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(AmlResumeEvents(Events) == AmlEventSuccess && Pc.Gpe[4] == 0x06 && Wakes == 2);
    HOST_CHECK(!Pc.Storm);
    Stop(Events);
}

static void
TestFixedEvents(void)
{
    AML_NODE *Wake = AmlPath(Context.Root, "\\_SB.WAKE", 9);
    AML_EVENTS *Events;

    memset(&Pc, 0, sizeof(Pc));
    Buttons = Notifications = 0;
    Events = Start();
    if (!Events)
        return;
    HOST_CHECK(AmlInstallFixedEvent(Events, AmlFixedPowerButton, Button, &Buttons) == AmlEventSuccess);
    HOST_CHECK(Pc.Fixed[3] == 0x01);
    Pc.Fixed[1] = 0x01;
    Interrupt();
    HOST_CHECK(Buttons == 1 && !Pc.Fixed[1] && !Pc.Storm && !Pc.Unhandled);
    HOST_CHECK(AmlRemoveFixedEvent(Events, AmlFixedPowerButton) == AmlEventSuccess);
    HOST_CHECK(!Pc.Fixed[3]);
    Pc.Fixed[1] = Pc.Fixed[3] = 0x01;
    Interrupt();
    HOST_CHECK(Buttons == 1 && !Pc.Fixed[3] && !Pc.Storm);

    HOST_CHECK(Wake && AmlInstallNotify(Events, Wake, Notify, &Notifications) == AmlEventSuccess);
    HOST_CHECK(AmlSendNotify(Events, Wake, 0x80) == AmlEventSuccess);
    HostDrain();
    HOST_CHECK(Notifications == 1 && Notified == Wake && NotifiedValue == 0x80);
    HOST_CHECK(AmlRemoveNotify(Events, Wake, Notify) == AmlEventSuccess);
    Stop(Events);
}

static void
TestControllerQueries(void)
{
    static const EC_HOST Protocol = {EcRead, EcWrite, EcPause};
    BUS_CONTROLLER Controller = {.Node = AmlPath(Context.Root, "\\_SB.EC0_", 9), .Protocol = {&Protocol, &Ec}, .Gpe = 5};
    AML_NODE *Log = Controller.Node ? AmlChild(Controller.Node, "QLOG") : NULL;

    HOST_CHECK(Log != NULL);
    if (!Log)
        return;
    memset(&Pc, 0, sizeof(Pc));
    LbpEvents = Start();
    if (!LbpEvents)
        return;
    Controller.Work = HostCreateWork();
    HOST_CHECK(AmlInstallEvent(LbpEvents, NULL, 5, AmlEventEdge, 0, LbpServiceController, &Controller) == AmlEventSuccess);
    HOST_CHECK(AmlEnableEvent(LbpEvents, NULL, 5) == AmlEventSuccess);
    HOST_CHECK(Pc.Gpe[4] == 0x20);

    Ec.Pending[0] = 0x12;
    Ec.Pending[1] = 0x55;
    Ec.Pending[2] = 0xAF;
    Ec.Count = 3;
    Pc.Gpe[0] = 0x20;
    Interrupt();
    HOST_CHECK(!Ec.Methods && !Pc.Gpe[4] && !Pc.Gpe[0]);
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Log->Value.Number == 0x12AF && Ec.Methods == 2 && !Ec.Count);
    HOST_CHECK(Pc.Gpe[4] == 0x20 && !RunWork());

    Ec.Pending[0] = 0x12;
    Ec.Count = Ec.Rearm = 1;
    Pc.Gpe[0] = 0x20;
    Interrupt();
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Log->Value.Number == 0x12AF12AF && !Ec.Count);
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Log->Value.Number == 0x12AF12AF && Pc.Gpe[4] == 0x20 && !RunWork());

    Ec.Pending[0] = 0x12;
    Ec.Count = Ec.Refused = 1;
    Pc.Gpe[0] = 0x20;
    Interrupt();
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Ec.Methods == 4 && Ec.Count == 1 && Pc.Gpe[4] == 0x20);
    Ec.Refused = 0;
    TestBus.AmlStopping = TRUE;
    Pc.Gpe[0] = 0x20;
    Interrupt();
    HOST_CHECK(RunWork() == 1);
    HOST_CHECK(Ec.Methods == 4 && Ec.Count == 1);
    TestBus.AmlStopping = FALSE;

    HOST_CHECK(AmlRemoveEvent(LbpEvents, NULL, 5, LbpServiceController) == AmlEventSuccess);
    HostDeleteWork(Controller.Work);
    HOST_CHECK(!Pc.Unhandled);
    Stop(LbpEvents);
    LbpEvents = NULL;
}

static void
TestAllocationFailures(void)
{
    AML_EVENTS *Events;
    AML_EVENT_STATUS Status;
    unsigned Limit;

    for (Limit = 0; Limit < 32; ++Limit)
    {
        memset(&Pc, 0, sizeof(Pc));
        Pc.AllocationLimit = Limit;
        Pc.Gpe[0] = Pc.Gpe[4] = Pc.Source[0] = 0x02;
        Events = NULL;
        Status = AmlStartEvents(&Host, &Hardware, Context.Root, &Events);
        HOST_CHECK(!Pc.Storm);
        if (Status == AmlEventSuccess)
        {
            Stop(Events);
            break;
        }
        HOST_CHECK(Status == AmlEventNoMemory && !Pc.Service && !Pc.Maps && !Pc.Entered && !Pc.Namespace);
    }
    HOST_CHECK(Limit > 2 && Limit < 32);
}

int
main(int argc, char **argv)
{
    static uint8_t Table[8192];
    size_t Size = 0;
    FILE *File = argc > 1 ? fopen(argv[1], "rb") : NULL;

    if (File)
    {
        Size = fread(Table, 1, sizeof(Table), File);
        fclose(File);
    }
    HOST_CHECK(Size > 36 && Size < sizeof(Table));
    if (Size <= 36)
        return 1;
    Context.Allocate = HeapAllocate;
    HOST_CHECK(AmlLoad(&Context, Table + 36, Size - 36));
    if (HostCheckFailures)
        return 1;
    TestInitialization();
    TestFirmwareLeftovers();
    TestMethods();
    TestHeldLevel();
    TestSleepEntry();
    TestFixedEvents();
    TestControllerQueries();
    TestAllocationFailures();
    printf("events: %u checks, %u failures\n", HostChecks, HostCheckFailures);
    return HostCheckFailures != 0;
}
