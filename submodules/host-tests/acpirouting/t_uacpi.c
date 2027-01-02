/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run the external uACPI C test runner on the NTOS AML interpreter and ACPI event code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.c"
#include "event.c"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <uacpi/acpi.h>
#include <uacpi/context.h>
#include <uacpi/event.h>
#include <uacpi/kernel_api.h>
#include <uacpi/namespace.h>
#include <uacpi/notify.h>
#include <uacpi/opregion.h>
#include <uacpi/osi.h>
#include <uacpi/resources.h>
#include <uacpi/sleep.h>
#include <uacpi/tables.h>
#include <uacpi/uacpi.h>
#include <uacpi/utilities.h>

#define HEAP_SIZE ((size_t)16 * 1024 * 1024)
#define NODE(x) ((AML_NODE *)(x))
#define USER(x) ((uacpi_namespace_node *)(x))

struct uacpi_object
{
    unsigned References;
    uacpi_object_type Type;
    uint64_t Number;
    uint8_t *Bytes;
    size_t Size;
    uacpi_object **Items;
};

typedef struct
{
    uint8_t *Data;
    size_t Used;
} HEAP;

typedef struct _CALL
{
    AML_CONTEXT Context;
    HEAP Heap;
    int NoHandler;
} CALL;

typedef struct
{
    unsigned Depth;
    CALL *Call;
} HOLD;

typedef struct _WAITER
{
    struct _WAITER *Next;
    AML_CONTEXT *Context;
    AML_NODE *Object;
    pthread_cond_t Condition;
    int Granted;
} WAITER;

typedef struct _HANDLER
{
    struct _HANDLER *Next, *Free;
    AML_NODE *Node;
    unsigned Space;
    uacpi_region_handler Routine;
    void *Context;
    int Removed;
} HANDLER;

typedef struct _REGION
{
    struct _REGION *Next;
    AML_NODE *Node;
    HANDLER *Handler;
    uint64_t Id;
    int Attached;
    void *Context, *Memory;
    uint32_t Size;
} REGION;

typedef struct
{
    uacpi_notify_handler Routine;
    void *Context;
} NOTIFY;

typedef struct
{
    struct acpi_sdt_hdr *Header;
    unsigned References;
} TABLE;

static pthread_mutex_t Guard = PTHREAD_MUTEX_INITIALIZER, Configuration;
static pthread_cond_t LockFree = PTHREAD_COND_INITIALIZER;
static pthread_t LockOwner;
static unsigned LockDepth;
static CALL *Current;
static WAITER *Waiters;
static unsigned Calls;
static HEAP Permanent;
static AML_NODE *Root;
static AML_EVENTS *Events;
static uacpi_handle Spinlock, GlobalSignal;
static HANDLER *Handlers, *AllHandlers;
static REGION *Regions;
static uint64_t RegionId;
static uint32_t GlobalSequence;
static TABLE Tables[32];
static unsigned TableCount;
static int StrictChecksums, Finalized;
static struct acpi_fadt *Fadt;

static void
Lock(void)
{
    pthread_mutex_lock(&Guard);
    while (LockDepth && !pthread_equal(LockOwner, pthread_self()))
        pthread_cond_wait(&LockFree, &Guard);
    LockOwner = pthread_self();
    ++LockDepth;
    pthread_mutex_unlock(&Guard);
}

static void
Unlock(void)
{
    pthread_mutex_lock(&Guard);
    ASSERT(LockDepth && pthread_equal(LockOwner, pthread_self()));
    if (!--LockDepth)
        pthread_cond_signal(&LockFree);
    pthread_mutex_unlock(&Guard);
}

static HOLD
Suspend(void)
{
    HOLD Hold;

    pthread_mutex_lock(&Guard);
    ASSERT(LockDepth && pthread_equal(LockOwner, pthread_self()));
    Hold.Depth = LockDepth;
    Hold.Call = Current;
    LockDepth = 0;
    pthread_cond_signal(&LockFree);
    pthread_mutex_unlock(&Guard);
    return Hold;
}

static void
Resume(HOLD Hold)
{
    Lock();
    LockDepth = Hold.Depth;
    Current = Hold.Call;
}

static void *
HeapAllocate(void *Opaque, size_t Size)
{
    HEAP *Heap = Opaque;
    void *Data;

    Size = (Size + 15) & ~(size_t)15;
    if (Size > HEAP_SIZE - Heap->Used)
        return NULL;
    Data = Heap->Data + Heap->Used;
    Heap->Used += Size;
    return Data;
}

static void
HeapRewind(void *Opaque, void *Mark)
{
    HEAP *Heap = Opaque;

    ASSERT((uint8_t *)Mark >= Heap->Data && (uint8_t *)Mark < Heap->Data + Heap->Used);
    Heap->Used = (size_t)((uint8_t *)Mark - Heap->Data);
}

static int
HeapTemporary(void *Opaque, const void *Address)
{
    HEAP *Heap = Opaque;
    return (uintptr_t)Address - (uintptr_t)Heap->Data < Heap->Used;
}

static AML_WAIT_RESULT
WaitAml(AML_CONTEXT *Context, AML_NODE *Object, unsigned Timeout)
{
    WAITER Wait = {.Context = Context, .Object = Object}, **Link;
    struct timespec End;
    HOLD Hold;
    int Status = 0;

    if (!Object)
    {
        Hold = Suspend();
        uacpi_kernel_sleep(Timeout);
        Resume(Hold);
        return AmlWaitTimedOut;
    }
    pthread_cond_init(&Wait.Condition, NULL);
    for (Link = &Waiters; *Link; Link = &(*Link)->Next)
        ;
    *Link = &Wait;
    clock_gettime(CLOCK_REALTIME, &End);
    End.tv_nsec += (long)(Timeout % 1000) * 1000000;
    End.tv_sec += Timeout / 1000 + End.tv_nsec / 1000000000;
    End.tv_nsec %= 1000000000;
    Hold = Suspend();
    pthread_mutex_lock(&Guard);
    while (!Wait.Granted && !Status)
        Status = Timeout == UINT16_MAX ? pthread_cond_wait(&Wait.Condition, &Guard) :
                 pthread_cond_timedwait(&Wait.Condition, &Guard, &End);
    pthread_mutex_unlock(&Guard);
    Resume(Hold);
    for (Link = &Waiters; *Link != &Wait; Link = &(*Link)->Next)
        ASSERT(*Link != NULL);
    *Link = Wait.Next;
    pthread_cond_destroy(&Wait.Condition);
    return Wait.Granted ? AmlWaitGranted : AmlWaitTimedOut;
}

static AML_CONTEXT *
WakeAml(AML_NODE *Object)
{
    WAITER *Wait;

    for (Wait = Waiters; Wait && (Wait->Object != Object || Wait->Granted); Wait = Wait->Next)
        ;
    if (!Wait)
        return NULL;
    pthread_mutex_lock(&Guard);
    Wait->Granted = 1;
    pthread_cond_signal(&Wait->Condition);
    pthread_mutex_unlock(&Guard);
    return Wait->Context;
}

static AML_WAIT_RESULT
FirmwareLock(AML_CONTEXT *Context, int Acquire, unsigned Timeout)
{
    AML_EVENT_STATUS Status;
    HOLD Hold;

    (void)Context;
    if (!Acquire)
    {
        Status = AmlReleaseGlobalLock(Events, GlobalSequence);
        ASSERT(Status == AmlEventSuccess);
        return AmlWaitGranted;
    }
    Hold = Suspend();
    Status = AmlAcquireGlobalLock(Events, Timeout, &GlobalSequence);
    Resume(Hold);
    return Status == AmlEventSuccess ? AmlWaitGranted : AmlWaitTimedOut;
}

static uint64_t
Timer(void)
{
    return uacpi_kernel_get_nanoseconds_since_boot() / 100;
}

static void
Stall(unsigned Microseconds)
{
    uacpi_kernel_stall((uacpi_u8)Microseconds);
}

static AML_NODE *
NextNode(AML_NODE *Top, AML_NODE *Node, int Descend)
{
    if (Descend && Node->Child)
        return Node->Child;
    while (Node != Top && !Node->Next)
        Node = Node->Parent;
    return Node == Top ? NULL : Node->Next;
}

static HANDLER *
FindHandler(const AML_NODE *Node, unsigned Space)
{
    HANDLER *Handler;

    for (Handler = Handlers; Handler; Handler = Handler->Next)
        if (Handler->Node == Node && Handler->Space == Space)
            break;
    return Handler;
}

static REGION *
FindRegion(const AML_NODE *Node)
{
    REGION *Region;

    for (Region = Regions; Region && Region->Node != Node; Region = Region->Next)
        ;
    return Region;
}

static REGION *
TrackRegion(AML_NODE *Node)
{
    REGION *Region = FindRegion(Node);
    AML_NODE *Scope;

    ASSERT(Node->Value.Kind == AmlRegion);
    if (Region)
        return Region;
    Region = calloc(1, sizeof(*Region));
    ASSERT(Region != NULL);
    Region->Node = Node;
    Region->Id = ++RegionId;
    for (Scope = Node->Parent; Scope && !Region->Handler; Scope = Scope->Parent)
        Region->Handler = FindHandler(Scope, Node->Space);
    Region->Next = Regions;
    Regions = Region;
    return Region;
}

static void
CallDetach(HANDLER *Handler, AML_NODE *Node, void *Context, void *Memory)
{
    uacpi_region_detach_data Data = {.handler_context = Handler->Context, .region_context = Context, .region_node = USER(Node)};

    (void)Handler->Routine(UACPI_REGION_OP_DETACH, &Data);
    free(Memory);
}

static void
ReleaseRegion(REGION *Region)
{
    HANDLER *Handler = Region->Handler;
    void *Context = Region->Context, *Memory = Region->Memory;
    int Attached = Region->Attached;

    Region->Handler = NULL;
    Region->Attached = 0;
    Region->Context = NULL;
    if (Region->Size)
        return;
    Region->Memory = NULL;
    if (Attached)
        CallDetach(Handler, Region->Node, Context, Memory);
}

static void
DetachRegion(AML_CONTEXT *Context, AML_NODE *Node)
{
    REGION **Link, *Region;

    (void)Context;
    for (Link = &Regions; (Region = *Link) != NULL && Region->Node != Node; Link = &Region->Next)
        ;
    if (!Region)
        return;
    *Link = Region->Next;
    ReleaseRegion(Region);
    if (Region->Size)
        uacpi_kernel_unmap(Region->Memory, Region->Size);
    free(Region);
}

static REGION *
AttachRegion(AML_NODE *Node)
{
    REGION *Region = TrackRegion(Node);
    HANDLER *Handler = Region->Handler;
    uint64_t Id = Region->Id;
    uacpi_region_attach_data Data = {0};
    void *Memory = NULL;

    if (!Handler)
        return NULL;
    if (Region->Attached)
        return Region;
    Data.handler_context = Handler->Context;
    Data.region_node = USER(Node);
    if (Node->Space == AML_CHANNEL_SPACE)
    {
        Memory = calloc(1, Node->Value.Size);
        Data.pcc_info.buffer.data = Memory;
        Data.pcc_info.buffer.length = Node->Value.Size;
        Data.pcc_info.subspace_id = (uacpi_u8)Node->Address;
    }
    else if (Node->Space == UACPI_ADDRESS_SPACE_GENERAL_PURPOSE_IO)
        Data.gpio_info.num_pins = Node->Value.Size;
    else
    {
        Data.generic_info.base = Node->Address;
        Data.generic_info.length = Node->Value.Size;
    }
    if (Handler->Routine(UACPI_REGION_OP_ATTACH, &Data) != UACPI_STATUS_OK)
    {
        free(Memory);
        return NULL;
    }
    Region = FindRegion(Node);
    if (Region && Region->Id == Id && Region->Handler == Handler && !Region->Attached)
    {
        Region->Attached = 1;
        Region->Context = Data.out_region_context;
        Region->Memory = Memory;
        return Region;
    }
    CallDetach(Handler, Node, Data.out_region_context, Memory);
    return Region && Region->Id == Id && Region->Handler == Handler ? Region : NULL;
}

static REGION *
OpenRegion(AML_NODE *Node)
{
    CALL *Call = Current;
    REGION *Region = AttachRegion(Node);

    Current = Call;
    if (!Region && Call)
        Call->NoHandler = 1;
    return Region;
}

static int
AccessMapped(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Value)
{
    REGION *Region = TrackRegion(Node);

    if (!Region->Size)
    {
        Region->Memory = uacpi_kernel_map(Node->Address, Node->Value.Size);
        Region->Size = Node->Value.Size;
    }
    ASSERT(Offset <= Region->Size && Width <= Region->Size - Offset);
    if (Write)
        memcpy((uint8_t *)Region->Memory + Offset, Value, Width);
    else
    {
        *Value = 0;
        memcpy(Value, (uint8_t *)Region->Memory + Offset, Width);
    }
    return 1;
}

static int
Access(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Value)
{
    uacpi_region_rw_data Data = {0};
    REGION *Region;

    if (Node->Space == UACPI_ADDRESS_SPACE_SYSTEM_MEMORY)
        return AccessMapped(Node, Offset, Width, Write, Value);
    if (Node->Space < UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER)
        return 0;
    Region = OpenRegion(Node);
    if (!Region)
        return 0;
    if (Node->Space == AML_CHANNEL_SPACE)
    {
        if (Write)
            memcpy((uint8_t *)Region->Memory + Offset, Value, Width);
        else
        {
            *Value = 0;
            memcpy(Value, (uint8_t *)Region->Memory + Offset, Width);
        }
        return 1;
    }
    Data.handler_context = Region->Handler->Context;
    Data.region_context = Region->Context;
    Data.address = Node->Address + Offset;
    Data.value = Write ? *Value : 0;
    Data.byte_width = (uacpi_u8)Width;
    if (Region->Handler->Routine(Write ? UACPI_REGION_OP_WRITE : UACPI_REGION_OP_READ, &Data) != UACPI_STATUS_OK)
        return 0;
    if (!Write)
        *Value = Data.value;
    return 1;
}

static int
CompleteField(AML_CONTEXT *Context, AML_NODE *Field)
{
    AML_NODE *Node = Field->Value.Object;
    uacpi_region_pcc_send_data Data = {0};
    REGION *Region;

    (void)Context;
    if (Field->Address >= 96 || Field->Address + Field->Value.Size <= 64)
        return 1;
    Region = OpenRegion(Node);
    if (!Region)
        return 0;
    Data.handler_context = Region->Handler->Context;
    Data.region_context = Region->Context;
    Data.buffer.data = Region->Memory;
    Data.buffer.length = Node->Value.Size;
    return Region->Handler->Routine(UACPI_REGION_OP_PCC_SEND, &Data) == UACPI_STATUS_OK;
}

static int
AccessPins(AML_NODE *Controller, const uint8_t *Resource, unsigned Length, unsigned Index, unsigned Count, int Write, uint64_t *Bits)
{
    uacpi_region_gpio_rw_data Data = {0};
    REGION *Region = OpenRegion(Current->Context.Connected);

    (void)Controller;
    if (!Region)
        return 0;
    Data.handler_context = Region->Handler->Context;
    Data.region_context = Region->Context;
    Data.connection.const_bytes = Resource;
    Data.connection.length = Length;
    Data.pin_offset = Index;
    Data.num_pins = Count;
    Data.value = Write ? *Bits : 0;
    if (Region->Handler->Routine(Write ? UACPI_REGION_OP_GPIO_WRITE : UACPI_REGION_OP_GPIO_READ, &Data) != UACPI_STATUS_OK)
        return 0;
    if (!Write)
        *Bits = Data.value;
    return 1;
}

static int
Transfer(AML_CONTEXT *Context, AML_NODE *Field, int Write, uint8_t *Buffer, unsigned Size)
{
    AML_NODE *Node = Field->Value.Object;
    REGION *Region = OpenRegion(Node);
    uint64_t Command = Node->Address + Field->Address / 8;
    uacpi_data_view View = {.bytes = Buffer, .length = Size};

    if (!Region)
        return 0;
    if (Node->Space == UACPI_ADDRESS_SPACE_GENERIC_SERIAL_BUS)
    {
        uacpi_region_serial_rw_data Data = {.handler_context = Region->Handler->Context, .region_context = Region->Context,
                                            .command = Command, .in_out_buffer = View,
                                            .access_attribute = Field->Attribute, .access_length = Field->AccessLength};
        const AML_VALUE *Resource = Field->Connection ? &Field->Connection->Resource : NULL;
        AML_NODE *Template;

        if (Resource && Resource->Kind == AmlPending)
        {
            Template = AmlLookup(Context, Resource->Path);
            Resource = Template ? &Template->Value : NULL;
        }
        if (!Resource || Resource->Kind != AmlBuffer)
            return 0;
        Data.connection.bytes = Resource->Bytes;
        Data.connection.length = Resource->Size;
        return Region->Handler->Routine(Write ? UACPI_REGION_OP_SERIAL_WRITE : UACPI_REGION_OP_SERIAL_READ, &Data) == UACPI_STATUS_OK;
    }
    if (Node->Space == UACPI_ADDRESS_SPACE_PRM)
    {
        uacpi_region_prm_rw_data Data = {Region->Handler->Context, Region->Context, View};
        return Region->Handler->Routine(UACPI_REGION_OP_PRM_COMMAND, &Data) == UACPI_STATUS_OK;
    }
    if (Node->Space == UACPI_ADDRESS_SPACE_IPMI || Node->Space == UACPI_ADDRESS_SPACE_FFIXEDHW)
    {
        uacpi_region_ipmi_rw_data Data = {Region->Handler->Context, Region->Context, View, Command};
        return Region->Handler->Routine(Node->Space == UACPI_ADDRESS_SPACE_IPMI ? UACPI_REGION_OP_IPMI_COMMAND :
                                        UACPI_REGION_OP_FFIXEDHW_COMMAND, &Data) == UACPI_STATUS_OK;
    }
    return 0;
}

static int
SpaceAvailable(const AML_NODE *Node, unsigned Space)
{
    ASSERT(Node->Space == Space);
    return Space == UACPI_ADDRESS_SPACE_PCI_CONFIG || TrackRegion((AML_NODE *)Node)->Handler != NULL;
}

static int
Notify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Value)
{
    CALL *Call = Current;
    AML_EVENT_STATUS Status = AmlSendNotify(Events, Node, Value);

    Current = Call;
    if (Status == AmlEventNoMemory)
        Context->Error = AmlNoMemory;
    return Status == AmlEventSuccess;
}

static int
ReportFatal(uint8_t Type, uint32_t Code, uint64_t Argument)
{
    uacpi_firmware_request Request = {.type = UACPI_FIRMWARE_REQUEST_TYPE_FATAL, .fatal = {Type, Code, Argument}};
    return uacpi_kernel_handle_firmware_request(&Request) == UACPI_STATUS_OK;
}

static void
Changed(AML_TABLE *Table, int Loaded)
{
    if (!Events)
        return;
    if (!Loaded)
        AmlForgetEvents(Events, Table);
    else
        (void)AmlMatchEvents(Events);
}

static int
CanUnload(AML_CONTEXT *Context)
{
    (void)Context;
    return Calls == 1;
}

static AML_TABLES AmlTables = {.Allocate = malloc, .Free = free, .CanUnload = CanUnload, .Changed = Changed};

static void
Prepare(CALL *Call)
{
    AML_CONTEXT *Context = &Call->Context;

    memset(Call, 0, sizeof(*Call));
    Context->Heap = &Call->Heap;
    Context->Allocate = HeapAllocate;
    Context->Rewind = HeapRewind;
    Context->Temporary = HeapTemporary;
    Context->Access = Access;
    Context->Gpio = AccessPins;
    Context->Transfer = Transfer;
    Context->Complete = CompleteField;
    Context->Detach = DetachRegion;
    Context->Available = SpaceAvailable;
    Context->Notify = Notify;
    Context->Fatal = ReportFatal;
    Context->Wait = WaitAml;
    Context->Wake = WakeAml;
    Context->FirmwareLock = FirmwareLock;
    Context->Timer = Timer;
    Context->Stall = Stall;
    Context->Tables = &AmlTables;
    Context->Root = Root;
}

static CALL *
Begin(void)
{
    CALL *Call = malloc(sizeof(*Call));

    ASSERT(Call != NULL);
    Prepare(Call);
    Call->Heap.Data = malloc(HEAP_SIZE);
    ASSERT(Call->Heap.Data != NULL);
    Lock();
    ++Calls;
    return Call;
}

static void
End(CALL *Call)
{
    ASSERT(Calls);
    if (!--Calls)
        AmlReclaimTables(&AmlTables);
    Unlock();
    free(Call->Heap.Data);
    free(Call);
}

static uacpi_object *
CreateObject(uacpi_object_type Type)
{
    uacpi_object *Object = calloc(1, sizeof(*Object));

    ASSERT(Object != NULL);
    Object->References = 1;
    Object->Type = Type;
    return Object;
}

static void
ClearObject(uacpi_object *Object)
{
    size_t I;

    for (I = 0; Object->Items && I < Object->Size; ++I)
        uacpi_object_unref(Object->Items[I]);
    free(Object->Items);
    free(Object->Bytes);
    Object->Items = NULL;
    Object->Bytes = NULL;
    Object->Size = 0;
    Object->Number = 0;
    Object->Type = UACPI_OBJECT_UNINITIALIZED;
}

void
uacpi_object_ref(uacpi_object *Object)
{
    __atomic_add_fetch(&Object->References, 1, __ATOMIC_RELAXED);
}

void
uacpi_object_unref(uacpi_object *Object)
{
    if (!Object || __atomic_sub_fetch(&Object->References, 1, __ATOMIC_ACQ_REL))
        return;
    ClearObject(Object);
    free(Object);
}

uacpi_object_type
uacpi_object_get_type(uacpi_object *Object)
{
    return Object->Type;
}

const uacpi_char *
uacpi_object_type_to_string(uacpi_object_type Type)
{
    static const char *Names[] = {"Uninitialized", "Integer", "String", "Buffer", "Package"};
    return Type < sizeof(Names) / sizeof(*Names) ? Names[Type] : "Object";
}

static void
AssignBytes(uacpi_object *Object, uacpi_object_type Type, const void *Data, size_t Size)
{
    size_t Extra = Type == UACPI_OBJECT_STRING && (!Size || ((const uint8_t *)Data)[Size - 1]);
    uint8_t *Bytes = calloc(1, Size + Extra + !(Size + Extra));

    ASSERT(Bytes != NULL);
    if (Size)
        memcpy(Bytes, Data, Size);
    ClearObject(Object);
    Object->Type = Type;
    Object->Bytes = Bytes;
    Object->Size = Size + Extra;
}

uacpi_object *
uacpi_object_create_uninitialized(void)
{
    return CreateObject(UACPI_OBJECT_UNINITIALIZED);
}

uacpi_object *
uacpi_object_create_integer(uacpi_u64 Value)
{
    uacpi_object *Object = CreateObject(UACPI_OBJECT_INTEGER);
    Object->Number = Value;
    return Object;
}

static int
WideIntegers(void)
{
    return Tables[0].Header->revision >= 2;
}

uacpi_status
uacpi_object_create_integer_safe(uacpi_u64 Value, uacpi_overflow_behavior Behavior, uacpi_object **Result)
{
    if (!WideIntegers() && Value > UINT32_MAX && Behavior == UACPI_OVERFLOW_DISALLOW)
        return UACPI_STATUS_INVALID_ARGUMENT;
    if (!WideIntegers() && Behavior == UACPI_OVERFLOW_TRUNCATE)
        Value = (uint32_t)Value;
    *Result = uacpi_object_create_integer(Value);
    return UACPI_STATUS_OK;
}

uacpi_object *
uacpi_object_create_buffer(uacpi_data_view View)
{
    uacpi_object *Object = CreateObject(UACPI_OBJECT_BUFFER);
    AssignBytes(Object, UACPI_OBJECT_BUFFER, View.const_bytes, View.length);
    return Object;
}

uacpi_object *
uacpi_object_create_cstring(const uacpi_char *Text)
{
    uacpi_object *Object = CreateObject(UACPI_OBJECT_STRING);
    AssignBytes(Object, UACPI_OBJECT_STRING, Text, strlen(Text) + 1);
    return Object;
}

uacpi_status
uacpi_object_assign_integer(uacpi_object *Object, uacpi_u64 Value)
{
    ClearObject(Object);
    Object->Type = UACPI_OBJECT_INTEGER;
    Object->Number = Value;
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_object_assign_string(uacpi_object *Object, uacpi_data_view View)
{
    AssignBytes(Object, UACPI_OBJECT_STRING, View.const_bytes, View.length);
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_object_assign_buffer(uacpi_object *Object, uacpi_data_view View)
{
    AssignBytes(Object, UACPI_OBJECT_BUFFER, View.const_bytes, View.length);
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_object_assign_package(uacpi_object *Object, uacpi_object_array Array)
{
    uacpi_object **Items = calloc(Array.count + 1, sizeof(*Items));
    size_t I;

    ASSERT(Items != NULL);
    for (I = 0; I < Array.count; ++I)
    {
        Items[I] = Array.objects[I];
        uacpi_object_ref(Items[I]);
    }
    ClearObject(Object);
    Object->Type = UACPI_OBJECT_PACKAGE;
    Object->Items = Items;
    Object->Size = Array.count;
    return UACPI_STATUS_OK;
}

uacpi_object *
uacpi_object_create_package(uacpi_object_array Array)
{
    uacpi_object *Object = CreateObject(UACPI_OBJECT_PACKAGE);
    (void)uacpi_object_assign_package(Object, Array);
    return Object;
}

uacpi_object *
uacpi_object_create_reference(uacpi_object *Child)
{
    uacpi_object *Object;

    Object = uacpi_object_create_package((uacpi_object_array){&Child, 1});
    Object->Type = UACPI_OBJECT_REFERENCE;
    return Object;
}

uacpi_status
uacpi_object_get_integer(uacpi_object *Object, uacpi_u64 *Value)
{
    if (Object->Type != UACPI_OBJECT_INTEGER)
        return UACPI_STATUS_INVALID_ARGUMENT;
    *Value = Object->Number;
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_object_get_string_or_buffer(uacpi_object *Object, uacpi_data_view *View)
{
    if (Object->Type != UACPI_OBJECT_STRING && Object->Type != UACPI_OBJECT_BUFFER)
        return UACPI_STATUS_INVALID_ARGUMENT;
    View->bytes = Object->Bytes;
    View->length = Object->Size;
    return UACPI_STATUS_OK;
}

static AML_VALUE
ImportObject(CALL *Call, const uacpi_object *Object)
{
    AML_VALUE Value = {0}, *Items;
    AML_TARGET *Target;
    size_t I;

    switch (Object->Type)
    {
        case UACPI_OBJECT_INTEGER:
            return AmlInt(Object->Number);
        case UACPI_OBJECT_STRING:
        case UACPI_OBJECT_BUFFER:
            Value.Kind = Object->Type == UACPI_OBJECT_STRING ? AmlString : AmlBuffer;
            Value.Size = (uint32_t)Object->Size;
            Value.Bytes = HeapAllocate(&Call->Heap, Object->Size + 1);
            memcpy(Value.Bytes, Object->Bytes, Object->Size);
            return Value;
        case UACPI_OBJECT_PACKAGE:
        case UACPI_OBJECT_REFERENCE:
            Items = HeapAllocate(&Call->Heap, (Object->Size + 1) * sizeof(*Items));
            for (I = 0; I < Object->Size; ++I)
                Items[I] = ImportObject(Call, Object->Items[I]);
            Value.Kind = AmlPackage;
            Value.Size = (uint32_t)Object->Size;
            Value.Items = Items;
            if (Object->Type == UACPI_OBJECT_PACKAGE)
                return Value;
            Target = HeapAllocate(&Call->Heap, sizeof(*Target));
            memset(Target, 0, sizeof(*Target));
            Target->Slot = Items;
            Value.Kind = AmlIndirect;
            Value.Size = 0;
            Value.Target = Target;
            return Value;
        default:
            return Value;
    }
}

static uacpi_object *
ExportValue(const AML_VALUE *Value)
{
    uacpi_object *Object = CreateObject(UACPI_OBJECT_UNINITIALIZED);
    uint32_t I;

    if (Value->Kind == AmlInteger || Value->Kind == AmlDdb)
        (void)uacpi_object_assign_integer(Object, Value->Number);
    else if (Value->Kind == AmlString || Value->Kind == AmlBuffer)
        AssignBytes(Object, Value->Kind == AmlString ? UACPI_OBJECT_STRING : UACPI_OBJECT_BUFFER, Value->Bytes, Value->Size);
    else if (Value->Kind == AmlPackage)
    {
        Object->Type = UACPI_OBJECT_PACKAGE;
        Object->Size = Value->Size;
        Object->Items = calloc((size_t)Value->Size + 1, sizeof(*Object->Items));
        ASSERT(Object->Items != NULL);
        for (I = 0; I < Value->Size; ++I)
            Object->Items[I] = ExportValue(&Value->Items[I]);
    }
    return Object;
}

uacpi_status
uacpi_eval(uacpi_namespace_node *Parent, const uacpi_char *Path, const uacpi_object_array *Array, uacpi_object **Result)
{
    AML_NODE *Node = Parent ? NODE(Parent) : Root;
    uacpi_status Status = UACPI_STATUS_OK;
    AML_VALUE Args[7], Value = {0};
    unsigned Count = Array ? (unsigned)Array->count : 0, I;
    CALL *Call, *Previous;

    if (Result)
        *Result = NULL;
    if (Count > 7)
        return UACPI_STATUS_INVALID_ARGUMENT;
    Call = Begin();
    Previous = Current;
    Current = Call;
    if (Path)
        Node = AmlPath(Node, Path, strlen(Path));
    if (!Node)
        Status = UACPI_STATUS_NOT_FOUND;
    else if (Node->Value.Kind == AmlMethod && Count != (Node->Flags & 7))
        Status = UACPI_STATUS_INVALID_ARGUMENT;
    else
    {
        for (I = 0; I < Count; ++I)
            Args[I] = ImportObject(Call, Array->objects[I]);
        if (!AmlEvaluate(&Call->Context, Node, Args, Count, &Value))
        {
            Status = Call->NoHandler ? UACPI_STATUS_NO_HANDLER :
                     Call->Context.Error == AmlNoMemory ? UACPI_STATUS_OUT_OF_MEMORY : UACPI_STATUS_AML_INCOMPATIBLE_OBJECT_TYPE;
            printf("%.4s stopped at AML byte %p, error %u\n", Node->Name, (const void *)Call->Context.Fault, Call->Context.Error);
        }
        else if (Result && Value.Kind != AmlEmpty)
            *Result = ExportValue(&Value);
    }
    Current = Previous;
    End(Call);
    return Status;
}

uacpi_status
uacpi_execute_simple(uacpi_namespace_node *Parent, const uacpi_char *Path)
{
    return uacpi_eval(Parent, Path, NULL, NULL);
}

uacpi_status
uacpi_eval_typed(uacpi_namespace_node *Parent, const uacpi_char *Path, const uacpi_object_array *Array,
                 uacpi_object_type_bits Types, uacpi_object **Result)
{
    uacpi_status Status = uacpi_eval(Parent, Path, Array, Result);

    if (Status != UACPI_STATUS_OK)
        return Status;
    if (*Result && (Types & (1u << (*Result)->Type)))
        return UACPI_STATUS_OK;
    uacpi_object_unref(*Result);
    *Result = NULL;
    return UACPI_STATUS_TYPE_MISMATCH;
}

uacpi_status
uacpi_eval_integer(uacpi_namespace_node *Parent, const uacpi_char *Path, const uacpi_object_array *Array, uacpi_u64 *Value)
{
    uacpi_object *Object;
    uacpi_status Status = uacpi_eval_typed(Parent, Path, Array, UACPI_OBJECT_INTEGER_BIT, &Object);

    if (Status != UACPI_STATUS_OK)
        return Status;
    *Value = Object->Number;
    uacpi_object_unref(Object);
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_eval_simple_integer(uacpi_namespace_node *Parent, const uacpi_char *Path, uacpi_u64 *Value)
{
    return uacpi_eval_integer(Parent, Path, NULL, Value);
}

uacpi_namespace_node *
uacpi_namespace_root(void)
{
    return USER(Root);
}

uacpi_namespace_node *
uacpi_namespace_get_predefined(uacpi_predefined_namespace Name)
{
    static const char Names[][5] = {"", "_GPE", "_PR_", "_SB_", "_SI_", "_TZ_", "_GL_", "_OS_", "_OSI", "_REV"};

    if (Name >= sizeof(Names) / sizeof(*Names))
        return NULL;
    return USER(Name ? AmlChild(Root, Names[Name]) : Root);
}

uacpi_namespace_node *
uacpi_namespace_node_parent(uacpi_namespace_node *Node)
{
    return Node ? USER(NODE(Node)->Parent) : NULL;
}

uacpi_object_name
uacpi_namespace_node_name(const uacpi_namespace_node *Node)
{
    uacpi_object_name Name;
    memcpy(Name.text, ((const AML_NODE *)Node)->Name, 4);
    return Name;
}

uacpi_status
uacpi_namespace_node_find(uacpi_namespace_node *Parent, const uacpi_char *Path, uacpi_namespace_node **Result)
{
    AML_NODE *Node;

    Lock();
    Node = AmlPath(Parent ? NODE(Parent) : Root, Path, strlen(Path));
    Unlock();
    *Result = USER(Node);
    return Node ? UACPI_STATUS_OK : UACPI_STATUS_NOT_FOUND;
}

const uacpi_char *
uacpi_namespace_node_generate_absolute_path(const uacpi_namespace_node *Node)
{
    size_t Size = AmlFormatPath((const AML_NODE *)Node, NULL, 0) + 1;
    char *Text = calloc(1, Size);

    ASSERT(Text != NULL);
    (void)AmlFormatPath((const AML_NODE *)Node, Text, Size);
    return Text;
}

void
uacpi_free_absolute_path(const uacpi_char *Path)
{
    free((void *)Path);
}

static uacpi_status
CheckTable(TABLE *Table)
{
    const uint8_t *Bytes = (const uint8_t *)Table->Header;
    uint8_t Sum = 0;
    uint32_t I;

    if (memcmp(Table->Header->signature, "FACS", 4))
        for (I = 0; I < Table->Header->length; ++I)
            Sum += Bytes[I];
    return Sum && StrictChecksums ? UACPI_STATUS_BAD_CHECKSUM : UACPI_STATUS_OK;
}

static uacpi_status
AddTable(void *Data, uacpi_table *Result)
{
    ASSERT(TableCount < sizeof(Tables) / sizeof(*Tables));
    Tables[TableCount].Header = Data;
    if (Result)
    {
        Result->ptr = Data;
        Result->index = TableCount;
    }
    ++TableCount;
    return UACPI_STATUS_OK;
}

uacpi_size
uacpi_table_count(void)
{
    return TableCount;
}

uacpi_status
uacpi_table_install(void *Data, uacpi_table *Result)
{
    return AddTable(Data, Result);
}

uacpi_status
uacpi_table_install_physical(uacpi_phys_addr Address, uacpi_table *Result)
{
    return AddTable(uacpi_kernel_map(Address, sizeof(struct acpi_sdt_hdr)), Result);
}

uacpi_status
uacpi_table_ref_by_index(uacpi_size Index)
{
    uacpi_status Status;

    if (Index >= TableCount)
        return UACPI_STATUS_INVALID_ARGUMENT;
    Status = CheckTable(&Tables[Index]);
    if (Status == UACPI_STATUS_OK)
        ++Tables[Index].References;
    return Status;
}

uacpi_status
uacpi_table_ref(uacpi_table *Table)
{
    return uacpi_table_ref_by_index(Table->index);
}

uacpi_status
uacpi_table_unref(uacpi_table *Table)
{
    if (Table->index >= TableCount || !Tables[Table->index].References)
        return UACPI_STATUS_INVALID_ARGUMENT;
    --Tables[Table->index].References;
    return UACPI_STATUS_OK;
}

static uacpi_status
FindTable(const char *Signature, size_t Index, uacpi_table *Result)
{
    for (; Index < TableCount; ++Index)
    {
        if (memcmp(Tables[Index].Header->signature, Signature, 4))
            continue;
        Result->hdr = Tables[Index].Header;
        Result->index = Index;
        return uacpi_table_ref_by_index(Index);
    }
    return UACPI_STATUS_NOT_FOUND;
}

uacpi_status
uacpi_table_find_by_signature(const uacpi_char *Signature, uacpi_table *Result)
{
    return FindTable(Signature, 0, Result);
}

uacpi_status
uacpi_table_find_next_with_same_signature(uacpi_table *Table)
{
    char Signature[4];

    memcpy(Signature, Table->hdr->signature, 4);
    --Tables[Table->index].References;
    return FindTable(Signature, Table->index + 1, Table);
}

uacpi_status
uacpi_set_table_installation_handler(uacpi_table_installation_handler Handler)
{
    (void)Handler;
    return UACPI_STATUS_OK;
}

static void
ReadTables(void)
{
    uacpi_phys_addr Address;
    struct acpi_rsdp *Pointer;
    struct acpi_xsdt *Xsdt;
    struct acpi_sdt_hdr *Header;
    size_t I, Count, Pass;
    uacpi_status Status;

    if (TableCount)
        return;
    Status = uacpi_kernel_get_rsdp(&Address);
    ASSERT(Status == UACPI_STATUS_OK);
    Pointer = uacpi_kernel_map(Address, sizeof(*Pointer));
    Xsdt = uacpi_kernel_map(Pointer->xsdt_addr, sizeof(*Xsdt));
    Count = (Xsdt->hdr.length - sizeof(Xsdt->hdr)) / sizeof(uint64_t);
    for (Pass = 0; Pass < 2; ++Pass)
    {
        for (I = 0; I < Count; ++I)
        {
            memcpy(&Address, (uint8_t *)Xsdt + sizeof(Xsdt->hdr) + I * sizeof(Address), sizeof(Address));
            if (!Address)
                continue;
            Header = uacpi_kernel_map(Address, sizeof(*Header));
            if (Pass)
                (void)AddTable(Header, NULL);
            else if (!memcmp(Header->signature, "FACP", 4))
            {
                Fadt = (struct acpi_fadt *)Header;
                (void)AddTable(uacpi_kernel_map(Fadt->x_dsdt, sizeof(*Header)), NULL);
            }
        }
        ASSERT(Fadt != NULL);
    }
}

uacpi_status
uacpi_setup_early_table_access(void *Buffer, uacpi_size Size)
{
    (void)Buffer;
    (void)Size;
    ReadTables();
    return UACPI_STATUS_OK;
}

static uintptr_t
HostLock(void)
{
    return (uintptr_t)uacpi_kernel_lock_spinlock(Spinlock);
}

static void
HostUnlock(uintptr_t State)
{
    uacpi_kernel_unlock_spinlock(Spinlock, (uacpi_cpu_flags)State);
}

static void
HostEnter(void)
{
    pthread_mutex_lock(&Configuration);
}

static void
HostLeave(void)
{
    pthread_mutex_unlock(&Configuration);
}

static int
HostMap(unsigned Space, uint64_t Address, unsigned Size, void **Handle)
{
    return Space == UACPI_ADDRESS_SPACE_SYSTEM_IO && uacpi_kernel_io_map(Address, Size, Handle) == UACPI_STATUS_OK;
}

static void
HostUnmap(void *Handle, unsigned Size)
{
    (void)Size;
    uacpi_kernel_io_unmap(Handle);
}

static int
HostRead(void *Handle, unsigned Offset, unsigned Width, uint32_t *Value)
{
    uint8_t Byte = 0;
    uint16_t Word = 0;
    uacpi_status Status;

    ASSERT(Width == 1 || Width == 2);
    Status = Width == 1 ? uacpi_kernel_io_read8(Handle, Offset, &Byte) : uacpi_kernel_io_read16(Handle, Offset, &Word);
    *Value = Width == 1 ? Byte : Word;
    return Status == UACPI_STATUS_OK;
}

static int
HostWrite(void *Handle, unsigned Offset, unsigned Width, uint32_t Value)
{
    ASSERT(Width == 1 || Width == 2);
    return (Width == 1 ? uacpi_kernel_io_write8(Handle, Offset, (uint8_t)Value) :
                         uacpi_kernel_io_write16(Handle, Offset, (uint16_t)Value)) == UACPI_STATUS_OK;
}

static void
HostQueue(void *Work, int Notification, void (*Routine)(void *), void *Context)
{
    uacpi_kernel_schedule_work(Notification ? UACPI_WORK_NOTIFICATION : UACPI_WORK_GPE_EXECUTION, Work, Routine, Context);
}

static void
HostDrain(void)
{
    (void)uacpi_kernel_wait_for_work_completion();
}

typedef struct
{
    unsigned (*Routine)(void *);
    void *Context, *Handle;
} LINE;

static uacpi_interrupt_ret
ServiceLine(uacpi_handle Opaque)
{
    LINE *Line = Opaque;
    return Line->Routine(Line->Context);
}

static int
HostConnect(uint32_t Vector, unsigned (*Routine)(void *), void *Context, void **Handle)
{
    LINE *Line = malloc(sizeof(*Line));

    ASSERT(Line != NULL);
    Line->Routine = Routine;
    Line->Context = Context;
    if (uacpi_kernel_install_interrupt_handler(Vector, ServiceLine, Line, &Line->Handle) != UACPI_STATUS_OK)
    {
        free(Line);
        return 0;
    }
    *Handle = Line;
    return 1;
}

static void
HostDisconnect(void *Handle)
{
    LINE *Line = Handle;
    (void)uacpi_kernel_uninstall_interrupt_handler(ServiceLine, Line->Handle);
    free(Line);
}

static void
HostEvaluate(AML_NODE *const volatile *Method)
{
    CALL *Call = Begin(), *Previous = Current;
    AML_NODE *Node = *Method;
    AML_VALUE Result;

    Current = Call;
    if (Node)
        (void)AmlEvaluate(&Call->Context, Node, NULL, 0, &Result);
    Current = Previous;
    End(Call);
}

static int
HostWaitGlobalLock(unsigned Timeout)
{
    return uacpi_kernel_wait_for_semaphore(GlobalSignal, (uacpi_u16)Timeout) == UACPI_STATUS_OK;
}

static void
HostSignalGlobalLock(void)
{
    uacpi_kernel_signal_semaphore(GlobalSignal);
}

static uint32_t
HostExchange(volatile uint32_t *Target, uint32_t New, uint32_t Old)
{
    (void)__atomic_compare_exchange_n(Target, &Old, New, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Old;
}

static void
HostWake(void)
{
}

static const AML_EVENT_HOST EventHost = {
    .Allocate = uacpi_kernel_alloc, .Free = uacpi_kernel_free, .Lock = HostLock, .Unlock = HostUnlock,
    .Enter = HostEnter, .Leave = HostLeave, .EnterNamespace = Lock, .LeaveNamespace = Unlock,
    .Map = HostMap, .Unmap = HostUnmap, .Read = HostRead, .Write = HostWrite,
    .CreateWork = uacpi_kernel_create_work_item, .DeleteWork = uacpi_kernel_free_work_item,
    .Queue = HostQueue, .Drain = HostDrain, .Wake = HostWake, .Connect = HostConnect, .Disconnect = HostDisconnect,
    .Evaluate = HostEvaluate, .WaitGlobalLock = HostWaitGlobalLock, .SignalGlobalLock = HostSignalGlobalLock,
    .Exchange = HostExchange
};

static uacpi_status
Translate(AML_EVENT_STATUS Status)
{
    static const uacpi_status Codes[] = {
        UACPI_STATUS_OK, UACPI_STATUS_NOT_FOUND, UACPI_STATUS_ALREADY_EXISTS, UACPI_STATUS_NO_HANDLER,
        UACPI_STATUS_INVALID_ARGUMENT, UACPI_STATUS_OUT_OF_MEMORY, UACPI_STATUS_HARDWARE_TIMEOUT, UACPI_STATUS_TIMEOUT
    };
    return Codes[Status];
}

uacpi_status
uacpi_initialize(uacpi_u64 Flags)
{
    AML_EVENT_HARDWARE Hardware = {0};
    pthread_mutexattr_t Attributes;
    CALL Call;
    int Success;

    ReadTables();
    StrictChecksums = !!(Flags & UACPI_FLAG_BAD_CSUM_FATAL);
    (void)uacpi_kernel_initialize(UACPI_INIT_LEVEL_EARLY);
    pthread_mutexattr_init(&Attributes);
    pthread_mutexattr_settype(&Attributes, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&Configuration, &Attributes);
    pthread_mutexattr_destroy(&Attributes);
    Spinlock = uacpi_kernel_create_spinlock();
    GlobalSignal = uacpi_kernel_create_semaphore(0);
    Permanent.Data = malloc(HEAP_SIZE);
    ASSERT(Permanent.Data != NULL);
    Prepare(&Call);
    Call.Context.Heap = &Permanent;
    Success = AmlInitialize(&Call.Context);
    ASSERT(Success);
    Root = Call.Context.Root;
    Hardware.Status[0] = (AML_EVENT_REGISTER){UACPI_ADDRESS_SPACE_SYSTEM_IO, Fadt->pm1_evt_len, Fadt->pm1a_evt_blk};
    Hardware.Status[1] = (AML_EVENT_REGISTER){UACPI_ADDRESS_SPACE_SYSTEM_IO, Fadt->pm1_evt_len, Fadt->pm1b_evt_blk};
    Hardware.Control[0] = (AML_EVENT_REGISTER){UACPI_ADDRESS_SPACE_SYSTEM_IO, Fadt->pm1_cnt_len, Fadt->pm1a_cnt_blk};
    Hardware.Control[1] = (AML_EVENT_REGISTER){UACPI_ADDRESS_SPACE_SYSTEM_IO, Fadt->pm1_cnt_len, Fadt->pm1b_cnt_blk};
    Hardware.Gpe[0] = (AML_EVENT_REGISTER){UACPI_ADDRESS_SPACE_SYSTEM_IO, Fadt->gpe0_blk_len, Fadt->gpe0_blk};
    Hardware.Gpe[1] = (AML_EVENT_REGISTER){UACPI_ADDRESS_SPACE_SYSTEM_IO, Fadt->gpe1_blk_len, Fadt->gpe1_blk};
    Hardware.Gpe1Base = Fadt->gpe1_base;
    Hardware.Vector = Fadt->sci_int;
    Hardware.GlobalLock = &((struct acpi_facs *)(uintptr_t)Fadt->x_firmware_ctrl)->global_lock;
    return Translate(AmlStartEvents(&EventHost, &Hardware, Root, &Events));
}

uacpi_status
uacpi_namespace_load(void)
{
    static const char Signatures[][5] = {"DSDT", "SSDT"};
    struct acpi_sdt_hdr *Header;
    AML_EVENT_STATUS Status;
    unsigned Pass, I;
    CALL Call;

    Prepare(&Call);
    Call.Context.Heap = &Permanent;
    Call.Context.Temporary = NULL;
    Call.Context.Tables = NULL;
    Lock();
    for (Pass = 0; Pass < 2; ++Pass)
    {
        for (I = 0; I < TableCount; ++I)
        {
            Header = Tables[I].Header;
            if (memcmp(Header->signature, Signatures[Pass], 4) || Header->length <= sizeof(*Header))
                continue;
            if (!AmlLoad(&Call.Context, (const uint8_t *)(Header + 1), Header->length - sizeof(*Header)))
            {
                printf("Table %u stopped at byte %td, error %u\n", I,
                       Call.Context.Fault ? Call.Context.Fault - (const uint8_t *)Header : -1, Call.Context.Error);
                Unlock();
                return UACPI_STATUS_AML_BAD_ENCODING;
            }
        }
    }
    Status = AmlMatchEvents(Events);
    Unlock();
    return Translate(Status);
}

static int
ConnectScope(CALL *Call, AML_NODE *Scope, unsigned Space, const HANDLER *Handler, int Connect)
{
    AML_VALUE Args[2] = {AmlInt(Space), AmlInt(Connect)}, Result;
    AML_NODE *Node, *Method;
    REGION *Region;

    for (Node = Scope->Child; Node; Node = Node->Next)
        if (Node->Value.Kind == AmlRegion && Node->Space == Space)
            break;
    if (Node)
    {
        Region = FindRegion(Node);
        return !Region || Region->Handler != Handler || AmlRegisterSpace(&Call->Context, Scope, Space, Connect);
    }
    Method = AmlChild(Scope, "_REG");
    if (Scope != Handler->Node || !Method || (Space != UACPI_ADDRESS_SPACE_GENERAL_PURPOSE_IO && Space != UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER))
        return 1;
    return AmlEvaluate(&Call->Context, Method, Args, 2, &Result);
}

static void
ConnectHandler(HANDLER *Handler, int Connect)
{
    CALL *Call = Begin(), *Previous = Current;
    AML_NODE *Node = Handler->Node;

    Current = Call;
    while (Node)
    {
        if (Node == Handler->Node || !FindHandler(Node, Handler->Space))
        {
            (void)ConnectScope(Call, Node, Handler->Space, Handler, Connect);
            Node = NextNode(Handler->Node, Node, 1);
        }
        else
            Node = NextNode(Handler->Node, Node, 0);
    }
    Current = Previous;
    End(Call);
}

uacpi_status
uacpi_install_address_space_handler(uacpi_namespace_node *Device, enum uacpi_address_space Space, uacpi_region_handler Routine, uacpi_handle Context)
{
    AML_NODE *Top = NODE(Device), *Node;
    HANDLER *Handler;
    REGION *Region;

    if (!Top || (Top != Root && Top->Value.Kind != AmlDevice && Top->Value.Kind != AmlThermal && Top->Value.Kind != AmlProcessor))
        return UACPI_STATUS_INVALID_ARGUMENT;
    Lock();
    if (FindHandler(Top, Space))
    {
        Unlock();
        return UACPI_STATUS_ALREADY_EXISTS;
    }
    Handler = calloc(1, sizeof(*Handler));
    ASSERT(Handler != NULL);
    Handler->Node = Top;
    Handler->Space = Space;
    Handler->Routine = Routine;
    Handler->Context = Context;
    Handler->Next = Handlers;
    Handlers = Handler;
    Handler->Free = AllHandlers;
    AllHandlers = Handler;
    for (Node = Top; Node && !Handler->Removed; )
    {
        if (Node != Top && FindHandler(Node, Space))
        {
            Node = NextNode(Top, Node, 0);
            continue;
        }
        if (Node->Value.Kind == AmlRegion && Node->Space == Space)
        {
            Region = TrackRegion(Node);
            if (Region->Handler != Handler)
            {
                ReleaseRegion(Region);
                Region = FindRegion(Node);
                if (Region && !Handler->Removed)
                    Region->Handler = Handler;
            }
        }
        Node = NextNode(Top, Node, 1);
    }
    if (!Handler->Removed && Finalized)
        ConnectHandler(Handler, 1);
    Unlock();
    return Handler->Removed ? UACPI_STATUS_NO_HANDLER : UACPI_STATUS_OK;
}

uacpi_status
uacpi_uninstall_address_space_handler(uacpi_namespace_node *Device, enum uacpi_address_space Space, uacpi_region_handler Routine)
{
    HANDLER *Handler, **Link;
    REGION *Region;

    Lock();
    Handler = FindHandler(NODE(Device), Space);
    if (!Handler || Handler->Routine != Routine)
    {
        Unlock();
        return Handler ? UACPI_STATUS_INVALID_ARGUMENT : UACPI_STATUS_NO_HANDLER;
    }
    for (Link = &Handlers; *Link != Handler; Link = &(*Link)->Next)
        ;
    *Link = Handler->Next;
    Handler->Removed = 1;
    if (Finalized)
        ConnectHandler(Handler, 0);
    do
    {
        for (Region = Regions; Region && Region->Handler != Handler; Region = Region->Next)
            ;
        if (Region)
            ReleaseRegion(Region);
    } while (Region);
    Unlock();
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_reg_all_opregions(uacpi_namespace_node *Device, enum uacpi_address_space Space)
{
    HANDLER *Handler;

    Lock();
    Handler = FindHandler(NODE(Device), Space);
    if (Handler)
        ConnectHandler(Handler, 1);
    Unlock();
    return Handler ? UACPI_STATUS_OK : UACPI_STATUS_NO_HANDLER;
}

uacpi_status
uacpi_namespace_initialize(void)
{
    CALL *Call, *Previous;
    HANDLER *Handler;

    Finalized = 1;
    for (Handler = Handlers; Handler; Handler = Handler->Next)
        ConnectHandler(Handler, 1);
    Call = Begin();
    Previous = Current;
    Current = Call;
    (void)AmlInitializeDevices(&Call->Context);
    Current = Previous;
    End(Call);
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_install_notify_handler(uacpi_namespace_node *Node, uacpi_notify_handler Handler, uacpi_handle Context)
{
    return Translate(AmlInstallNotify(Events, NODE(Node), (AML_NOTIFY_HANDLER)(void (*)(void))Handler, Context));
}

uacpi_status
uacpi_uninstall_notify_handler(uacpi_namespace_node *Node, uacpi_notify_handler Handler)
{
    return Translate(AmlRemoveNotify(Events, NODE(Node), (AML_NOTIFY_HANDLER)(void (*)(void))Handler));
}

uacpi_status
uacpi_enable_gpe(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlEnableEvent(Events, NODE(Device), Index));
}

uacpi_status
uacpi_disable_gpe(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlDisableEvent(Events, NODE(Device), Index));
}

uacpi_status
uacpi_clear_gpe(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlClearEvent(Events, NODE(Device), Index));
}

uacpi_status
uacpi_suspend_gpe(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlSuspendEvent(Events, NODE(Device), Index, 1));
}

uacpi_status
uacpi_resume_gpe(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlSuspendEvent(Events, NODE(Device), Index, 0));
}

uacpi_status
uacpi_finish_handling_gpe(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlFinishEvent(Events, NODE(Device), Index));
}

uacpi_status
uacpi_mask_gpe(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlMaskEvent(Events, NODE(Device), Index, 1));
}

uacpi_status
uacpi_unmask_gpe(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlMaskEvent(Events, NODE(Device), Index, 0));
}

uacpi_status
uacpi_enable_gpe_for_wake(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlEnableWakeEvent(Events, NODE(Device), Index, 1));
}

uacpi_status
uacpi_disable_gpe_for_wake(uacpi_namespace_node *Device, uacpi_u16 Index)
{
    return Translate(AmlEnableWakeEvent(Events, NODE(Device), Index, 0));
}

uacpi_status
uacpi_disable_all_gpes(void)
{
    return Translate(AmlDisableAllEvents(Events));
}

uacpi_status
uacpi_enable_all_runtime_gpes(void)
{
    return Translate(AmlEnableAllEvents(Events, 0));
}

uacpi_status
uacpi_enable_all_wake_gpes(void)
{
    return Translate(AmlEnableAllEvents(Events, 1));
}

uacpi_status
uacpi_uninstall_fixed_event_handler(uacpi_fixed_event Event)
{
    return Translate(AmlRemoveFixedEvent(Events, Event - 1u));
}

uacpi_status
uacpi_enable_fixed_event(uacpi_fixed_event Event)
{
    return Translate(AmlEnableFixedEvent(Events, Event - 1u, 1));
}

uacpi_status
uacpi_disable_fixed_event(uacpi_fixed_event Event)
{
    return Translate(AmlEnableFixedEvent(Events, Event - 1u, 0));
}

uacpi_status
uacpi_clear_fixed_event(uacpi_fixed_event Event)
{
    return Translate(AmlClearFixedEvent(Events, Event - 1u));
}

uacpi_status
uacpi_finalize_gpe_initialization(void)
{
    AmlFinalizeEvents(Events);
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_install_fixed_event_handler(uacpi_fixed_event Event, uacpi_interrupt_handler Handler, uacpi_handle Context)
{
    return Translate(AmlInstallFixedEvent(Events, Event - 1u, Handler, Context));
}

uacpi_status
uacpi_fixed_event_info(uacpi_fixed_event Event, uacpi_event_info *Information)
{
    unsigned Value = 0;
    AML_EVENT_STATUS Status = AmlQueryFixedEvent(Events, Event - 1u, &Value);

    *Information = Value;
    return Translate(Status);
}

uacpi_status
uacpi_gpe_info(uacpi_namespace_node *Device, uacpi_u16 Index, uacpi_event_info *Information)
{
    unsigned Value = 0;
    AML_EVENT_STATUS Status = AmlQueryEvent(Events, NODE(Device), Index, &Value);

    *Information = Value;
    return Translate(Status);
}

static uacpi_status
InstallGpe(uacpi_namespace_node *Device, uacpi_u16 Index, uacpi_gpe_triggering Trigger, uacpi_gpe_handler Handler, void *Context, int Raw)
{
    return Translate(AmlInstallEvent(Events, NODE(Device), Index, (AML_EVENT_TRIGGER)Trigger, Raw,
                                     (AML_GPE_HANDLER)(void (*)(void))Handler, Context));
}

uacpi_status
uacpi_install_gpe_handler(uacpi_namespace_node *Device, uacpi_u16 Index, uacpi_gpe_triggering Trigger, uacpi_gpe_handler Handler, uacpi_handle Context)
{
    return InstallGpe(Device, Index, Trigger, Handler, Context, 0);
}

uacpi_status
uacpi_install_gpe_handler_raw(uacpi_namespace_node *Device, uacpi_u16 Index, uacpi_gpe_triggering Trigger, uacpi_gpe_handler Handler, uacpi_handle Context)
{
    return InstallGpe(Device, Index, Trigger, Handler, Context, 1);
}

uacpi_status
uacpi_uninstall_gpe_handler(uacpi_namespace_node *Device, uacpi_u16 Index, uacpi_gpe_handler Handler)
{
    return Translate(AmlRemoveEvent(Events, NODE(Device), Index, (AML_GPE_HANDLER)(void (*)(void))Handler));
}

uacpi_status
uacpi_setup_gpe_for_wake(uacpi_namespace_node *Device, uacpi_u16 Index, uacpi_namespace_node *Wake)
{
    return Translate(AmlSetupWakeEvent(Events, NODE(Device), Index, NODE(Wake)));
}

uacpi_status
uacpi_install_gpe_block(uacpi_namespace_node *Device, uacpi_u64 Address, uacpi_address_space Space, uacpi_u16 Registers, uacpi_u32 Vector)
{
    return Translate(AmlAddEventBlock(Events, NODE(Device), Space, Address, Registers, Vector));
}

uacpi_status
uacpi_uninstall_gpe_block(uacpi_namespace_node *Device)
{
    return Translate(AmlRemoveEventBlock(Events, NODE(Device)));
}

uacpi_status
uacpi_wake_from_sleep_state(uacpi_sleep_state State)
{
    uacpi_status Status = Translate(AmlResumeEvents(Events));
    uacpi_object *Argument = uacpi_object_create_integer(State);

    (void)uacpi_eval(NULL, "\\_WAK", &(uacpi_object_array){&Argument, 1}, NULL);
    uacpi_object_unref(Argument);
    return Status;
}

uacpi_status
uacpi_prepare_for_sleep_state(uacpi_sleep_state State)
{
    uacpi_object *Argument = uacpi_object_create_integer(State);
    uacpi_status Status = uacpi_eval(NULL, "\\_PTS", &(uacpi_object_array){&Argument, 1}, NULL);

    uacpi_object_unref(Argument);
    return Status == UACPI_STATUS_NOT_FOUND ? UACPI_STATUS_OK : Status;
}

uacpi_status
uacpi_acquire_global_lock(uacpi_u16 Timeout, uacpi_u32 *Sequence)
{
    return Translate(AmlAcquireGlobalLock(Events, Timeout, Sequence));
}

uacpi_status
uacpi_release_global_lock(uacpi_u32 Sequence)
{
    return Translate(AmlReleaseGlobalLock(Events, Sequence));
}

uacpi_status
uacpi_get_resource_from_buffer(uacpi_data_view View, uacpi_resource **Result)
{
    const uint8_t *Data = View.const_bytes;
    uacpi_resource *Resource;
    unsigned Source;
    char *Text;

    if (View.length < 24 || (Data[0] != 0x8c && (Data[0] != 0x8e || Data[5] != 1)))
        return UACPI_STATUS_UNIMPLEMENTED;
    Source = Data[0] == 0x8c ? AmlWord(Data + 17) : 12u + AmlWord(Data + 10);
    if (Source >= View.length || !memchr(Data + Source, 0, View.length - Source))
        return UACPI_STATUS_AML_INVALID_RESOURCE;
    Resource = calloc(1, sizeof(*Resource));
    Text = strdup((const char *)Data + Source);
    ASSERT(Resource != NULL && Text != NULL);
    if (Data[0] == 0x8c)
    {
        Resource->type = UACPI_RESOURCE_TYPE_GPIO_CONNECTION;
        Resource->gpio_connection.source.string = Text;
    }
    else
    {
        Resource->type = UACPI_RESOURCE_TYPE_SERIAL_I2C_CONNECTION;
        Resource->i2c_connection.common.source.string = Text;
    }
    *Result = Resource;
    return UACPI_STATUS_OK;
}

void
uacpi_free_resource(uacpi_resource *Resource)
{
    if (!Resource)
        return;
    free((void *)(Resource->type == UACPI_RESOURCE_TYPE_GPIO_CONNECTION ? Resource->gpio_connection.source.string :
                  Resource->i2c_connection.common.source.string));
    free(Resource);
}

void
uacpi_state_reset(void)
{
    HANDLER *Handler;

    if (!Permanent.Data)
        return;
    if (Events)
        AmlStopEvents(Events);
    Events = NULL;
    while (Regions)
        DetachRegion(NULL, Regions->Node);
    while ((Handler = AllHandlers) != NULL)
    {
        AllHandlers = Handler->Free;
        free(Handler);
    }
    Handlers = NULL;
    AmlReclaimTables(&AmlTables);
    AmlFreeValues(&AmlTables);
    free(Permanent.Data);
    memset(&Permanent, 0, sizeof(Permanent));
    Root = NULL;
    uacpi_kernel_free_semaphore(GlobalSignal);
    uacpi_kernel_free_spinlock(Spinlock);
    pthread_mutex_destroy(&Configuration);
    uacpi_kernel_deinitialize();
}

const uacpi_char *
uacpi_status_to_string(uacpi_status Status)
{
    static char Text[32];
    if (Status == UACPI_STATUS_OK)
        return "no error";
    snprintf(Text, sizeof(Text), "status 0x%x", (unsigned)Status);
    return Text;
}

const uacpi_char *
uacpi_address_space_to_string(uacpi_address_space Space)
{
    static char Text[32];
    snprintf(Text, sizeof(Text), "address space 0x%x", (unsigned)Space);
    return Text;
}

void
uacpi_context_set_log_level(uacpi_log_level Level)
{
    (void)Level;
}

void
uacpi_context_set_loop_timeout(uacpi_u32 Seconds)
{
    (void)Seconds;
}

static int VistaRemoved;

uacpi_status
uacpi_install_interface(const uacpi_char *Name, uacpi_interface_kind Kind)
{
    (void)Name;
    (void)Kind;
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_uninstall_interface(const uacpi_char *Name)
{
    (void)Name;
    return VistaRemoved++ ? UACPI_STATUS_NOT_FOUND : UACPI_STATUS_OK;
}

uacpi_status
uacpi_enable_host_interface(uacpi_host_interface Interface)
{
    (void)Interface;
    return UACPI_STATUS_OK;
}

uacpi_status
uacpi_namespace_for_each_child_simple(uacpi_namespace_node *Parent, uacpi_iteration_callback Callback, void *Context)
{
    (void)Parent;
    (void)Callback;
    (void)Context;
    return UACPI_STATUS_UNIMPLEMENTED;
}

uacpi_status
uacpi_get_namespace_node_info(uacpi_namespace_node *Node, uacpi_namespace_node_info **Result)
{
    (void)Node;
    (void)Result;
    return UACPI_STATUS_UNIMPLEMENTED;
}

void
uacpi_free_namespace_node_info(uacpi_namespace_node_info *Information)
{
    (void)Information;
}

uacpi_status
uacpi_get_current_resources(uacpi_namespace_node *Node, uacpi_resources **Result)
{
    (void)Node;
    (void)Result;
    return UACPI_STATUS_UNIMPLEMENTED;
}

uacpi_status
uacpi_get_possible_resources(uacpi_namespace_node *Node, uacpi_resources **Result)
{
    (void)Node;
    (void)Result;
    return UACPI_STATUS_UNIMPLEMENTED;
}

void
uacpi_free_resources(uacpi_resources *Resources)
{
    (void)Resources;
}

void
run_resource_tests(void)
{
    fprintf(stderr, "The conversion to uACPI's own resource structures is not part of LiberNT\n");
    exit(1);
}
