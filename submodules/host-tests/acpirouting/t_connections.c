/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise firmware connections and notifications in the NTOS AML interpreter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <hostcheck.h>
#include <stdio.h>
#include <string.h>
#include "forward_connection_aml.h"
#include "gpio_events_aml.h"

unsigned int HostChecks, HostCheckFailures;
static uint64_t Heap[16384];
static size_t Used;
static AML_CONTEXT Context;
static AML_NODE *Controller;
static unsigned Transfers, Notifications;
static int Reject;

static void *
Allocate(void *Unused, size_t Size)
{
    size_t Offset = Used;
    (void)Unused;
    if (Size > sizeof(Heap) - Offset)
        return NULL;
    Used += (Size + 7) & ~(size_t)7;
    return (uint8_t *)Heap + Offset;
}

typedef void VOID, *PVOID;
typedef uint8_t *PUCHAR;
typedef uint64_t ULONG64, ULONGLONG;
typedef unsigned ULONG, BOOLEAN;
typedef const char *PCSTR;
typedef char CHAR;
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;
#define ACPI_OPREGION_REGION_SPACE_EC 3
#define ANYSIZE_ARRAY 1
#define MAXULONG UINT32_MAX
#define FIELD_OFFSET(t,m) offsetof(t,m)
#define ExAllocatePoolWithTag(pool,bytes,tag) (FailAllocation ? NULL : malloc(bytes))
#define ExFreePoolWithTag(ptr,tag) free(ptr)
static int FailAllocation;
#include "power_set.h"
enum { FALSE, TRUE, BusRelations };
static unsigned Invalidations, Sent;
static uint64_t SentCode;
#define IoInvalidateDeviceRelations(device,type) (++Invalidations)
typedef int32_t NTSTATUS;
#include <psdk/ntstatus.h>
typedef ULONG64 *PULONG64;
typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef size_t SIZE_T;
typedef void (*PINTERFACE_REFERENCE)(PVOID), (*PINTERFACE_DEREFERENCE)(PVOID);
#define DEFINE_GUID(...)
#define NTAPI
#define _IRQL_requires_(n)
#define _In_
#define _Out_
#define _Inout_
#define _In_reads_bytes_(n)
#include <libernt/drivers/acpigpio.h>
typedef struct _BUS_DEVICE
{
    struct _BUS_DEVICE *Parent;
    AML_NODE *Node;
    PACPI_GPIO_REGION_ACCESS GpioAccess;
    PVOID GpioContext;
    struct _BUS_DEVICE *Self;
    int AmlStopping, RemoveLock;
    PVOID SerialThread;
    BOOLEAN SerialReady;
    ULONGLONG SerialEpoch;
    int Pci, Fdo, Rescan, Reported, Absent, Missing;
    PBUS_POWER_SET Power, Retiring;
    DEVICE_POWER_STATE PowerState;
    BOOLEAN PowerLost;
    struct { BOOLEAN Armed; struct _BUS_DEVICE *Source; } Wake;
} BUS_DEVICE, *PBUS_DEVICE;
static struct { PVOID OwnerThread; } LbpAmlMutex;
static AML_NODE *LbpNamespace;
static ULONG LbpSerialCalls;
static int SerialOnline, Removing, StopDuringTransfer;
static NTSTATUS SerialStatus;
static NTSTATUS LbpTransferSerial(PBUS_DEVICE, const uint8_t *, unsigned, const uint8_t *, unsigned, uint8_t *, unsigned);

#define LbpController(node) ((PBUS_DEVICE)(node)->Binding)
#define LbpSendNotify(node,code) do { HOST_CHECK(LbpAmlMutex.OwnerThread && (node) && ++Sent); SentCode = (code); } while (0)
#define LbpNotifySlot(node,code) HOST_CHECK(LbpAmlMutex.OwnerThread && (node))
#define LbpSerialAvailable(pdo) (SerialOnline && (pdo) != NULL)
#define IoAcquireRemoveLock(lock,tag) (Removing ? STATUS_DELETE_PENDING : (++*(lock), STATUS_SUCCESS))
#define IoReleaseRemoveLock(lock,tag) do { HOST_CHECK(*(lock) > 0); --*(lock); } while (0)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p, 0, n)
#define KeGetCurrentIrql() 0
#define KeReadStateMutant(m) 0
#define PASSIVE_LEVEL 0
#define LbpStopGpioWaits(d) HOST_CHECK(LbpAmlMutex.OwnerThread && (d))
#define LbpAmlOwned() (LbpAmlMutex.OwnerThread != NULL)
#define DPRINT1(...) HOST_CHECK(0)
#define ASSERT HOST_CHECK
#define PAGED_CODE() ((void)0)
#define KeGetCurrentThread() ((PVOID)&LbpAmlMutex)
#define NT_SUCCESS(s) ((s) >= 0)
#define LbpAcquireAml() do { HOST_CHECK(!LbpAmlMutex.OwnerThread); LbpAmlMutex.OwnerThread = KeGetCurrentThread(); } while (0)
#define LbpReleaseAml() do { HOST_CHECK(LbpAmlMutex.OwnerThread); LbpAmlMutex.OwnerThread = NULL; } while (0)
typedef struct { size_t Mark; } BUS_HEAP;
static void
LbpOpenContext(AML_CONTEXT *Interpreter, BUS_HEAP *Arena)
{
    Arena->Mark = Used;
    *Interpreter = (AML_CONTEXT){0};
    Interpreter->Allocate = Context.Allocate;
    Interpreter->Root = Context.Root;
    Interpreter->Gpio = Context.Gpio;
    Interpreter->Serial = Context.Serial;
    Interpreter->Notify = Context.Notify;
}
#define LbpFreeHeap(h) do { Used = (h)->Mark; } while (0)
#define LbpAwaitPower() FALSE
#define KeSetEvent(event,increment,wait) HOST_CHECK(LbpAmlMutex.OwnerThread != NULL)
#include "gpio_binding.h"

static NTSTATUS
Gpio(PVOID Node, BOOLEAN Write, const uint8_t *Data, unsigned Size, unsigned Index, unsigned Count, ULONG64 *Bits)
{
    HOST_CHECK(Node == Controller);
    HOST_CHECK(Size >= 25 && Data[0] == 0x8c && Data[4] == 1 && Size == 3u + Data[1]);
    HOST_CHECK(Count == 1 && Index < 2 && !Write);
    ++Transfers;
    *Bits = Data[23 + 2 * Index] & 1;
    return Reject ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static int
Notify(AML_CONTEXT *Interpreter, AML_NODE *Node, uint64_t Code)
{
    HOST_CHECK(Interpreter->Root == Context.Root);
    HOST_CHECK(Node == AmlPath(Context.Root, "\\_SB.LID", 8));
    HOST_CHECK(Code == 0x80);
    ++Notifications;
    return !Reject;
}

static int
Run(const char *Name, uint64_t Expected)
{
    AML_VALUE Value = {0};
    int Success;

    LbpAcquireAml();
    Success = AmlEvaluate(&Context, AmlChild(Controller, Name), NULL, 0, &Value);
    LbpReleaseAml();

    HOST_CHECK(!Context.Depth);
    return Success && Value.Kind == AmlInteger && Value.Number == Expected;
}

static void
TestConnections(void)
{
    /* The handler must be usable from inside both _REG calls. */
    static const uint8_t ReadOnRegistration[] = {
        0x10,24,0x5c,0x2e,'_','S','B','_','G','P','I','O',
        20,12,'_','R','E','G',2,0x70,'L','I','D','S',0x60
    };
    static const char *Names[] = {"RBKW", "RLID", "RLI2", "RAIR"};
    BUS_DEVICE Device = {0};
    AML_NODE *Template;
    uint8_t *Data;
    unsigned I;
    int Loaded = AmlLoad(&Context, ForwardConnectionAml + 36, sizeof(ForwardConnectionAml) - 36);

    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Controller = AmlPath(Context.Root, "\\_SB.GPIO", 9);
    HOST_CHECK(Controller != NULL);
    if (!Controller)
        return;
    Context.Gpio = LbpGpioAccess;
    Device.Node = Controller;
    Controller->Binding = &Device;
    HOST_CHECK(!Run("RLID", 1) && !Transfers);
    HOST_CHECK(LbpGpioConnect(&Device, NULL, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_SUCCESS);
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, NULL) == STATUS_OBJECT_NAME_COLLISION);
    for (I = 0; I < 4; ++I)
        HOST_CHECK_MSG(Run(Names[I], I == 1), "%s", Names[I]);
    HOST_CHECK(!Run("RMIS", 0) && Transfers == 4);
    Reject = 1;
    HOST_CHECK(!Run("RLID", 1) && Transfers == 5);
    Reject = 0;
    Template = AmlPath(Context.Root, "\\_SB.LID.GMOD", 13);
    HOST_CHECK(Template && Template->Value.Kind == AmlBuffer);
    if (!Template || Template->Value.Kind != AmlBuffer)
        return;
    Data = Template->Value.Bytes;
    for (I = 0; I < 37; ++I)
    {
        Template->Value.Size = I;
        HOST_CHECK(!Run("RLID", 1) && Transfers == 5);
    }
    Template->Value.Size = 39;
    Data[14] = 28;
    HOST_CHECK(!Run("RLID", 1) && Transfers == 5);
    Data[14] = 23;
    Data[17] = 25;
    HOST_CHECK(!Run("RLI2", 0) && Transfers == 5);
    Data[17] = 27;
    HOST_CHECK(Run("RLID", 1) && Transfers == 6);
    LbpGpioDisconnect(&Device);
    HOST_CHECK(!Run("RLID", 1) && Transfers == 6);
    HOST_CHECK(AmlLoad(&Context, ReadOnRegistration, sizeof(ReadOnRegistration)));
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_SUCCESS);
    HOST_CHECK(Transfers == 7);
    LbpDetachNode(&Device);
    HOST_CHECK(!Controller->Binding && !Device.GpioAccess && !Device.GpioContext);
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(!Run("RLID", 1) && Transfers == 8);
}

static void
TestRegistration(void)
{
    /* Two regions share one _REG. Record both arguments and count calls. */
    static const uint8_t Table[] = {
        0x5b,0x82,0x42,4,'G','P','I','0',
        0x5b,0x80,'R','E','G','0',8,0,1, 0x5b,0x80,'R','E','G','1',8,0,1,
        8,'C','N','T','0',0, 8,'S','P','A','C',0, 8,'A','V','A','I',0,
        20,23,'_','R','E','G',2,0x75,'C','N','T','0',
        0x70,0x68,'S','P','A','C',0x70,0x69,'A','V','A','I'
    };
    BUS_DEVICE Device = {0};
    int Loaded = AmlLoad(&Context, Table, sizeof(Table));

    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Controller = AmlChild(Context.Root, "GPI0");
    HOST_CHECK(Controller != NULL);
    if (!Controller)
        return;
    Controller->Binding = &Device;
    Device.Node = Controller;
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_SUCCESS);
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, NULL) == STATUS_OBJECT_NAME_COLLISION);
    HOST_CHECK(Run("CNT0", 1) && Run("SPAC", 8) && Run("AVAI", 1));
    LbpGpioDisconnect(&Device);
    LbpGpioDisconnect(&Device);
    HOST_CHECK(Run("CNT0", 2) && Run("SPAC", 8) && Run("AVAI", 0));
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_SUCCESS);
    LbpDetachNode(&Device);
    LbpGpioDisconnect(&Device);
    HOST_CHECK(Run("CNT0", 4) && Run("AVAI", 0));
    HOST_CHECK(!Device.Node && !Controller->Binding);
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_NO_SUCH_DEVICE);
    Controller->Binding = &Device;
    Device.Node = Controller;
    AmlChild(Controller, "_REG")->Flags = 0;
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(!Device.GpioAccess && !Device.GpioContext);
}

static void
TestEvents(void)
{
    static const USHORT Pins[] = {0x59, 0x23, 0x10, 0x77, 0x1234};
    static const USHORT Modes[] = {5, 2, 1, 1, 3};
    BUS_DEVICE Device = {0};
    PACPI_GPIO_EVENT Event, Next;
    unsigned I;
    AML_NODE *Aei;
    AML_VALUE Saved;
    uint8_t Descriptor[128];
    AML_VALUE Value;
    int Loaded = AmlLoad(&Context, GpioEventsAml + 36, sizeof(GpioEventsAml) - 36);

    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Controller = AmlPath(Context.Root, "\\_SB.GPIO", 9);
    HOST_CHECK(Controller != NULL);
    Context.Notify = Notify;
    Controller->Binding = &Device;
    Device.Node = Controller;
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_SUCCESS);
    HOST_CHECK(LbpQueryGpioEvents(&Device, 65536, &Event) == STATUS_SUCCESS);
    for (I = 0; Event; Event = Next, ++I)
    {
        Next = Event->Next;
        HOST_CHECK(I < 5 && Event->Pin == Pins[I] && (Event->InterruptFlags & 7) == Modes[I]);
        HOST_CHECK(!Event->DebounceTimeout && !Event->VendorDataLength);
        HOST_CHECK(LbpDispatchGpioEvent(&Device, Event->Pin, Event->InterruptFlags & 1) == STATUS_SUCCESS);
        HOST_CHECK(!Device.RemoveLock);
        free(Event);
    }
    HOST_CHECK(I == 5 && Run("LV23", 1) && Run("EV10", 1));
    HOST_CHECK(Run("EVTN", 2) && Run("EVTP", 0x1234) && Run("LV77", 0));
    HOST_CHECK(Run("LIDB", 1) && Run("EV59", 1) && Notifications == 1);
    Reject = 1;
    HOST_CHECK(LbpDispatchGpioEvent(&Device, 0x59, TRUE) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(!Context.Depth && Notifications == 2);
    Reject = 0;
    HOST_CHECK(LbpQueryGpioEvents(&Device, 0x11, &Event) == STATUS_SUCCESS);
    HOST_CHECK(Event && Event->Pin == 0x10 && !Event->Next && Event->PullConfiguration == 2);
    free(Event);
    FailAllocation = 1;
    HOST_CHECK(LbpQueryGpioEvents(&Device, 256, &Event) == STATUS_INSUFFICIENT_RESOURCES && !Event);
    FailAllocation = 0;
    Aei = AmlChild(Controller, "_AEI");
    Saved = Aei->Value;
    HOST_CHECK(AmlEvaluate(&Context, Aei, NULL, 0, &Value) && Value.Kind == AmlBuffer);
    I = 3 + Value.Bytes[1];
    HOST_CHECK(I < 60 && Value.Size > 2 * I);
    memcpy(Descriptor, Value.Bytes, I);
    memcpy(Descriptor + I, Value.Bytes, I);
    Descriptor[2 * I] = 0x79;
    Descriptor[2 * I + 1] = 0;
    Aei->Value.Kind = AmlBuffer;
    Aei->Value.Size = 2 * I + 2;
    Aei->Value.Bytes = Descriptor;
    HOST_CHECK(LbpQueryGpioEvents(&Device, 256, &Event) == STATUS_SUCCESS);
    HOST_CHECK(Event && !Event->Next && Event->Pin == 0x59);
    free(Event);
    --Aei->Value.Size;
    HOST_CHECK(LbpQueryGpioEvents(&Device, 256, &Event) == STATUS_ACPI_INVALID_DATA && !Event);
    ++Aei->Value.Size;
    Descriptor[I + 17] = 22;
    HOST_CHECK(LbpQueryGpioEvents(&Device, 256, &Event) == STATUS_ACPI_INVALID_DATA && !Event);
    Descriptor[I + 17] = Descriptor[17];
    Descriptor[I + 21] = 1;
    HOST_CHECK(LbpQueryGpioEvents(&Device, 256, &Event) == STATUS_ACPI_INVALID_DATA && !Event);
    Aei->Value = Saved;
    Device.AmlStopping = 1;
    HOST_CHECK(LbpQueryGpioEvents(&Device, 256, &Event) == STATUS_NO_SUCH_DEVICE && !Event);
    HOST_CHECK(LbpDispatchGpioEvent(&Device, 0x59, TRUE) == STATUS_NO_SUCH_DEVICE);
    Device.AmlStopping = 0;
    Removing = 1;
    HOST_CHECK(LbpDispatchGpioEvent(&Device, 0x59, TRUE) == STATUS_DELETE_PENDING);
    Removing = 0;
    LbpGpioDisconnect(&Device);
    HOST_CHECK(LbpDispatchGpioEvent(&Device, 0x59, TRUE) == STATUS_NO_SUCH_DEVICE && Notifications == 2);
    LbpDetachNode(&Device);
    Device.Node = AmlPath(Context.Root, "\\_SB.GPI2", 9);
    Device.Node->Binding = &Device;
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_SUCCESS);
    HOST_CHECK(LbpQueryGpioEvents(&Device, 256, &Event) == STATUS_SUCCESS && !Event);
    HOST_CHECK(LbpDispatchGpioEvent(&Device, 5, TRUE) == STATUS_OBJECT_NAME_NOT_FOUND);
    LbpGpioDisconnect(&Device);
    HOST_CHECK(!Device.RemoveLock && !LbpAmlMutex.OwnerThread);
}

static void
TestDeviceCheck(void)
{
    static const uint8_t Table[] = {
        0x5b,0x82,14,'G','P','I','0',0x5b,0x80,'R','E','G','0',8,0,1,
        0x5b,0x84,20,'P','W','R','0',0,0,0,8,'_','D','E','P',0x12,6,1,'G','P','I','0',
        0x5b,0x82,23,'D','E','V','0',8,'_','S','T','A',1,8,'_','P','R','0',0x12,6,1,'P','W','R','0',
        0x14,12,'N','O','T','E',1,0x86,'D','E','V','0',0x68
    };
    AML_VALUE Arg = {AmlInteger, 0, {1}}, Result;
    BUS_DEVICE Bus = {0}, Device = {0};
    AML_NODE *Child;
    int Loaded = AmlLoad(&Context, Table, sizeof(Table));

    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Controller = AmlChild(Context.Root, "GPI0");
    Child = AmlChild(Context.Root, "DEV0");
    Context.Notify = LbpNotify;
    Bus.Node = Context.Root;
    Bus.Fdo = 1;
    Bus.Node->Binding = &Bus;
    LbpAcquireAml();
    HOST_CHECK(!LbpPresent(&Context, Child));
    Device.Node = Controller;
    Device.Parent = &Bus;
    Controller->Binding = &Device;
    HOST_CHECK(!LbpPresent(&Context, Child));
    LbpReleaseAml();
    HOST_CHECK(LbpGpioConnect(&Device, Gpio, Controller) == STATUS_SUCCESS);
    LbpAcquireAml();
    HOST_CHECK(Invalidations == 1 && Bus.Rescan);
    HOST_CHECK(LbpPresent(&Context, Child));
    Bus.Rescan = 0;
    AmlChild(Child, "_STA")->Value.Number = 0;
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "NOTE"), &Arg, 1, &Result));
    HOST_CHECK(!LbpPresent(&Context, Child) && Invalidations == 2 && Bus.Rescan);
    HOST_CHECK(Sent == 1 && SentCode == 1);
    Arg.Number = 0x80;
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "NOTE"), &Arg, 1, &Result));
    HOST_CHECK(Sent == 2 && SentCode == 0x80 && Invalidations == 2);
    Arg.Number = 0;
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "NOTE"), &Arg, 1, &Result));
    HOST_CHECK(Invalidations == 2);
    AmlChild(Child, "_STA")->Value.Number = 1;
    Bus.Rescan = 0;
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "NOTE"), &Arg, 1, &Result));
    HOST_CHECK(LbpPresent(&Context, Child) && Invalidations == 3);
    LbpReleaseAml();
    LbpGpioDisconnect(&Device);
    LbpAcquireAml();
    HOST_CHECK(!LbpPresent(&Context, Child));
    LbpReleaseAml();
    LbpDetachNode(&Device);
    Bus.Rescan = 0;
    LbpGpioDisconnect(&Device);
    HOST_CHECK(!Bus.Rescan && Invalidations == 3);
    LbpDetachNode(&Bus);
    LbpAcquireAml();
    HOST_CHECK(AmlEvaluate(&Context, AmlChild(Context.Root, "NOTE"), &Arg, 1, &Result));
    HOST_CHECK(Invalidations == 3);
    LbpReleaseAml();
}

static NTSTATUS
LbpTransferSerial(PBUS_DEVICE Device, const uint8_t *Data, unsigned Size, const uint8_t *Output, unsigned Out, uint8_t *Input, unsigned In)
{
    uint8_t *Original = AmlChild(Controller, "ACC1")->Value.Bytes;

    HOST_CHECK(Device == Controller->Binding && Device->RemoveLock == 1);
    HOST_CHECK(!LbpAmlMutex.OwnerThread && LbpSerialCalls == 1);
    HOST_CHECK(Data != Original && Size == 28 && Data[16] == 0x4a);
    HOST_CHECK(In == 4 && Out == 1 && Output[0] == 0x54);
    ++Transfers;
    memset(Input, 0x66, In);
    if (StopDuringTransfer)
    {
        LbpAcquireAml();
        Original[16] = 0x24;
        LbpUpdateSerial(Device, FALSE);
        LbpUpdateSerial(Device, TRUE);
        HOST_CHECK(Data[16] == 0x4a);
        Original[16] = 0x4a;
        LbpReleaseAml();
    }
    return SerialStatus;
}

static void
TestSerial(const char *FileName)
{
    static const struct { NTSTATUS Status; uint8_t Expected; } Cases[] = {
        {STATUS_SUCCESS, 0}, {STATUS_NO_SUCH_DEVICE, 0x10}, {STATUS_DEVICE_PROTOCOL_ERROR, 0x11},
        {STATUS_IO_TIMEOUT, 0x18}, {STATUS_NOT_SUPPORTED, 0x19}, {STATUS_DEVICE_BUSY, 0x1a},
        {STATUS_INSUFFICIENT_RESOURCES, 7}
    };
    uint8_t Table[4096];
    FILE *File = fopen(FileName, "rb");
    size_t I, Size;
    AML_VALUE Result;
    AML_NODE *Child, *Method;
    BUS_DEVICE Provider = {0};

    HOST_CHECK(File != NULL);
    if (!File)
        return;
    Size = fread(Table, 1, sizeof(Table), File);
    fclose(File);
    HOST_CHECK(Size > 36 && AmlLoad(&Context, Table + 36, Size - 36));
    Controller = AmlPath(Context.Root, "\\_SB.I2C1", 9);
    Child = AmlPath(Context.Root, "\\_SB.CHLD", 9);
    HOST_CHECK(Controller && Child);
    if (!Controller || !Child)
        return;
    LbpAcquireAml();
    HOST_CHECK(!LbpPresent(&Context, Child));
    Provider.Node = Controller;
    Provider.Self = &Provider;
    Controller->Binding = &Provider;
    HOST_CHECK(!LbpPresent(&Context, Child));
    Context.Serial = LbpSerialAccess;
    Method = AmlChild(Controller, "AREV");
    HOST_CHECK(!AmlEvaluate(&Context, Method, NULL, 0, &Result));
    SerialOnline = 1;
    Removing = 1;
    LbpRefreshSerial(Context.Root);
    HOST_CHECK(!Provider.SerialReady && !Provider.RemoveLock);
    Removing = 0;
    LbpRefreshSerial(Context.Root);
    LbpRefreshSerial(Context.Root);
    HOST_CHECK(Provider.SerialReady && !Provider.RemoveLock && !Provider.SerialThread);
    HOST_CHECK(LbpPresent(&Context, Child));
    HOST_CHECK(AmlChild(Controller, "CNT0")->Value.Number == 1 && AmlChild(Controller, "STAT")->Value.Number == 1);
    for (I = 0; I < sizeof(Cases) / sizeof(*Cases); ++I)
    {
        SerialStatus = Cases[I].Status;
        HOST_CHECK(AmlEvaluate(&Context, Method, NULL, 0, &Result));
        HOST_CHECK(Result.Kind == AmlBuffer && Result.Size == 6 && Result.Bytes[0] == Cases[I].Expected);
        HOST_CHECK(Result.Kind == AmlBuffer && Result.Bytes[2] == (Cases[I].Expected ? 0 : 0x66));
        HOST_CHECK(!Provider.RemoveLock && !LbpSerialCalls && LbpAmlMutex.OwnerThread && Transfers == I + 1);
    }
    SerialStatus = STATUS_SUCCESS;
    StopDuringTransfer = 1;
    HOST_CHECK(AmlEvaluate(&Context, Method, NULL, 0, &Result));
    HOST_CHECK(Result.Kind == AmlBuffer && Result.Bytes[0] == 0x10 && !Result.Bytes[2]);
    HOST_CHECK(Provider.SerialReady && !Provider.RemoveLock && !LbpSerialCalls);
    HOST_CHECK(AmlChild(Controller, "CNT0")->Value.Number == 3);
    SerialOnline = 0;
    LbpRefreshSerial(Context.Root);
    LbpRefreshSerial(Context.Root);
    HOST_CHECK(!LbpPresent(&Context, Child));
    HOST_CHECK(AmlChild(Controller, "CNT0")->Value.Number == 4 && !AmlChild(Controller, "STAT")->Value.Number);
    HOST_CHECK(!AmlEvaluate(&Context, Method, NULL, 0, &Result));
    HOST_CHECK(!Provider.SerialReady && !Provider.SerialThread && !Provider.RemoveLock);
    SerialOnline = 1;
    Method = AmlChild(Controller, "_REG");
    {
        static uint8_t Failure[] = {0x75, 'C','N','T','0', 0x70, 'B','A','D','0', 0x60};
        AML_VALUE Saved = Method->Value;

        Method->Value.Bytes = Failure;
        Method->Value.Size = sizeof(Failure);
        LbpRefreshSerial(Context.Root);
        HOST_CHECK(AmlChild(Controller, "CNT0")->Value.Number == 5 && !Provider.SerialReady);
        HOST_CHECK(!Provider.SerialThread && !Provider.RemoveLock);
        Method->Value = Saved;
    }
    AmlChild(Controller, "_REG")->Flags = 0;
    LbpRefreshSerial(Context.Root);
    HOST_CHECK(!Provider.SerialReady && !Provider.SerialThread && !Provider.RemoveLock);
    LbpReleaseAml();
}

static unsigned Pin;
static PBUS_DEVICE Contender;

static NTSTATUS
PowerAccess(PVOID Node, BOOLEAN Write, const uint8_t *Data, unsigned Size, unsigned Index, unsigned Count, ULONG64 *Bits)
{
    HOST_CHECK(Node == Controller && Write);
    HOST_CHECK(Index == 0 && Count == 1 && Size == 37 && Data[23] == 0x59);
    ++Transfers;
    if (Reject)
        return STATUS_UNSUCCESSFUL;
    if (Contender)
    {
        PBUS_DEVICE Other = Contender;
        AML_CONTEXT Peer;
        BUS_HEAP Heap;
        struct _AML_FRAME *Frame = Context.Frame;
        unsigned Depth = Context.Depth;
        uint32_t Budget = Context.Budget;

        Contender = NULL;
        HOST_CHECK(Frame && Depth);
        LbpOpenContext(&Peer, &Heap);
        HOST_CHECK(!Peer.Frame && !Peer.Depth && !Peer.Locks && !Peer.Budget);
        HOST_CHECK(LbpChangePower(&Peer, Other, PowerDeviceD0, FALSE) == STATUS_DEVICE_BUSY);
        LbpFreeHeap(&Heap);
        HOST_CHECK(Context.Frame == Frame && Context.Depth == Depth && Context.Budget == Budget);
        HOST_CHECK(!Other->Power && !Other->Retiring && Other->PowerState == PowerDeviceUnspecified);
    }
    Pin = (unsigned)*Bits;
    return STATUS_SUCCESS;
}

static void
TestPower(void)
{
    static const uint8_t Table[] = {
        0x5b,0x84,56,'P','W','R','0',0,1,0,
        20,23,'_','O','N','_',0,0x70,1,0x5c,0x2f,3,'_','S','B','_','G','P','I','O','L','I','D','S',
        20,23,'_','O','F','F',0,0x70,0,0x5c,0x2f,3,'_','S','B','_','G','P','I','O','L','I','D','S',
        0x5b,0x82,17,'D','E','V','0',8,'_','P','R','0',0x12,6,1,'P','W','R','0',
        0x5b,0x82,17,'D','E','V','1',8,'_','P','R','0',0x12,6,1,'P','W','R','0',
        0x5b,0x82,29,'D','E','V','2',8,'_','P','R','0',0x12,6,1,'P','W','R','0',
        20,11,'_','P','S','0',0,0xa4,'F','A','I','L'
    };
    BUS_DEVICE First = {0}, Second = {0}, Failed = {0}, Provider = {0};
    AML_NODE *Power;
    int Loaded = AmlLoad(&Context, ForwardConnectionAml + 36, sizeof(ForwardConnectionAml) - 36) &&
                 AmlLoad(&Context, Table, sizeof(Table));

    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Controller = AmlPath(Context.Root, "\\_SB.GPIO", 9);
    Power = AmlChild(Context.Root, "PWR0");
    First.Node = AmlChild(Context.Root, "DEV0");
    Second.Node = AmlChild(Context.Root, "DEV1");
    Failed.Node = AmlChild(Context.Root, "DEV2");
    HOST_CHECK(Controller && Power && First.Node && Second.Node && Failed.Node);
    if (!Controller || !Power || !First.Node || !Second.Node || !Failed.Node)
        return;
    Provider.Node = Controller;
    Controller->Binding = &Provider;
    Context.Gpio = LbpGpioAccess;
    HOST_CHECK(LbpGpioConnect(&Provider, PowerAccess, Controller) == STATUS_SUCCESS);
    LbpAcquireAml();
    FailAllocation = 1;
    HOST_CHECK(LbpChangePower(&Context, &First, PowerDeviceD0, FALSE) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Transfers && !Power->PowerUsers && !First.Power);
    FailAllocation = 0;
    Reject = 1;
    HOST_CHECK(LbpChangePower(&Context, &First, PowerDeviceD0, FALSE) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(!Pin && !Power->PowerUsers && !First.Power && Transfers == 1);
    Reject = 0;
    Contender = &Second;
    HOST_CHECK(LbpChangePower(&Context, &Failed, PowerDeviceD0, FALSE) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(!Pin && !Power->PowerUsers && !Failed.Power && !Failed.Retiring && Transfers == 3);
    HOST_CHECK(LbpChangePower(&Context, &First, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(LbpChangePower(&Context, &First, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Pin == 1 && Power->PowerUsers == 1 && Transfers == 4);
    HOST_CHECK(LbpChangePower(&Context, &Second, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Pin == 1 && Power->PowerUsers == 2 && Transfers == 4);
    HOST_CHECK(LbpChangePower(&Context, &First, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Pin == 1 && Power->PowerUsers == 1 && Transfers == 4);
    Contender = &Failed;
    Reject = 1;
    HOST_CHECK(LbpChangePower(&Context, &Second, PowerDeviceD3, FALSE) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(Pin == 1 && Power->PowerUsers == 1 && Second.Retiring && Transfers == 5);
    Reject = 0;
    HOST_CHECK(LbpChangePower(&Context, &Second, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(!Pin && !Power->PowerUsers && !Second.Retiring && Transfers == 6);
    HOST_CHECK(LbpChangePower(&Context, &First, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Pin == 1 && Power->PowerUsers == 1 && Transfers == 7);
    HOST_CHECK(LbpDropPower(&Context, &First.Power, TRUE));
    HOST_CHECK(!Pin && !Power->PowerUsers && !First.Power && Transfers == 8);
    LbpReleaseAml();
    LbpGpioDisconnect(&Provider);
}

int main(int argc, char **argv)
{
    Context.Allocate = Allocate;
    if (argc == 3 && !strcmp(argv[1], "serial"))
        TestSerial(argv[2]);
    else if (argc == 2 && !strcmp(argv[1], "gpio"))
        TestConnections();
    else if (argc == 2 && !strcmp(argv[1], "registration"))
        TestRegistration();
    else if (argc == 2 && !strcmp(argv[1], "power"))
        TestPower();
    else if (argc == 2 && !strcmp(argv[1], "check"))
        TestDeviceCheck();
    else if (argc == 2 && !strcmp(argv[1], "events"))
        TestEvents();
    else
        return 2;
    return HOST_CHECK_DONE();
}
