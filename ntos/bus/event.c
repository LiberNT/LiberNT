/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI 6.6 general-purpose events, fixed events and notifications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "event.h"
#include <string.h>
#ifdef _NTOSKRNL_
#include <ntifs.h>
#else
#include <assert.h>
#define ASSERT assert
#endif

#define AML_EVENT_USERS 255u
#define AML_EVENT_REGISTERS 0x2000u
#define AML_FIXED_GLOBAL_LOCK 0x0020u
#define AML_FIXED_WAKE 0x8000u
#define AML_FIXED_ALL 0x0721u
#define AML_CONTROL_RELEASE 0x0004u
#define AML_LOCK_PENDING 1u
#define AML_LOCK_OWNED 2u

typedef struct _AML_WAKE
{
    struct _AML_WAKE *Next;
    AML_NODE *Device;
} AML_WAKE;

typedef struct _AML_GPE
{
    struct _AML_GPE_BLOCK *Block;
    AML_NODE *Method;
    AML_GPE_HANDLER Handler;
    void *Context, *Work;
    AML_WAKE *Devices;
    struct _AML_GPE *NextDeferred;
    uint8_t Users, MethodEdge, HandlerEdge, Raw;
    uint8_t Automatic, Withheld, Wake, WakeEnabled;
    uint8_t Masked, Suspended, Quiescing, Handling, Pending, ClearLater, Deferred;
} AML_GPE;

typedef struct _AML_LINE
{
    struct _AML_LINE *Next;
    AML_EVENTS *Events;
    void *Handle;
    uint32_t Vector;
    unsigned Blocks;
} AML_LINE;

typedef struct _AML_GPE_BLOCK
{
    struct _AML_GPE_BLOCK *Next;
    AML_EVENTS *Events;
    AML_NODE *Device;
    AML_LINE *Line;
    void *Handle;
    unsigned Base, Registers, Removing;
    AML_GPE Items[1];
} AML_GPE_BLOCK;

typedef struct _AML_NOTIFY
{
    struct _AML_NOTIFY *Next;
    AML_NODE *Node;
    AML_NOTIFY_HANDLER Handler;
    void *Context;
} AML_NOTIFY;

typedef struct _AML_NOTIFICATION
{
    AML_EVENTS *Events;
    AML_NODE *Node;
    uint64_t Value;
    void *Work;
} AML_NOTIFICATION;

typedef struct _AML_FIXED
{
    AML_FIXED_HANDLER Handler;
    void *Context;
    unsigned Enabled;
} AML_FIXED;

struct _AML_EVENTS
{
    const AML_EVENT_HOST *Host;
    AML_NODE *Root, *Gpe;
    AML_GPE_BLOCK *Blocks;
    AML_LINE *Lines, *System;
    AML_NOTIFY *Notify;
    AML_FIXED Fixed[AmlFixedCount];
    void *Status[2], *Control[2];
    unsigned StatusLength[2], ControlLength[2];
    volatile uint32_t *GlobalLock;
    uint32_t LockSequence;
    int LockHeld;
    int Draining, Sleeping;
    AML_GPE *Deferred;
};

static const uint16_t AmlFixedBits[AmlFixedCount] = {0x0001, 0x0100, 0x0200, 0x0400};

static AML_GPE *
AmlFindGpe(AML_EVENTS *Events, const AML_NODE *Device, uint16_t Index)
{
    AML_GPE_BLOCK *Block;

    if (!Device)
        Device = Events->Gpe;
    for (Block = Events->Blocks; Block; Block = Block->Next)
        if (Block->Device == Device && Index >= Block->Base && Index - Block->Base < Block->Registers * 8)
            return &Block->Items[Index - Block->Base];
    return NULL;
}

static unsigned
AmlGpeOffset(const AML_GPE *Gpe)
{
    ASSERT(Gpe >= Gpe->Block->Items);
    ASSERT((size_t)(Gpe - Gpe->Block->Items) < Gpe->Block->Registers * 8);
    return (unsigned)(Gpe - Gpe->Block->Items);
}

static int
AmlGpeHandled(const AML_GPE *Gpe)
{
    return Gpe->Handler || Gpe->Method || Gpe->Devices;
}

static int
AmlGpeWanted(const AML_GPE *Gpe)
{
    return Gpe->Users && AmlGpeHandled(Gpe) && !Gpe->Masked && !Gpe->Suspended && !Gpe->Quiescing &&
           !Gpe->Handling && !Gpe->Deferred && !Gpe->Block->Removing;
}

static int
AmlGpeEdge(const AML_GPE *Gpe)
{
    return Gpe->Handler ? Gpe->HandlerEdge : Gpe->Method ? Gpe->MethodEdge : 0;
}

static int
AmlEnableGpeHardware(AML_GPE *Gpe, int Enable)
{
    const AML_EVENT_HOST *Host = Gpe->Block->Events->Host;
    unsigned Offset = AmlGpeOffset(Gpe), Register = Gpe->Block->Registers + Offset / 8;
    uint32_t Value, Bit = 1u << (Offset % 8);

    if (!Host->Read(Gpe->Block->Handle, Register, 1, &Value))
        return 0;
    Value = Enable ? Value | Bit : Value & ~Bit;
    return Host->Write(Gpe->Block->Handle, Register, 1, Value & 0xff);
}

static int
AmlApplyGpe(AML_GPE *Gpe)
{
    return AmlEnableGpeHardware(Gpe, Gpe->Block->Events->Sleeping ? Gpe->WakeEnabled : AmlGpeWanted(Gpe));
}

static int
AmlClearGpeHardware(AML_GPE *Gpe)
{
    unsigned Offset = AmlGpeOffset(Gpe);
    return Gpe->Block->Events->Host->Write(Gpe->Block->Handle, Offset / 8, 1, 1u << (Offset % 8));
}

static int
AmlReadGpeHardware(AML_GPE *Gpe, int *Enabled, int *Status)
{
    const AML_EVENT_HOST *Host = Gpe->Block->Events->Host;
    unsigned Offset = AmlGpeOffset(Gpe);
    uint32_t State, Enable;

    if (!Host->Read(Gpe->Block->Handle, Offset / 8, 1, &State) ||
        !Host->Read(Gpe->Block->Handle, Gpe->Block->Registers + Offset / 8, 1, &Enable))
        return 0;
    *Status = !!(State & (1u << (Offset % 8)));
    *Enabled = !!(Enable & (1u << (Offset % 8)));
    return 1;
}

static void
AmlFinishGpe(AML_GPE *Gpe)
{
    if (Gpe->ClearLater)
        (void)AmlClearGpeHardware(Gpe);
    Gpe->ClearLater = 0;
    Gpe->Handling = 0;
    (void)AmlApplyGpe(Gpe);
}

static void
AmlRunGpe(void *Opaque)
{
    AML_GPE *Gpe = Opaque;
    AML_EVENTS *Events = Gpe->Block->Events;
    const AML_EVENT_HOST *Host = Events->Host;
    AML_WAKE *Wake;
    uintptr_t State;
    int Method;

    State = Host->Lock();
    ASSERT(Gpe->Pending);
    Method = Gpe->Method != NULL;
    Wake = Method ? NULL : Gpe->Devices;
    Host->Unlock(State);
    if (Method)
        Host->Evaluate(&Gpe->Method);
    while (Wake)
    {
        (void)AmlSendNotify(Events, Wake->Device, AML_NOTIFY_DEVICE_WAKE);
        State = Host->Lock();
        Wake = Gpe->Method ? NULL : Wake->Next;
        Host->Unlock(State);
    }
    State = Host->Lock();
    ASSERT(Gpe->Pending);
    Gpe->Pending = 0;
    if (Gpe->ClearLater && Events->Draining && !Gpe->Block->Removing)
    {
        ASSERT(!Gpe->Deferred);
        ASSERT(!Gpe->NextDeferred);
        Gpe->Deferred = 1;
        Gpe->NextDeferred = Events->Deferred;
        Events->Deferred = Gpe;
    }
    AmlFinishGpe(Gpe);
    Host->Unlock(State);
}

/* A held level must not refill the work queue while a handler is being detached. */
static void
AmlDrainEvents(AML_EVENTS *Events)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_GPE *Gpe;
    uintptr_t State = Host->Lock();

    ASSERT(!Events->Draining);
    ASSERT(!Events->Deferred);
    Events->Draining = 1;
    Host->Unlock(State);
    Host->Drain();
    State = Host->Lock();
    ASSERT(Events->Draining);
    Events->Draining = 0;
    while ((Gpe = Events->Deferred) != NULL)
    {
        ASSERT(Gpe->Deferred);
        ASSERT(!Gpe->Pending);
        Events->Deferred = Gpe->NextDeferred;
        Gpe->NextDeferred = NULL;
        Gpe->Deferred = 0;
        (void)AmlApplyGpe(Gpe);
        Host->Unlock(State);
        State = Host->Lock();
    }
    Host->Unlock(State);
}

static unsigned
AmlDispatchGpe(AML_GPE *Gpe)
{
    AML_GPE_BLOCK *Block = Gpe->Block;
    const AML_EVENT_HOST *Host = Block->Events->Host;
    AML_GPE_HANDLER Handler;
    void *Context, *Work;
    uint16_t Index = (uint16_t)(Block->Base + AmlGpeOffset(Gpe));
    uintptr_t State;
    unsigned Result;
    int Edge;

    State = Host->Lock();
    if (Block->Events->Sleeping && Gpe->WakeEnabled && !Gpe->Handler)
        Host->Wake();
    if (!AmlGpeWanted(Gpe))
    {
        if (!Gpe->WakeEnabled)
            (void)AmlEnableGpeHardware(Gpe, 0);
        Host->Unlock(State);
        return 0;
    }
    Handler = Gpe->Handler;
    Context = Gpe->Context;
    if (Handler && Gpe->Raw)
    {
        Host->Unlock(State);
        return Handler(Context, Block->Device, Index) & AML_EVENT_HANDLED;
    }
    if (!AmlEnableGpeHardware(Gpe, 0))
    {
        Host->Unlock(State);
        return 0;
    }
    Gpe->Handling = 1;
    if (Gpe->Pending)
    {
        ASSERT(!Handler);
        Host->Unlock(State);
        return AML_EVENT_HANDLED;
    }
    Edge = AmlGpeEdge(Gpe);
    if (Edge && !AmlClearGpeHardware(Gpe))
    {
        Gpe->Handling = 0;
        (void)AmlApplyGpe(Gpe);
        Host->Unlock(State);
        return 0;
    }
    Gpe->ClearLater = !Edge;
    if (Handler)
    {
        Host->Unlock(State);
        Result = Handler(Context, Block->Device, Index);
        if (Result & AML_EVENT_REENABLE)
        {
            State = Host->Lock();
            AmlFinishGpe(Gpe);
            Host->Unlock(State);
        }
        return Result & AML_EVENT_HANDLED;
    }
    ASSERT(Gpe->Work != NULL);
    Gpe->Pending = 1;
    Work = Gpe->Work;
    Host->Unlock(State);
    Host->Queue(Work, 0, AmlRunGpe, Gpe);
    return AML_EVENT_HANDLED;
}

static void
AmlPollGpe(AML_GPE *Gpe)
{
    const AML_EVENT_HOST *Host = Gpe->Block->Events->Host;
    uintptr_t State = Host->Lock();
    int Enabled = 0, Status = 0, Ready;

    Ready = AmlGpeEdge(Gpe) && !(Gpe->Handler && Gpe->Raw) && AmlGpeWanted(Gpe) &&
            AmlReadGpeHardware(Gpe, &Enabled, &Status) && Enabled && Status;
    Host->Unlock(State);
    if (Ready)
        (void)AmlDispatchGpe(Gpe);
}

static unsigned
AmlServiceBlock(AML_GPE_BLOCK *Block)
{
    const AML_EVENT_HOST *Host = Block->Events->Host;
    uint32_t Status, Enable;
    unsigned Register, Bit, Result = 0;
    uintptr_t State;
    int Success;

    for (Register = 0; Register < Block->Registers; ++Register)
    {
        State = Host->Lock();
        Success = Host->Read(Block->Handle, Register, 1, &Status) &&
                  Host->Read(Block->Handle, Block->Registers + Register, 1, &Enable);
        Host->Unlock(State);
        if (!Success)
            continue;
        Status &= Enable;
        for (Bit = 0; Bit < 8; ++Bit)
            if (Status & (1u << Bit))
                Result |= AmlDispatchGpe(&Block->Items[Register * 8 + Bit]);
    }
    return Result;
}

static int
AmlReadFixed(AML_EVENTS *Events, int Enable, uint32_t *Value)
{
    uint32_t Part;
    unsigned I;

    *Value = 0;
    for (I = 0; I < 2; ++I)
    {
        if (!Events->Status[I])
            continue;
        if (!Events->Host->Read(Events->Status[I], Enable ? Events->StatusLength[I] / 2 : 0, 2, &Part))
            return 0;
        *Value |= Part & 0xffff;
    }
    return 1;
}

static int
AmlClearFixed(AML_EVENTS *Events, uint32_t Bits)
{
    unsigned I;
    int Success = 1;

    for (I = 0; I < 2; ++I)
        if (Events->Status[I] && !Events->Host->Write(Events->Status[I], 0, 2, Bits))
            Success = 0;
    return Success;
}

static int
AmlEnableFixed(AML_EVENTS *Events, uint32_t Bits, int Enable)
{
    uint32_t Value;
    unsigned I, Offset;

    for (I = 0; I < 2; ++I)
    {
        if (!Events->Status[I])
            continue;
        Offset = Events->StatusLength[I] / 2;
        if (!Events->Host->Read(Events->Status[I], Offset, 2, &Value))
            return 0;
        Value = Enable ? Value | Bits : Value & ~Bits;
        if (!Events->Host->Write(Events->Status[I], Offset, 2, Value & 0xffff))
            return 0;
    }
    return 1;
}

static unsigned
AmlServiceFixed(AML_EVENTS *Events)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_FIXED_HANDLER Handler;
    void *Context;
    uint32_t Status, Enable;
    unsigned I, Result = 0;
    uintptr_t State;

    if (!Events->Status[0] && !Events->Status[1])
        return 0;
    State = Host->Lock();
    if (!AmlReadFixed(Events, 0, &Status) || !AmlReadFixed(Events, 1, &Enable))
        Status = Enable = 0;
    Host->Unlock(State);
    Status &= Enable;
    if (Status & AML_FIXED_GLOBAL_LOCK)
    {
        State = Host->Lock();
        (void)AmlClearFixed(Events, AML_FIXED_GLOBAL_LOCK);
        Host->Unlock(State);
        Host->SignalGlobalLock();
        Result = AML_EVENT_HANDLED;
    }
    for (I = 0; I < AmlFixedCount; ++I)
    {
        if (!(Status & AmlFixedBits[I]))
            continue;
        State = Host->Lock();
        Handler = Events->Fixed[I].Handler;
        Context = Events->Fixed[I].Context;
        (void)AmlClearFixed(Events, AmlFixedBits[I]);
        if (!Handler)
            (void)AmlEnableFixed(Events, AmlFixedBits[I], 0);
        Host->Unlock(State);
        if (Handler)
            Result |= Handler(Context) & AML_EVENT_HANDLED;
    }
    return Result;
}

static unsigned
AmlServiceLine(void *Opaque)
{
    AML_LINE *Line = Opaque;
    AML_EVENTS *Events = Line->Events;
    const AML_EVENT_HOST *Host = Events->Host;
    AML_GPE_BLOCK *Block;
    unsigned Result = 0;
    uintptr_t State;

    if (Line->Vector == Events->System->Vector)
        Result = AmlServiceFixed(Events);
    State = Host->Lock();
    Block = Events->Blocks;
    Host->Unlock(State);
    while (Block)
    {
        if (Block->Line == Line)
            Result |= AmlServiceBlock(Block);
        State = Host->Lock();
        Block = Block->Next;
        Host->Unlock(State);
    }
    return Result;
}

static AML_LINE *
AmlOpenLine(AML_EVENTS *Events, uint32_t Vector)
{
    AML_LINE *Line;

    for (Line = Events->Lines; Line; Line = Line->Next)
        if (Line->Vector == Vector)
            return Line;
    Line = Events->Host->Allocate(sizeof(*Line));
    if (!Line)
        return NULL;
    memset(Line, 0, sizeof(*Line));
    Line->Events = Events;
    Line->Vector = Vector;
    if (!Events->System)
        Events->System = Line;
    if (!Events->Host->Connect(Vector, AmlServiceLine, Line, &Line->Handle))
    {
        if (Events->System == Line)
            Events->System = NULL;
        Events->Host->Free(Line);
        return NULL;
    }
    Line->Next = Events->Lines;
    Events->Lines = Line;
    return Line;
}

static void
AmlCloseLine(AML_EVENTS *Events, AML_LINE *Line)
{
    AML_LINE **Link;

    if (Line->Blocks || Line == Events->System)
        return;
    for (Link = &Events->Lines; *Link != Line; Link = &(*Link)->Next)
        ASSERT(*Link != NULL);
    *Link = Line->Next;
    Events->Host->Disconnect(Line->Handle);
    AmlDrainEvents(Events);
    Events->Host->Free(Line);
}

static int
AmlGpeDigit(char Character)
{
    if (Character >= '0' && Character <= '9')
        return Character - '0';
    if (Character >= 'A' && Character <= 'F')
        return Character - 'A' + 10;
    return -1;
}

static AML_EVENT_STATUS
AmlMatchBlock(AML_GPE_BLOCK *Block)
{
    const AML_EVENT_HOST *Host = Block->Events->Host;
    AML_EVENT_STATUS Result = AmlEventSuccess;
    AML_NODE *Node;
    AML_GPE *Gpe;
    void *Work;
    uintptr_t State;
    int High, Low;
    unsigned Index;

    for (Node = Block->Device ? Block->Device->Child : NULL; Node; Node = Node->Next)
    {
        if (Node->Value.Kind != AmlMethod || Node->Name[0] != '_' || (Node->Name[1] != 'L' && Node->Name[1] != 'E'))
            continue;
        High = AmlGpeDigit(Node->Name[2]);
        Low = AmlGpeDigit(Node->Name[3]);
        if (High < 0 || Low < 0)
            continue;
        Index = (unsigned)High * 16 + (unsigned)Low;
        if (Index < Block->Base || Index - Block->Base >= Block->Registers * 8)
            continue;
        Gpe = &Block->Items[Index - Block->Base];
        if (Gpe->Method)
            continue;
        Work = Host->CreateWork();
        if (!Work)
        {
            Result = AmlEventNoMemory;
            continue;
        }
        State = Host->Lock();
        if (!Gpe->Work)
        {
            Gpe->Work = Work;
            Work = NULL;
        }
        Gpe->MethodEdge = Node->Name[1] == 'E';
        Gpe->Method = Node;
        Host->Unlock(State);
        if (Work)
            Host->DeleteWork(Work);
    }
    return Result;
}

AML_EVENT_STATUS
AmlMatchEvents(AML_EVENTS *Events)
{
    AML_EVENT_STATUS Result = AmlEventSuccess, Status;
    AML_GPE_BLOCK *Block;

    for (Block = Events->Blocks; Block; Block = Block->Next)
    {
        Status = AmlMatchBlock(Block);
        if (Status != AmlEventSuccess)
            Result = Status;
    }
    return Result;
}

void
AmlForgetEvents(AML_EVENTS *Events, const AML_TABLE *Table)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_GPE_BLOCK *Block;
    AML_GPE *Gpe;
    unsigned I;
    uintptr_t State;

    ASSERT(Table != NULL);
    for (Block = Events->Blocks; Block; Block = Block->Next)
    {
        for (I = 0; I < Block->Registers * 8; ++I)
        {
            Gpe = &Block->Items[I];
            State = Host->Lock();
            if (Gpe->Method && Gpe->Method->Table == Table)
            {
                Gpe->Method = NULL;
                if (Gpe->Automatic && !Gpe->Withheld && Gpe->Users)
                    --Gpe->Users;
                Gpe->Automatic = Gpe->Withheld = 0;
                (void)AmlApplyGpe(Gpe);
            }
            Host->Unlock(State);
        }
    }
}

static void
AmlFreeBlock(AML_GPE_BLOCK *Block)
{
    const AML_EVENT_HOST *Host = Block->Events->Host;
    AML_WAKE *Wake;
    unsigned I;

    for (I = 0; I < Block->Registers * 8; ++I)
    {
        ASSERT(!Block->Items[I].Pending);
        ASSERT(!Block->Items[I].Deferred);
        ASSERT(!Block->Items[I].NextDeferred);
        while ((Wake = Block->Items[I].Devices) != NULL)
        {
            Block->Items[I].Devices = Wake->Next;
            Host->Free(Wake);
        }
        if (Block->Items[I].Work)
            Host->DeleteWork(Block->Items[I].Work);
    }
    Host->Unmap(Block->Handle, Block->Registers * 2);
    Host->Free(Block);
}

static AML_EVENT_STATUS
AmlCreateBlock(AML_EVENTS *Events, AML_NODE *Device, unsigned Space, uint64_t Address, unsigned Registers, unsigned Base, uint32_t Vector)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status;
    AML_GPE_BLOCK *Block, **Link;
    AML_LINE *Line;
    size_t Size;
    unsigned I;
    uintptr_t State;

    ASSERT(Registers && Registers < AML_EVENT_REGISTERS);
    ASSERT(Base + Registers * 8 <= 0x10000);
    Size = offsetof(AML_GPE_BLOCK, Items) + (size_t)Registers * 8 * sizeof(AML_GPE);
    Block = Host->Allocate(Size);
    if (!Block)
        return AmlEventNoMemory;
    memset(Block, 0, Size);
    Block->Events = Events;
    Block->Device = Device;
    Block->Registers = Registers;
    Block->Base = Base;
    for (I = 0; I < Registers * 8; ++I)
        Block->Items[I].Block = Block;
    if (!Host->Map(Space, Address, Registers * 2, &Block->Handle))
    {
        Host->Free(Block);
        return AmlEventHardware;
    }
    Status = AmlEventHardware;
    for (I = 0; I < Registers; ++I)
        if (!Host->Write(Block->Handle, Registers + I, 1, 0) || !Host->Write(Block->Handle, I, 1, 0xff))
            goto Fail;
    Status = AmlEventNoMemory;
    Line = AmlOpenLine(Events, Vector);
    if (!Line)
        goto Fail;
    Block->Line = Line;
    ++Line->Blocks;
    Host->EnterNamespace();
    Status = AmlMatchBlock(Block);
    if (Status == AmlEventSuccess)
    {
        State = Host->Lock();
        for (Link = &Events->Blocks; *Link; Link = &(*Link)->Next)
            ;
        *Link = Block;
        Host->Unlock(State);
    }
    Host->LeaveNamespace();
    if (Status == AmlEventSuccess)
        return Status;
    --Line->Blocks;
    AmlCloseLine(Events, Line);
Fail:
    AmlFreeBlock(Block);
    return Status;
}

AML_EVENT_STATUS
AmlAddEventBlock(AML_EVENTS *Events, AML_NODE *Device, unsigned Space, uint64_t Address, unsigned Registers, uint32_t Vector)
{
    AML_EVENT_STATUS Status = AmlEventExists;
    AML_GPE_BLOCK *Block;

    if (!Device || Device->Value.Kind != AmlDevice || !Registers || Registers >= AML_EVENT_REGISTERS)
        return AmlEventInvalid;
    Events->Host->Enter();
    for (Block = Events->Blocks; Block && Block->Device != Device; Block = Block->Next)
        ;
    if (!Block)
        Status = AmlCreateBlock(Events, Device, Space, Address, Registers, 0, Vector);
    Events->Host->Leave();
    return Status;
}

static void
AmlStopBlock(AML_GPE_BLOCK *Block)
{
    const AML_EVENT_HOST *Host = Block->Events->Host;
    unsigned I;
    uintptr_t State;

    State = Host->Lock();
    if (Block->Removing)
    {
        Host->Unlock(State);
        return;
    }
    Block->Removing = 1;
    Host->Unlock(State);
    for (I = 0; I < Block->Registers; ++I)
    {
        State = Host->Lock();
        (void)Host->Write(Block->Handle, Block->Registers + I, 1, 0);
        Host->Unlock(State);
    }
}

static void
AmlDeleteBlock(AML_GPE_BLOCK *Block)
{
    AML_EVENTS *Events = Block->Events;
    const AML_EVENT_HOST *Host = Events->Host;
    AML_GPE_BLOCK **Link;
    uintptr_t State;

    AmlStopBlock(Block);
    AmlDrainEvents(Events);
    Host->EnterNamespace();
    State = Host->Lock();
    for (Link = &Events->Blocks; *Link != Block; Link = &(*Link)->Next)
        ASSERT(*Link != NULL);
    *Link = Block->Next;
    Host->Unlock(State);
    Host->LeaveNamespace();
    AmlDrainEvents(Events);
    ASSERT(Block->Line->Blocks);
    --Block->Line->Blocks;
    AmlCloseLine(Events, Block->Line);
    AmlFreeBlock(Block);
}

AML_EVENT_STATUS
AmlRemoveEventBlock(AML_EVENTS *Events, AML_NODE *Device)
{
    AML_GPE_BLOCK *Block;

    if (!Device || Device == Events->Gpe)
        return AmlEventInvalid;
    Events->Host->Enter();
    for (Block = Events->Blocks; Block && Block->Device != Device; Block = Block->Next)
        ;
    if (Block)
        AmlDeleteBlock(Block);
    Events->Host->Leave();
    return Block ? AmlEventSuccess : AmlEventNotFound;
}

void
AmlFinalizeEvents(AML_EVENTS *Events)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_GPE_BLOCK *Block;
    AML_GPE *Gpe;
    unsigned I;
    uintptr_t State;
    int Ready;

    Host->Enter();
    for (Block = Events->Blocks; Block; Block = Block->Next)
    {
        for (I = 0; I < Block->Registers * 8; ++I)
        {
            Gpe = &Block->Items[I];
            Ready = 0;
            State = Host->Lock();
            if (Gpe->Method && !Gpe->Wake && !Gpe->Automatic && Gpe->Users < AML_EVENT_USERS)
            {
                Gpe->Automatic = 1;
                Gpe->Withheld = Gpe->Handler != NULL;
                if (!Gpe->Withheld)
                {
                    Ready = !Gpe->Users++;
                    (void)AmlApplyGpe(Gpe);
                }
            }
            Host->Unlock(State);
            if (Ready)
                AmlPollGpe(Gpe);
        }
    }
    Host->Leave();
}

static AML_EVENT_STATUS
AmlQuiesceGpe(AML_GPE *Gpe)
{
    const AML_EVENT_HOST *Host = Gpe->Block->Events->Host;
    uintptr_t State = Host->Lock();
    int Success;

    ASSERT(!Gpe->Quiescing);
    Gpe->Quiescing = 1;
    Success = AmlApplyGpe(Gpe);
    if (!Success)
        Gpe->Quiescing = 0;
    Host->Unlock(State);
    if (!Success)
        return AmlEventHardware;
    AmlDrainEvents(Gpe->Block->Events);
    return AmlEventSuccess;
}

AML_EVENT_STATUS
AmlInstallEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, AML_EVENT_TRIGGER Trigger, int Raw, AML_GPE_HANDLER Handler, void *Context)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State;

    if (!Handler || Trigger > AmlEventEdge)
        return AmlEventInvalid;
    Host->Enter();
    Gpe = AmlFindGpe(Events, Device, Index);
    if (!Gpe)
        goto Done;
    Status = AmlEventExists;
    if (Gpe->Handler)
        goto Done;
    Status = AmlQuiesceGpe(Gpe);
    if (Status != AmlEventSuccess)
        goto Done;
    State = Host->Lock();
    ASSERT(!Gpe->Pending);
    if (Gpe->Automatic && Gpe->Users)
    {
        --Gpe->Users;
        Gpe->Withheld = 1;
    }
    Gpe->Handler = Handler;
    Gpe->Context = Context;
    Gpe->HandlerEdge = Trigger == AmlEventEdge;
    Gpe->Raw = !!Raw;
    Gpe->Quiescing = Gpe->Suspended = Gpe->Handling = Gpe->ClearLater = 0;
    (void)AmlApplyGpe(Gpe);
    Host->Unlock(State);
Done:
    Host->Leave();
    return Status;
}

AML_EVENT_STATUS
AmlRemoveEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, AML_GPE_HANDLER Handler)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State;

    Host->Enter();
    Gpe = AmlFindGpe(Events, Device, Index);
    if (!Gpe || !Gpe->Handler)
        goto Done;
    Status = AmlEventInvalid;
    if (Gpe->Handler != Handler || (Gpe->Withheld && Gpe->Users == AML_EVENT_USERS))
        goto Done;
    Status = AmlQuiesceGpe(Gpe);
    if (Status != AmlEventSuccess)
        goto Done;
    State = Host->Lock();
    if (Gpe->Withheld && Gpe->Users == AML_EVENT_USERS)
    {
        Gpe->Quiescing = 0;
        (void)AmlApplyGpe(Gpe);
        Host->Unlock(State);
        Status = AmlEventInvalid;
        goto Done;
    }
    Gpe->Users = (uint8_t)(Gpe->Users + Gpe->Withheld);
    Gpe->Withheld = 0;
    Gpe->Handler = NULL;
    Gpe->Context = NULL;
    Gpe->Raw = 0;
    Gpe->Quiescing = Gpe->Suspended = Gpe->Handling = Gpe->ClearLater = 0;
    (void)AmlApplyGpe(Gpe);
    Host->Unlock(State);
    AmlPollGpe(Gpe);
Done:
    Host->Leave();
    return Status;
}

AML_EVENT_STATUS
AmlQueryEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, unsigned *Information)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State = Host->Lock();
    int Enabled, Pending;

    Gpe = AmlFindGpe(Events, Device, Index);
    if (Gpe)
    {
        Status = AmlEventHardware;
        if (AmlReadGpeHardware(Gpe, &Enabled, &Pending))
        {
            *Information = (Gpe->Users ? AML_EVENT_ENABLED : 0) | (Gpe->WakeEnabled ? AML_EVENT_WAKE_ENABLED : 0) |
                           (Gpe->Masked ? AML_EVENT_MASKED : 0) | (AmlGpeHandled(Gpe) ? AML_EVENT_HAS_HANDLER : 0) |
                           (Enabled ? AML_EVENT_HARDWARE_ENABLED : 0) | (Pending ? AML_EVENT_HARDWARE_STATUS : 0);
            Status = AmlEventSuccess;
        }
    }
    Host->Unlock(State);
    return Status;
}

AML_EVENT_STATUS
AmlEnableEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State = Host->Lock();
    int First = 0;

    Gpe = AmlFindGpe(Events, Device, Index);
    if (!Gpe)
        goto Done;
    Status = AmlEventNoHandler;
    if (!AmlGpeHandled(Gpe))
        goto Done;
    Status = AmlEventInvalid;
    if (Gpe->Users == AML_EVENT_USERS)
        goto Done;
    Status = AmlEventSuccess;
    if (Gpe->Users++)
        goto Done;
    First = 1;
    Gpe->Suspended = 0;
    if (!Gpe->Pending)
        Gpe->Handling = Gpe->ClearLater = 0;
    if (!AmlClearGpeHardware(Gpe) || !AmlApplyGpe(Gpe))
    {
        First = 0;
        Gpe->Users = 0;
        Status = AmlEventHardware;
    }
Done:
    Host->Unlock(State);
    if (First)
        AmlPollGpe(Gpe);
    return Status;
}

AML_EVENT_STATUS
AmlDisableEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State = Host->Lock();

    Gpe = AmlFindGpe(Events, Device, Index);
    if (Gpe)
    {
        Status = AmlEventInvalid;
        if (Gpe->Users)
        {
            Status = AmlEventSuccess;
            if (!--Gpe->Users && !AmlApplyGpe(Gpe))
            {
                Gpe->Users = 1;
                Status = AmlEventHardware;
            }
        }
    }
    Host->Unlock(State);
    return Status;
}

AML_EVENT_STATUS
AmlClearEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index)
{
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State = Events->Host->Lock();

    Gpe = AmlFindGpe(Events, Device, Index);
    if (Gpe)
        Status = AmlClearGpeHardware(Gpe) ? AmlEventSuccess : AmlEventHardware;
    Events->Host->Unlock(State);
    return Status;
}

AML_EVENT_STATUS
AmlSuspendEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, int Suspend)
{
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State = Events->Host->Lock();

    Gpe = AmlFindGpe(Events, Device, Index);
    if (Gpe)
    {
        Gpe->Suspended = !!Suspend;
        if (!Suspend)
            Gpe->Handling = 0;
        Status = AmlApplyGpe(Gpe) ? AmlEventSuccess : AmlEventHardware;
    }
    Events->Host->Unlock(State);
    return Status;
}

AML_EVENT_STATUS
AmlFinishEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index)
{
    AML_GPE *Gpe;
    uintptr_t State = Events->Host->Lock();

    Gpe = AmlFindGpe(Events, Device, Index);
    if (Gpe && !Gpe->Pending)
        AmlFinishGpe(Gpe);
    Events->Host->Unlock(State);
    return Gpe ? AmlEventSuccess : AmlEventNotFound;
}

AML_EVENT_STATUS
AmlMaskEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, int Mask)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State;

    Host->Enter();
    Gpe = AmlFindGpe(Events, Device, Index);
    if (Gpe && Gpe->Masked == !!Mask)
        Status = AmlEventInvalid;
    else if (Gpe && Mask)
    {
        Status = AmlQuiesceGpe(Gpe);
        if (Status == AmlEventSuccess)
        {
            State = Host->Lock();
            Gpe->Masked = 1;
            Gpe->Quiescing = 0;
            Host->Unlock(State);
        }
    }
    else if (Gpe)
    {
        State = Host->Lock();
        Gpe->Masked = 0;
        Status = AmlEventSuccess;
        if (!AmlApplyGpe(Gpe))
        {
            Gpe->Masked = 1;
            Status = AmlEventHardware;
        }
        Host->Unlock(State);
    }
    Host->Leave();
    return Status;
}

AML_EVENT_STATUS
AmlSetupWakeEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, AML_NODE *Wake)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_WAKE *Entry = NULL, **Link;
    AML_GPE *Gpe;
    void *Work = NULL;
    uintptr_t State;

    if (Wake && Wake->Value.Kind != AmlDevice && Wake->Value.Kind != AmlThermal && Wake->Value.Kind != AmlProcessor)
        return AmlEventInvalid;
    Host->Enter();
    Gpe = AmlFindGpe(Events, Device, Index);
    if (!Gpe)
        goto Done;
    if (Wake && !Gpe->Method)
    {
        Status = AmlEventExists;
        for (Entry = Gpe->Devices; Entry && Entry->Device != Wake; Entry = Entry->Next)
            ;
        if (Entry)
        {
            Entry = NULL;
            goto Done;
        }
        Status = AmlEventNoMemory;
        if (!Gpe->Work && !(Work = Host->CreateWork()))
            goto Done;
        Entry = Host->Allocate(sizeof(*Entry));
        if (!Entry)
            goto Done;
        Entry->Next = NULL;
        Entry->Device = Wake;
    }
    Status = AmlQuiesceGpe(Gpe);
    if (Status != AmlEventSuccess)
        goto Done;
    State = Host->Lock();
    if (Gpe->Method && Gpe->Automatic)
    {
        if (!Gpe->Withheld && Gpe->Users)
            --Gpe->Users;
        Gpe->Automatic = Gpe->Withheld = 0;
    }
    Gpe->Wake = 1;
    if (Entry && !Gpe->Method)
    {
        if (!Gpe->Work)
        {
            Gpe->Work = Work;
            Work = NULL;
        }
        for (Link = &Gpe->Devices; *Link; Link = &(*Link)->Next)
            ;
        *Link = Entry;
        Entry = NULL;
    }
    Gpe->Quiescing = 0;
    (void)AmlApplyGpe(Gpe);
    Host->Unlock(State);
Done:
    Host->Leave();
    if (Entry)
        Host->Free(Entry);
    if (Work)
        Host->DeleteWork(Work);
    return Status;
}

/* The method of the event names the device, so it goes on running while the system works */
AML_EVENT_STATUS
AmlAllowWakeEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index)
{
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State = Events->Host->Lock();

    Gpe = AmlFindGpe(Events, Device, Index);
    if (Gpe)
    {
        Status = AmlEventNoHandler;
        if (AmlGpeHandled(Gpe))
        {
            Gpe->Wake = 1;
            Status = AmlEventSuccess;
        }
    }
    Events->Host->Unlock(State);
    return Status;
}

AML_EVENT_STATUS
AmlEnableWakeEvent(AML_EVENTS *Events, AML_NODE *Device, uint16_t Index, int Enable)
{
    AML_EVENT_STATUS Status = AmlEventNotFound;
    AML_GPE *Gpe;
    uintptr_t State = Events->Host->Lock();

    Gpe = AmlFindGpe(Events, Device, Index);
    if (Gpe)
    {
        Status = AmlEventInvalid;
        if (Gpe->Wake)
        {
            Gpe->WakeEnabled = !!Enable;
            Status = AmlEventSuccess;
        }
    }
    Events->Host->Unlock(State);
    return Status;
}

static AML_EVENT_STATUS
AmlWriteAllEvents(AML_EVENTS *Events, int Runtime, int Wake)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventSuccess;
    AML_GPE_BLOCK *Block;
    unsigned Register, Bit;
    uint32_t Value;
    uintptr_t State;

    Host->Enter();
    for (Block = Events->Blocks; Block; Block = Block->Next)
    {
        for (Register = 0; Register < Block->Registers; ++Register)
        {
            Value = 0;
            State = Host->Lock();
            for (Bit = 0; Bit < 8; ++Bit)
            {
                AML_GPE *Gpe = &Block->Items[Register * 8 + Bit];
                if ((Runtime && AmlGpeWanted(Gpe)) || (Wake && Gpe->WakeEnabled))
                    Value |= 1u << Bit;
            }
            if (!Host->Write(Block->Handle, Block->Registers + Register, 1, Value))
                Status = AmlEventHardware;
            Host->Unlock(State);
        }
    }
    Host->Leave();
    return Status;
}

AML_EVENT_STATUS
AmlDisableAllEvents(AML_EVENTS *Events)
{
    return AmlWriteAllEvents(Events, 0, 0);
}

AML_EVENT_STATUS
AmlEnableAllEvents(AML_EVENTS *Events, int Wake)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_GPE_BLOCK *Block;
    unsigned I;
    uintptr_t State;

    Host->Enter();
    State = Host->Lock();
    Events->Sleeping = !!Wake;
    for (Block = Events->Blocks; Wake && Block; Block = Block->Next)
        for (I = 0; I < Block->Registers * 8; ++I)
            if (Block->Items[I].WakeEnabled && Block->Items[I].Pending)
                Host->Wake();
    Host->Unlock(State);
    Host->Leave();
    return AmlWriteAllEvents(Events, !Wake, Wake);
}

AML_EVENT_STATUS
AmlResumeEvents(AML_EVENTS *Events)
{
    const AML_EVENT_HOST *Host = Events->Host;
    uint32_t Enable = 0;
    unsigned I;
    uintptr_t State;
    int Success;

    for (I = 0; I < AmlFixedCount; ++I)
        if (Events->Fixed[I].Enabled)
            Enable |= AmlFixedBits[I];
    State = Host->Lock();
    Success = AmlClearFixed(Events, AML_FIXED_WAKE | AmlFixedBits[AmlFixedPowerButton] | AmlFixedBits[AmlFixedSleepButton]) &&
              AmlEnableFixed(Events, Enable | (Events->GlobalLock ? AML_FIXED_GLOBAL_LOCK : 0), 1);
    Host->Unlock(State);
    return AmlEnableAllEvents(Events, 0) == AmlEventSuccess && Success ? AmlEventSuccess : AmlEventHardware;
}

AML_EVENT_STATUS
AmlInstallFixedEvent(AML_EVENTS *Events, unsigned Event, AML_FIXED_HANDLER Handler, void *Context)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventSuccess;
    uintptr_t State;

    if (Event >= AmlFixedCount || !Handler)
        return AmlEventInvalid;
    if (!Events->Status[0] && !Events->Status[1])
        return AmlEventNotFound;
    Host->Enter();
    State = Host->Lock();
    if (Events->Fixed[Event].Handler)
        Status = AmlEventExists;
    else
    {
        Events->Fixed[Event].Handler = Handler;
        Events->Fixed[Event].Context = Context;
        Events->Fixed[Event].Enabled = 1;
        if (!AmlClearFixed(Events, AmlFixedBits[Event]) || !AmlEnableFixed(Events, AmlFixedBits[Event], 1))
        {
            memset(&Events->Fixed[Event], 0, sizeof(Events->Fixed[Event]));
            Status = AmlEventHardware;
        }
    }
    Host->Unlock(State);
    Host->Leave();
    return Status;
}

AML_EVENT_STATUS
AmlRemoveFixedEvent(AML_EVENTS *Events, unsigned Event)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_EVENT_STATUS Status = AmlEventNoHandler;
    uintptr_t State;

    if (Event >= AmlFixedCount)
        return AmlEventInvalid;
    Host->Enter();
    if (Events->Fixed[Event].Handler)
    {
        State = Host->Lock();
        Status = AmlEnableFixed(Events, AmlFixedBits[Event], 0) ? AmlEventSuccess : AmlEventHardware;
        Host->Unlock(State);
        if (Status == AmlEventSuccess)
        {
            AmlDrainEvents(Events);
            State = Host->Lock();
            memset(&Events->Fixed[Event], 0, sizeof(Events->Fixed[Event]));
            (void)AmlEnableFixed(Events, AmlFixedBits[Event], 0);
            Host->Unlock(State);
        }
    }
    Host->Leave();
    return Status;
}

AML_EVENT_STATUS
AmlEnableFixedEvent(AML_EVENTS *Events, unsigned Event, int Enable)
{
    AML_EVENT_STATUS Status = AmlEventNoHandler;
    uintptr_t State;

    if (Event >= AmlFixedCount)
        return AmlEventInvalid;
    State = Events->Host->Lock();
    if (Events->Fixed[Event].Handler)
    {
        Status = AmlEnableFixed(Events, AmlFixedBits[Event], Enable) ? AmlEventSuccess : AmlEventHardware;
        if (Status == AmlEventSuccess)
            Events->Fixed[Event].Enabled = !!Enable;
    }
    Events->Host->Unlock(State);
    return Status;
}

AML_EVENT_STATUS
AmlClearFixedEvent(AML_EVENTS *Events, unsigned Event)
{
    uintptr_t State;
    int Success;

    if (Event >= AmlFixedCount)
        return AmlEventInvalid;
    State = Events->Host->Lock();
    Success = AmlClearFixed(Events, AmlFixedBits[Event]);
    Events->Host->Unlock(State);
    return Success ? AmlEventSuccess : AmlEventHardware;
}

AML_EVENT_STATUS
AmlQueryFixedEvent(AML_EVENTS *Events, unsigned Event, unsigned *Information)
{
    uint32_t Status, Enable;
    uintptr_t State;
    int Success, Handler;

    if (Event >= AmlFixedCount)
        return AmlEventInvalid;
    State = Events->Host->Lock();
    Success = AmlReadFixed(Events, 0, &Status) && AmlReadFixed(Events, 1, &Enable);
    Handler = Events->Fixed[Event].Handler != NULL;
    Events->Host->Unlock(State);
    if (!Success)
        return AmlEventHardware;
    *Information = (Handler ? AML_EVENT_HAS_HANDLER : 0) |
                   (Enable & AmlFixedBits[Event] ? AML_EVENT_ENABLED | AML_EVENT_HARDWARE_ENABLED : 0) |
                   (Status & AmlFixedBits[Event] ? AML_EVENT_HARDWARE_STATUS : 0);
    return AmlEventSuccess;
}

static AML_NOTIFY *
AmlNextNotify(AML_EVENTS *Events, AML_NOTIFY *Entry, const AML_NODE *Node)
{
    while (Entry && Entry->Node != Node && Entry->Node != Events->Root)
        Entry = Entry->Next;
    return Entry;
}

static void
AmlRunNotify(void *Opaque)
{
    AML_NOTIFICATION *Item = Opaque;
    AML_EVENTS *Events = Item->Events;
    const AML_EVENT_HOST *Host = Events->Host;
    AML_NOTIFY *Entry;
    uintptr_t State;

    State = Host->Lock();
    Entry = AmlNextNotify(Events, Events->Notify, Item->Node);
    Host->Unlock(State);
    while (Entry)
    {
        Entry->Handler(Entry->Context, Item->Node, Item->Value);
        State = Host->Lock();
        Entry = AmlNextNotify(Events, Entry->Next, Item->Node);
        Host->Unlock(State);
    }
    Host->DeleteWork(Item->Work);
    Host->Free(Item);
}

AML_EVENT_STATUS
AmlSendNotify(AML_EVENTS *Events, AML_NODE *Node, uint64_t Value)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_NOTIFICATION *Item;
    AML_NOTIFY *Entry;
    uintptr_t State;

    ASSERT(Node != NULL);
    State = Host->Lock();
    Entry = AmlNextNotify(Events, Events->Notify, Node);
    Host->Unlock(State);
    if (!Entry)
        return AmlEventSuccess;
    Item = Host->Allocate(sizeof(*Item));
    if (!Item)
        return AmlEventNoMemory;
    Item->Events = Events;
    Item->Node = Node;
    Item->Value = Value;
    Item->Work = Host->CreateWork();
    if (!Item->Work)
    {
        Host->Free(Item);
        return AmlEventNoMemory;
    }
    Host->Queue(Item->Work, 1, AmlRunNotify, Item);
    return AmlEventSuccess;
}

AML_EVENT_STATUS
AmlInstallNotify(AML_EVENTS *Events, AML_NODE *Node, AML_NOTIFY_HANDLER Handler, void *Context)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_NOTIFY *Entry, *Other;
    uintptr_t State;

    if (!Node || !Handler || (Node != Events->Root && Node->Value.Kind != AmlDevice &&
        Node->Value.Kind != AmlThermal && Node->Value.Kind != AmlProcessor))
        return AmlEventInvalid;
    Entry = Host->Allocate(sizeof(*Entry));
    if (!Entry)
        return AmlEventNoMemory;
    Entry->Node = Node;
    Entry->Handler = Handler;
    Entry->Context = Context;
    State = Host->Lock();
    for (Other = Events->Notify; Other; Other = Other->Next)
        if (Other->Node == Node && Other->Handler == Handler)
            break;
    if (!Other)
    {
        Entry->Next = Events->Notify;
        Events->Notify = Entry;
    }
    Host->Unlock(State);
    if (!Other)
        return AmlEventSuccess;
    Host->Free(Entry);
    return AmlEventExists;
}

AML_EVENT_STATUS
AmlRemoveNotify(AML_EVENTS *Events, AML_NODE *Node, AML_NOTIFY_HANDLER Handler)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_NOTIFY *Entry, **Link;
    uintptr_t State = Host->Lock();

    for (Link = &Events->Notify; (Entry = *Link) != NULL; Link = &Entry->Next)
        if (Entry->Node == Node && Entry->Handler == Handler)
            break;
    if (Entry)
        *Link = Entry->Next;
    Host->Unlock(State);
    if (!Entry)
        return AmlEventNotFound;
    Host->Enter();
    AmlDrainEvents(Events);
    Host->Leave();
    Host->Free(Entry);
    return AmlEventSuccess;
}

static int
AmlTakeFirmwareLock(AML_EVENTS *Events)
{
    uint32_t Old, New;

    if (!Events->GlobalLock)
        return 1;
    do
    {
        Old = *Events->GlobalLock;
        New = (Old & ~(AML_LOCK_PENDING | AML_LOCK_OWNED)) | AML_LOCK_OWNED | (Old & AML_LOCK_OWNED ? AML_LOCK_PENDING : 0);
    } while (Events->Host->Exchange(Events->GlobalLock, New, Old) != Old);
    return !(Old & AML_LOCK_OWNED);
}

static void
AmlDropFirmwareLock(AML_EVENTS *Events)
{
    uint32_t Old, Value;
    unsigned I;

    if (!Events->GlobalLock)
        return;
    do
    {
        Old = *Events->GlobalLock;
    } while (Events->Host->Exchange(Events->GlobalLock, Old & ~(AML_LOCK_PENDING | AML_LOCK_OWNED), Old) != Old);
    ASSERT(Old & AML_LOCK_OWNED);
    if (!(Old & AML_LOCK_PENDING))
        return;
    for (I = 0; I < 2; ++I)
        if (Events->Control[I] && Events->Host->Read(Events->Control[I], 0, 2, &Value))
            (void)Events->Host->Write(Events->Control[I], 0, 2, (Value | AML_CONTROL_RELEASE) & 0xffff);
}

AML_EVENT_STATUS
AmlAcquireGlobalLock(AML_EVENTS *Events, unsigned Timeout, uint32_t *Sequence)
{
    const AML_EVENT_HOST *Host = Events->Host;
    uintptr_t State;
    int Taken;

    for (;;)
    {
        State = Host->Lock();
        Taken = !Events->LockHeld && AmlTakeFirmwareLock(Events);
        if (Taken)
        {
            Events->LockHeld = 1;
            *Sequence = ++Events->LockSequence;
        }
        Host->Unlock(State);
        if (Taken)
            return AmlEventSuccess;
        if (!Host->WaitGlobalLock(Timeout))
            return AmlEventTimeout;
    }
}

AML_EVENT_STATUS
AmlReleaseGlobalLock(AML_EVENTS *Events, uint32_t Sequence)
{
    const AML_EVENT_HOST *Host = Events->Host;
    uintptr_t State = Host->Lock();
    int Valid = Events->LockHeld && Events->LockSequence == Sequence;

    if (Valid)
    {
        AmlDropFirmwareLock(Events);
        Events->LockHeld = 0;
    }
    Host->Unlock(State);
    if (!Valid)
        return AmlEventInvalid;
    Host->SignalGlobalLock();
    return AmlEventSuccess;
}

static int
AmlMapRegister(AML_EVENTS *Events, const AML_EVENT_REGISTER *Register, void **Handle, unsigned *Length)
{
    if (!Register->Address || !Register->Length)
        return 1;
    *Length = Register->Length;
    return Events->Host->Map(Register->Space, Register->Address, Register->Length, Handle);
}

static int
AmlSilenceBlock(AML_EVENTS *Events, const AML_EVENT_REGISTER *Block)
{
    void *Handle;
    unsigned I;
    int Success = 1;

    if (!Block->Address || Block->Length < 2)
        return 1;
    if (!Events->Host->Map(Block->Space, Block->Address, Block->Length, &Handle))
        return 0;
    for (I = Block->Length / 2; Success && I < Block->Length; ++I)
        Success = Events->Host->Write(Handle, I, 1, 0);
    Events->Host->Unmap(Handle, Block->Length);
    return Success;
}

AML_EVENT_STATUS
AmlStartEvents(const AML_EVENT_HOST *Host, const AML_EVENT_HARDWARE *Hardware, AML_NODE *Root, AML_EVENTS **Result)
{
    AML_EVENTS *Events = Host->Allocate(sizeof(*Events));
    AML_EVENT_STATUS Status = AmlEventHardware;
    unsigned I, Base;

    if (!Events)
        return AmlEventNoMemory;
    memset(Events, 0, sizeof(*Events));
    Events->Host = Host;
    Events->Root = Root;
    Events->Gpe = AmlChild(Root, "_GPE");
    Events->GlobalLock = Hardware->GlobalLock;
    for (I = 0; I < 2; ++I)
        if (!AmlMapRegister(Events, &Hardware->Status[I], &Events->Status[I], &Events->StatusLength[I]) ||
            !AmlMapRegister(Events, &Hardware->Control[I], &Events->Control[I], &Events->ControlLength[I]))
            goto Fail;
    if (!AmlEnableFixed(Events, AML_FIXED_ALL, 0) || !AmlClearFixed(Events, AML_FIXED_GLOBAL_LOCK) ||
        !AmlEnableFixed(Events, Events->GlobalLock ? AML_FIXED_GLOBAL_LOCK : 0, 1))
        goto Fail;
    for (I = 0; I < 2; ++I)
        if (!AmlSilenceBlock(Events, &Hardware->Gpe[I]))
            goto Fail;
    Status = AmlEventNoMemory;
    if (!AmlOpenLine(Events, Hardware->Vector))
        goto Fail;
    for (I = 0; I < 2; ++I)
    {
        if (!Hardware->Gpe[I].Address || Hardware->Gpe[I].Length < 2 || !Events->Gpe)
            continue;
        Base = I ? Hardware->Gpe1Base : 0;
        Status = AmlCreateBlock(Events, Events->Gpe, Hardware->Gpe[I].Space, Hardware->Gpe[I].Address,
                                Hardware->Gpe[I].Length / 2, Base, Hardware->Vector);
        if (Status != AmlEventSuccess)
            goto Fail;
    }
    *Result = Events;
    return AmlEventSuccess;
Fail:
    AmlStopEvents(Events);
    return Status;
}

void
AmlStopEvents(AML_EVENTS *Events)
{
    const AML_EVENT_HOST *Host = Events->Host;
    AML_NOTIFY *Entry;
    AML_LINE *Line;
    AML_GPE_BLOCK *Block;
    unsigned I;

    (void)AmlEnableFixed(Events, AML_FIXED_ALL, 0);
    for (Block = Events->Blocks; Block; Block = Block->Next)
        AmlStopBlock(Block);
    Host->Drain();
    while (Events->Blocks)
        AmlDeleteBlock(Events->Blocks);
    while ((Line = Events->Lines) != NULL)
    {
        ASSERT(!Line->Blocks);
        Events->Lines = Line->Next;
        Host->Disconnect(Line->Handle);
        Host->Drain();
        Host->Free(Line);
    }
    while ((Entry = Events->Notify) != NULL)
    {
        Events->Notify = Entry->Next;
        Host->Free(Entry);
    }
    for (I = 0; I < 2; ++I)
    {
        if (Events->Status[I])
            Host->Unmap(Events->Status[I], Events->StatusLength[I]);
        if (Events->Control[I])
            Host->Unmap(Events->Control[I], Events->ControlLength[I]);
    }
    Host->Free(Events);
}
