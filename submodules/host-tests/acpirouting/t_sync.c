/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the NTOS AML wait queue and temporary method allocations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <hostcheck.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef uint32_t ULONG;
typedef uint8_t *PUCHAR;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef int32_t NTSTATUS, LONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef int KIRQL, BOOLEAN;
#include <psdk/ntstatus.h>
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { int Set; } KEVENT;
typedef struct _ENTRY { struct _ENTRY *Next; } SINGLE_LIST_ENTRY, *PSINGLE_LIST_ENTRY;
typedef struct _LINK { struct _LINK *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct _BUS_DEVICE { struct _BUS_DEVICE *Parent; int Fdo, AmlStopping, SerialReady, SerialThread, GpioAccess; } BUS_DEVICE, *PBUS_DEVICE;
typedef struct { PBUS_DEVICE DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _IRP *PIRP;
typedef void (*PDRIVER_CANCEL)(PDEVICE_OBJECT, PIRP);
typedef struct _IRP
{
    struct { PDEVICE_OBJECT DeviceObject; } Stack;
    struct { struct { void *DriverContext[4]; } Overlay; } Tail;
    KIRQL CancelIrql;
    int Cancel;
    PDRIVER_CANCEL CancelRoutine;
} IRP;

enum { FALSE, TRUE, DISPATCH_LEVEL, PASSIVE_LEVEL = 0, Executive, KernelMode };
unsigned int HostChecks, HostCheckFailures;
static struct { int OwnerThread; } LbpAmlMutex;
static int Spin, Recursive, Blocks;
static BUS_DEVICE Parent, Device = {.Parent = &Parent}, Other;
static IRP Irp;
static AML_CONTEXT Context, Peer;
static AML_NODE *Event, *Mutex, *Serialized;

#define NTAPI
#define NT_SUCCESS(x) ((NTSTATUS)(x) >= 0)
#define ASSERT HOST_CHECK
#define C_ASSERT(x) _Static_assert(x, #x)
#define PAGE_SIZE 4096
#define MAXIMUM_EXPANSION_SIZE (3 * PAGE_SIZE)
#define IoGetRemainingStackSize() Remaining
#define MAXUSHORT UINT16_MAX
#define MAXULONG UINT32_MAX
#define LbpAmlOwned() (LbpAmlMutex.OwnerThread != 0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define FIELD_OFFSET(t,m) offsetof(t,m)
#define CONTAINING_RECORD(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define max(a,b) ((a) > (b) ? (a) : (b))
#define ExAllocatePoolWithTag(pool,bytes,tag) (++Blocks, malloc(bytes))
#define ExFreePoolWithTag(ptr,tag) (--Blocks, free(ptr))
#define ReadAcquire(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define InterlockedCompareExchange(p,v,c) __sync_val_compare_and_swap(p,c,v)
#define KeGetCurrentIrql() (Spin ? DISPATCH_LEVEL : PASSIVE_LEVEL)
#define KeGetCurrentThread() 1
#define KeReadStateMutant(p) (-Recursive)
#define LbpUpdateSerial(d,a) HOST_CHECK(0)
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define KeInitializeEvent(e,t,s) ((e)->Set = (s))
#define KeSetEvent(e,i,w) do { HOST_CHECK(!(e)->Set); (e)->Set = 1; } while (0)
#define LbpAcquireAml() do { HOST_CHECK(!Spin); if (LbpAmlMutex.OwnerThread) ++Recursive; LbpAmlMutex.OwnerThread = 1; } while (0)
#define LbpReleaseAml() do { HOST_CHECK(!Spin && LbpAmlMutex.OwnerThread); if (Recursive) --Recursive; else LbpAmlMutex.OwnerThread = 0; } while (0)
#define IoAcquireCancelSpinLock(i) do { HOST_CHECK(!Spin); *(i) = 0; Spin = 1; } while (0)
#define IoReleaseCancelSpinLock(i) do { HOST_CHECK(Spin && !(i)); Spin = 0; } while (0)

static NTSTATUS KeWaitForSingleObject(KEVENT *, int, int, int, LARGE_INTEGER *);

static void
PushEntryList(PSINGLE_LIST_ENTRY Head, PSINGLE_LIST_ENTRY Entry)
{
    Entry->Next = Head->Next;
    Head->Next = Entry;
}

static PSINGLE_LIST_ENTRY
PopEntryList(PSINGLE_LIST_ENTRY Head)
{
    PSINGLE_LIST_ENTRY Entry = Head->Next;
    if (Entry)
        Head->Next = Entry->Next;
    return Entry;
}

static void
InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    HOST_CHECK(LbpAmlMutex.OwnerThread);
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}

static void
RemoveEntryList(PLIST_ENTRY Entry)
{
    HOST_CHECK(LbpAmlMutex.OwnerThread);
    HOST_CHECK(Entry->Flink->Blink == Entry && Entry->Blink->Flink == Entry);
    Entry->Flink->Blink = Entry->Blink;
    Entry->Blink->Flink = Entry->Flink;
}

static PDRIVER_CANCEL
IoSetCancelRoutine(PIRP Request, PDRIVER_CANCEL Routine)
{
    PDRIVER_CANCEL Old = Request->CancelRoutine;
    HOST_CHECK(Spin);
    Request->CancelRoutine = Routine;
    return Old;
}

#include "aml_heap.h"
static BUS_HEAP LbpNamespaceHeap;
static unsigned Remaining = 2 * PAGE_SIZE, Expansions;
static int ExpansionFailure;

static NTSTATUS
KeExpandKernelStackAndCalloutEx(void (*Routine)(void *), void *Parameter, size_t Size, int Wait, void *Reserved)
{
    unsigned Saved = Remaining;
    ++Expansions;
    HOST_CHECK(LbpAmlMutex.OwnerThread && !Spin);
    HOST_CHECK(Size == 2 * PAGE_SIZE && Wait && !Reserved);
    if (ExpansionFailure)
        return STATUS_INSUFFICIENT_RESOURCES;
    Remaining = Size;
    Routine(Parameter);
    Remaining = Saved;
    return STATUS_SUCCESS;
}

#include "aml_sync.h"

static enum
{
    Post, Cancel, Expire, PostThenCancel, CancelThenPost, PostThenExpire, Remove, RemoveParent, Contend, Disconnect
} Action;
static unsigned ExpectedTimeout, Waits;

static void
CancelWait(void)
{
    PDRIVER_CANCEL Routine;
    IoAcquireCancelSpinLock(&Irp.CancelIrql);
    Irp.Cancel = 1;
    Routine = IoSetCancelRoutine(&Irp, NULL);
    HOST_CHECK(Routine == LbpCancelWait);
    Routine(Irp.Stack.DeviceObject, &Irp);
    HOST_CHECK(!Spin);
}

static NTSTATUS
KeWaitForSingleObject(KEVENT *Signal, int Reason, int Mode, int Alertable, LARGE_INTEGER *Timeout)
{
    AML_VALUE Result = {0};
    BUS_WAIT *Wait = CONTAINING_RECORD(Signal, BUS_WAIT, Event);

    ++Waits;
    HOST_CHECK(!LbpAmlMutex.OwnerThread && !Recursive && !Spin);
    HOST_CHECK(Reason == Executive && Mode == KernelMode && !Alertable);
    HOST_CHECK(ExpectedTimeout == MAXUSHORT && Wait->Object ? !Timeout : Timeout && Timeout->QuadPart == -(LONGLONG)ExpectedTimeout * 10000);
    HOST_CHECK(&Wait->Event == Signal && !Signal->Set);
    if (Wait->Context == &Peer)
    {
        HOST_CHECK(Action == Contend && !Timeout && !Wait->Device);
        HOST_CHECK(Wait->Object == Serialized && Serialized->Pins && Serialized->Owner == &Context);
        HOST_CHECK(LbpSerialCalls == 2 && Wait->Link.Blink != &LbpWaiters);
        return STATUS_CANCELLED;
    }
    HOST_CHECK(Wait->Object == Event || (!Wait->Object && (Action == Expire || Action == Cancel)));
    HOST_CHECK(Wait->Context == &Context && Wait->Device == (Context.Invocation || Context.EventDevice ? &Device : NULL));
    HOST_CHECK(Context.Invocation ? Irp.Tail.Overlay.DriverContext[0] == Wait : !Irp.CancelRoutine);
    LbpStopAml(&Other, TRUE);
    HOST_CHECK(!Signal->Set);
    if (Action == Expire)
        return STATUS_TIMEOUT;
    if (Action == Disconnect)
    {
        LbpAcquireAml();
        LbpStopGpioWaits(&Other);
        HOST_CHECK(!Signal->Set);
        LbpStopGpioWaits(&Device);
        LbpReleaseAml();
        HOST_CHECK(Signal->Set);
        return STATUS_SUCCESS;
    }
    if (Action == Remove || Action == RemoveParent)
        LbpStopAml(Action == Remove ? &Device : &Parent, TRUE);
    else if (Action == Cancel || Action == CancelThenPost)
        CancelWait();
    if (Action != Cancel && Action != Remove && Action != RemoveParent)
    {
        LbpAcquireAml();
        if (Action == Contend)
        {
            AML_VALUE Original = Event->Value;
            HOST_CHECK(Mutex->Owner == &Context && Serialized->Owner == &Context);
            HOST_CHECK(!AmlChild(Peer.Root, "HIDD"));
            HOST_CHECK(AmlEvaluate(&Peer, AmlChild(Peer.Root, "PEEK"), NULL, 0, &Result));
            HOST_CHECK(Result.Kind == AmlInteger && !Result.Number);
            HOST_CHECK(AmlEvaluate(&Peer, AmlChild(Peer.Root, "TRY0"), NULL, 0, &Result));
            HOST_CHECK(Result.Kind == AmlInteger && Result.Number == UINT64_MAX);
            HOST_CHECK(!AmlEvaluate(&Peer, Serialized, NULL, 0, &Result) && Peer.Error == AmlCancelled);
            HOST_CHECK(Mutex->Owner == &Context && Serialized->Owner == &Context);
            HOST_CHECK(!AmlEvaluate(&Peer, AmlChild(Peer.Root, "ALIA"), NULL, 0, &Result) && Peer.Error == AmlBusy);
            HOST_CHECK(!AmlEvaluate(&Peer, AmlChild(Peer.Root, "PUT0"), NULL, 0, &Result) && Peer.Error == AmlBusy);
            HOST_CHECK(Event->Pins == 1);
            HOST_CHECK(AmlEvaluate(&Peer, AmlChild(Peer.Root, "PUT1"), NULL, 0, &Result));
            HOST_CHECK(Event->Value.Kind == AmlInteger && Event->Pins == 1);
            Event->Value = Original;
        }
        HOST_CHECK(AmlEvaluate(&Peer, AmlChild(Peer.Root, "POST"), NULL, 0, &Result));
        LbpReleaseAml();
    }
    if (Action == PostThenCancel)
        CancelWait();
    HOST_CHECK(Signal->Set);
    return Action == PostThenExpire ? STATUS_TIMEOUT : STATUS_SUCCESS;
}

static int
OperandStack(void)
{
    if (Context.Depth == 1)
        Remaining = PAGE_SIZE;
    else if (Context.Depth > 1 && Remaining == PAGE_SIZE)
        Remaining--;
    return LbpStackAvailable();
}

static void
TestWaits(void)
{
    static const uint8_t Table[] = {
        0x5b,2,'E','V','T','0', 0x5b,1,'M','T','X','0',0,
        8,'A','L','I','A',0,
        20,12,'P','U','T','0',0,0x70,0,'A','L','I','A',
        20,12,'P','U','T','1',0,0x9d,1,'E','V','T','0',
        20,12,'P','O','S','T',0,0x5b,0x24,'E','V','T','0',
        20,14,'W','A','I','T',1,0xa4,0x5b,0x25,'E','V','T','0',0x68,
        20,15,'T','R','Y','0',0,0xa4,0x5b,0x23,'M','T','X','0',0,0,
        20,11,'D','L','A','Y',1,0x5b,0x22,0x68,0xa4,1,
        20,10,'N','E','S','T',0,0xa4,0x92,0x92,1,
        20,15,'P','E','E','K',0,0xa4,0x5b,0x12,0x5c,'H','I','D','D',0,
        20,46,'H','O','L','D',8,0x70,1,0x60,0x9d,0x71,0x60,'A','L','I','A',
        8,'^','H','I','D','D',0,0x5b,0x23,'M','T','X','0',0,0,0x5b,0x25,'E','V','T','0',0x0b,255,255,
        0xa4,0x92,'P','E','E','K'
    };
    BUS_HEAP Heap = {0}, PeerHeap = {0};
    AML_TABLES Tables = {.Allocate = malloc, .Free = free};
    DEVICE_OBJECT Target = {&Device};
    AML_VALUE Arg = {AmlInteger, 0, {32}}, Result = {0};
    AML_NODE *Method;
    unsigned Before;

    Context.Heap = &LbpNamespaceHeap;
    Context.Allocate = LbpAllocate;
    Context.Rewind = LbpRewind;
    Context.Tables = &Tables;
    Context.Temporary = LbpTemporary;
    Context.StackAvailable = LbpStackAvailable;
    Context.RunBlock = LbpRunBlock;
    Context.Wait = LbpWaitAml;
    Context.Wake = LbpWakeAml;
    Context.Invocation = &Irp;
    Irp.Stack.DeviceObject = &Target;
    Irp.Tail.Overlay.DriverContext[0] = &Other;
    LbpAcquireAml();
    HOST_CHECK(AmlLoad(&Context, Table, sizeof(Table)));
    Context.Heap = &Heap;
    Peer = Context;
    Peer.Heap = &PeerHeap;
    Peer.Invocation = NULL;
    Method = AmlChild(Context.Root, "WAIT");
    Event = AmlChild(Context.Root, "EVT0");
    Mutex = AmlChild(Context.Root, "MTX0");
    Serialized = AmlChild(Context.Root, "HOLD");
    HOST_CHECK(Method && Event && Mutex && Serialized);
    Remaining = PAGE_SIZE - 1;
    HOST_CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Result));
    HOST_CHECK(!Expansions && !Waits && !Context.Depth);
    Remaining = PAGE_SIZE;
    ExpansionFailure = 1;
    HOST_CHECK(!AmlEvaluate(&Context, Serialized, NULL, 0, &Result));
    HOST_CHECK(Expansions == 1 && !Waits && !Context.Depth && !Serialized->Owner);
    ExpansionFailure = 0;
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "TRY0"), NULL, 0, &Result));
    HOST_CHECK(Expansions == 2 && !Waits && !Context.Depth && !Mutex->Owner);
    Remaining = 2 * PAGE_SIZE;
    for (Action = Post; Action <= Contend; ++Action)
    {
        int Success;
        Before = Waits;
        ExpectedTimeout = Action == Contend ? MAXUSHORT : (unsigned)Arg.Number;
        if (Action == Contend)
            Success = AmlEvaluate(&Context, Serialized, NULL, 0, &Result);
        else
            Success = AmlEvaluate(&Context, Method, &Arg, 1, &Result);
        HOST_CHECK(Waits == Before + 1 + (Action == Contend));
        HOST_CHECK(LbpAmlMutex.OwnerThread && !Spin && !Irp.CancelRoutine);
        HOST_CHECK(Irp.Tail.Overlay.DriverContext[0] == &Other);
        HOST_CHECK(LbpWaiters.Flink == &LbpWaiters && LbpWaiters.Blink == &LbpWaiters);
        HOST_CHECK(!Context.Depth && !Context.Locks && !Mutex->Owner && !Serialized->Owner);
        HOST_CHECK(!Event->Pins && !Mutex->Pins && !Serialized->Pins);
        if (Action == Cancel || Action == CancelThenPost)
            HOST_CHECK(!Success && Context.Error == AmlCancelled);
        else if (Action == Remove || Action == RemoveParent)
            HOST_CHECK(!Success && Context.Error == AmlRemoving);
        else
            HOST_CHECK(Success && Result.Kind == AmlInteger && Result.Number == (Action == Expire ? UINT64_MAX : 0));
        HOST_CHECK(Event->Value.Number == (Action == CancelThenPost));
        if (Action == CancelThenPost)
        {
            Irp.Cancel = 0;
            HOST_CHECK(AmlEvaluate(&Context, Method, &Arg, 1, &Result));
            HOST_CHECK(Waits == Before + 1 && !Event->Value.Number);
        }
        Irp.Cancel = 0;
        Device.AmlStopping = Parent.AmlStopping = 0;
    }
    HOST_CHECK(AmlEvaluate(&Peer, AmlChild(Peer.Root, "ALIA"), NULL, 0, &Result));
    HOST_CHECK(Result.Kind == AmlInteger && Result.Number == 1);
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "PEEK"), NULL, 0, &Result));
    HOST_CHECK(Result.Kind == AmlInteger && !Result.Number);
    HOST_CHECK(Expansions == 2);
    Before = Waits;
    Irp.Cancel = 1;
    HOST_CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Result) && Context.Error == AmlCancelled);
    Irp.Cancel = 0;
    Device.AmlStopping = 1;
    HOST_CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Result) && Context.Error == AmlRemoving);
    Device.AmlStopping = 0;
    HOST_CHECK(Waits == Before && !Spin && !Irp.CancelRoutine && Irp.Tail.Overlay.DriverContext[0] == &Other);
    Recursive = 1;
    Action = Post;
    ExpectedTimeout = (unsigned)Arg.Number;
    HOST_CHECK(AmlEvaluate(&Context, Method, &Arg, 1, &Result) && Result.Number == 0);
    HOST_CHECK(Recursive == 1 && LbpAmlMutex.OwnerThread && Waits == Before + 1);
    Recursive = 0;
    Before = Waits;
    Action = Expire;
    ExpectedTimeout = MAXUSHORT;
    Arg.Number = MAXUSHORT;
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "DLAY"), &Arg, 1, &Result));
    HOST_CHECK(Waits == Before + 1 && Result.Kind == AmlInteger && Result.Number == 1);
    Action = Cancel;
    HOST_CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "DLAY"), &Arg, 1, &Result) && Context.Error == AmlCancelled);
    HOST_CHECK(Waits == Before + 2 && !Irp.CancelRoutine && LbpWaiters.Flink == &LbpWaiters);
    Irp.Cancel = 0;
    Before = Waits;
    Arg.Number = 32;
    Context.Invocation = NULL;
    ExpectedTimeout = (unsigned)Arg.Number;
    Action = Expire;
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "DLAY"), &Arg, 1, &Result) && Result.Number == 1);
    Action = Post;
    HOST_CHECK(AmlEvaluate(&Context, Method, &Arg, 1, &Result) && !Result.Number);
    HOST_CHECK(Waits == Before + 2 && !Event->Value.Number && LbpWaiters.Flink == &LbpWaiters);
    Before = Waits;
    Context.EventDevice = &Device;
    Device.GpioAccess = 1;
    Action = Post;
    ExpectedTimeout = (unsigned)Arg.Number;
    HOST_CHECK(AmlEvaluate(&Context, Method, &Arg, 1, &Result));
    HOST_CHECK(Waits == Before + 1 && !Event->Value.Number);
    Action = RemoveParent;
    HOST_CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Result) && Context.Error == AmlRemoving);
    Parent.AmlStopping = 0;
    Action = Disconnect;
    HOST_CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Result) && Context.Error == AmlRemoving);
    Device.GpioAccess = 0;
    HOST_CHECK(!AmlEvaluate(&Context, Method, &Arg, 1, &Result) && Context.Error == AmlRemoving);
    HOST_CHECK(Waits == Before + 3 && !Spin && !Irp.CancelRoutine && Irp.Tail.Overlay.DriverContext[0] == &Other);
    Context.StackAvailable = OperandStack;
    Before = Expansions;
    Remaining = 2 * PAGE_SIZE;
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "NEST"), NULL, 0, &Result));
    HOST_CHECK(Result.Kind == AmlInteger && Result.Number == UINT64_MAX);
    HOST_CHECK(Expansions == Before + 1 && !Context.Depth && !Context.Frame);
    Remaining = 2 * PAGE_SIZE;
    ExpansionFailure = 1;
    HOST_CHECK(!AmlEvaluate(&Context, AmlChild(Context.Root, "NEST"), NULL, 0, &Result));
    HOST_CHECK(Expansions == Before + 2 && !Context.Depth && !Context.Frame);
    LbpReleaseAml();
    AmlFreeValues(&Tables);
    HOST_CHECK(!Tables.Bytes);
    LbpFreeHeap(&LbpNamespaceHeap);
    LbpFreeHeap(&Heap);
    LbpFreeHeap(&PeerHeap);
    HOST_CHECK(!Blocks);
}

static void
TestHeap(void)
{
    BUS_HEAP Heap = {0};
    uint8_t *First = LbpAllocate(&Heap, 13);
    void *Mark = LbpAllocate(&Heap, 256);

    HOST_CHECK(First && Mark == First + 16);
    memset(First, 0x55, 13);
    HOST_CHECK(LbpAllocate(&Heap, 8000) != NULL && LbpAllocate(&Heap, 512) != NULL);
    HOST_CHECK(Blocks == 3 && Heap.Bytes == 2 * 4096 + 8000);
    LbpRewind(&Heap, Mark);
    HOST_CHECK(Blocks == 1 && Heap.Bytes == 4096);
    HOST_CHECK(First[0] == 0x55 && First[12] == 0x55 && LbpAllocate(&Heap, 256) == Mark);
    HOST_CHECK(!LbpAllocate(&Heap, 16u * 1024 * 1024));
    LbpFreeHeap(&Heap);
    HOST_CHECK(!Heap.Blocks.Next && !Heap.Bytes && !Blocks);
}

int main(void)
{
    TestHeap();
    TestWaits();
    return HOST_CHECK_DONE();
}
