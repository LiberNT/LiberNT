/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI interrupt routes behind bridges, in the interrupt model the MADT describes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include "bridge_routes_aml.h"
#include <hostcheck.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef char CHAR;
typedef const char *PCSTR;
typedef uint8_t *PUCHAR;
typedef uint32_t *PULONG;
typedef int32_t LONG, NTSTATUS;
typedef size_t SIZE_T;
#define VOID void
static unsigned Warnings;
#define ASSERT HOST_CHECK
#define DPRINT1(...) (Warnings++, printf(__VA_ARGS__))
#define FIXTURE_CONTEXT
#include "pci_fixture.h"

typedef struct { ULONG Signature, Length; UCHAR Rest[28]; } DESCRIPTION_HEADER, *PDESCRIPTION_HEADER;
typedef struct
{
    ULONG Segment;
    UCHAR Bus, Device, Pin;
    ULONG Gsi;
    UCHAR Polarity, TriggerMode;
} HAL_ACPI_PCI_ROUTE_ENTRY;

#define NTAPI
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define NT_SUCCESS(s) ((s) >= 0)
#define ReadAcquire(x) (*(x))
#define ExAllocatePoolWithTag(pool,bytes,tag) malloc(bytes)
#define ExFreePoolWithTag(p,tag) free(p)
#define KeGetCurrentThread() 1
#define APIC_SIGNATURE 0x43495041
enum { STATUS_SUCCESS, STATUS_INSUFFICIENT_RESOURCES = -1, STATUS_ACPI_INVALID_DATA = -2 };
enum { HAL_ACPI_POLARITY_HIGH, HAL_ACPI_POLARITY_LOW };
enum { HAL_ACPI_TRIGGER_EDGE, HAL_ACPI_TRIGGER_LEVEL };

unsigned int HostChecks, HostCheckFailures;
static struct { int OwnerThread; } LbpAmlMutex = {1};
static HAL_ACPI_PCI_ROUTE_ENTRY *LbpRoutes;
static LONG LbpRouteCount;
static AML_CONTEXT Namespace;
static PCI_BINDING RootDevice;
static uint64_t Pool[(size_t)32 * 1024 * 1024 / 8];
static size_t Used;
static struct { DESCRIPTION_HEADER Header; ULONG Address, Flags; UCHAR Entries[20]; } Madt = {
    {APIC_SIGNATURE, sizeof(Madt), {0}}, 0, 0, {0, 8, 0, 0, 1, 0, 0, 0, 1, 12} };

static void *
Allocate(void *Heap, size_t Size)
{
    void *Block = (uint8_t *)Pool + Used;

    Used += (Size + 15) & ~(size_t)15;
    if (Used > sizeof(Pool))
        abort();
    memset(Block, 0, Size);
    return Block;
}

static int
Access(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data)
{
    if (Node->Space == 2)
        return AccessConfig(Node, Offset, Width, Write, Data);
    if (!Write)
        *Data = 0;
    return 1;
}

static AML_NODE *PeerNumber;

static void
LbpOpenContext(AML_CONTEXT *Context, BUS_HEAP *Heap)
{
    if (PeerNumber)
    {
        AML_NODE *Node = PeerNumber;
        PeerNumber = NULL;
        HOST_CHECK(!LbpFunctionNumber(Node));
        CurrentNumberThread = &Namespace;
        HOST_CHECK(LbpFunctionNumber(Node) == 0x00080001);
        CurrentNumberThread = &AmlHolds;
    }
    *Context = Namespace;
    Context->Budget = 1000000;
    Context->Depth = Context->SerialLevel = 0;
    Context->Frame = NULL;
    Context->Locks = NULL;
    Context->Table = NULL;
}

static void LbpFreeHeap(BUS_HEAP *Heap) { }
static PVOID LbpFirmwareTable(ULONG Index) { return Index ? NULL : &Madt; }
static BOOLEAN LbpPciRoot(PBUS_DEVICE Device) { return Device == &RootDevice; }
static void HalpSetAcpiInterruptShape(ULONG Gsi, UCHAR Polarity, UCHAR Trigger) { }

static BOOLEAN LbpValue(AML_CONTEXT *Context, AML_NODE *Scope, PCSTR Name, AML_VALUE *Result);

static BOOLEAN
LbpNodeHasId(AML_CONTEXT *Context, AML_NODE *Node, const wchar_t *Id)
{
    AML_VALUE Value;

    HOST_CHECK(!wcscmp(Id, L"PNP0C0F"));
    return LbpValue(Context, Node, "_HID", &Value) &&
           ((Value.Kind == AmlInteger && Value.Number == 0x0f0cd041) || (Value.Kind == AmlString && !strcmp((char *)Value.Bytes, "PNP0C0F")));
}

#include "bridge_bus.h"
#define LbpPlanLink(Context, Node, Index, Route) FALSE
static void LbpDiscardLinks(void) { HOST_CHECK(0); }
static void LbpRememberLink(AML_NODE *Node, const AML_VALUE *Settings) { HOST_CHECK(0); }
#include "bridge_routing.h"

static BOOLEAN
Route(UCHAR Bus, UCHAR Device, UCHAR Pin, PULONG Gsi)
{
    PCI_BINDING Functions[3] = {0};
    PBUS_DEVICE Function = &Functions[0];
    UCHAR Trigger;

    Function->BusNumber = Bus;
    Function->SlotNumber.u.bits.DeviceNumber = Device;
    if (Bus == 6)
    {
        Functions[0].Bridge = &Functions[1];
        Functions[1].BusNumber = 5;
        Functions[1].SlotNumber.u.bits.DeviceNumber = 2;
        Function = &Functions[1];
    }
    if (Bus >= 5)
    {
        Function->Bridge = &Functions[2];
        Functions[2].SlotNumber.u.bits.DeviceNumber = 1;
    }
    return LbpPciRoute(&Functions[0], Pin, Gsi, &Trigger);
}

static void
Start(void)
{
    Namespace.Allocate = Allocate;
    Namespace.Access = Access;
}

static void
Read(void)
{
    AML_NODE *Root = AmlPath(Namespace.Root, "\\_SB.PCI0", 9);
    ULONG Count = 0;

    if (!Root)
        Root = AmlPath(Namespace.Root, "\\_SB.PC00", 9);
    HOST_CHECK(Root != NULL);
    if (!Root)
        return;
    Root->Binding = &RootDevice;
    HOST_CHECK(LbpReadRoutes(Namespace.Root, &LbpRoutes, &Count) == STATUS_SUCCESS);
    LbpRouteCount = (LONG)Count;
}

static void
CheckLinks(unsigned A, unsigned B, unsigned C)
{
    static const char *const Names[] = {"DISA", "DISB", "DISC", "DISD", "DISE"};
    const unsigned Expected[] = {A, B, C, 0, 0};

    for (unsigned I = 0; I < RTL_NUMBER_OF(Names); ++I)
    {
        AML_NODE *Node = AmlPath(Namespace.Root, Names[I], 4);

        HOST_CHECK(Node && Node->Value.Number == Expected[I]);
        if (Node)
            Node->Value.Number = 0;
    }
}

/* A link that no _PRT names is switched off, but only when every _PRT could be read and an APIC takes the interrupts */
static void
TestLinks(void)
{
    AML_NODE *Bad = AmlPath(Namespace.Root, "BADP", 4), *Node;
    UCHAR Type = Madt.Entries[8];
    ULONG Count = LbpRouteCount;

    HOST_CHECK(Bad != NULL);
    for (Node = Namespace.Root->Child; Node; Node = LbpNextNode(Node))
        Node->Linked = 0;
    Bad->Value.Number = 1;
    free(LbpRoutes);
    LbpRoutes = NULL;
    Read();
    HOST_CHECK(LbpRouteCount == (LONG)Count);
    CheckLinks(0, 0, 0);

    Bad->Value.Number = 0;
    Madt.Entries[8] = 0x7f;
    free(LbpRoutes);
    LbpRoutes = NULL;
    Read();
    CheckLinks(0, 0, 0);
    Madt.Entries[8] = Type;
    free(LbpRoutes);
    LbpRoutes = NULL;
    Read();
    CheckLinks(1, 0, 1);
}

static uint64_t
Evaluate(const char *Path)
{
    AML_NODE *Node = AmlPath(Namespace.Root, Path, strlen(Path));
    AML_CONTEXT Context;
    AML_VALUE Value = {0};
    BUS_HEAP Heap;

    HOST_CHECK(Node != NULL);
    LbpOpenContext(&Context, &Heap);
    HOST_CHECK(Node && AmlEvaluate(&Context, Node, NULL, 0, &Value) && Value.Kind == AmlInteger);
    return Value.Number;
}

/* Firmware reads the base of its registers from configuration space while its table loads, below a root nothing has started */
static void
TestNumbers(void)
{
    AML_NODE *Region = AmlPath(Namespace.Root, "\\_SB.PCI0.BARR", 14);

    HOST_CHECK(Region && Region->Value.Kind == AmlRegion && Region->Address == 0xfed18100);
    HOST_CHECK(AmlPath(Namespace.Root, "\\_SB.PCI0.LAST", 14) != NULL);
    HOST_CHECK(Evaluate("\\_SB.NUM0.FUNC.IDEN") == 0x12348086);
    HOST_CHECK(Evaluate("\\_SB.NUM0.SEEN") == 0x29c08086);
    HOST_CHECK(Evaluate("\\_SB.NUM1.FUNC.IDEN") == 0x15db1022);
    PeerNumber = AmlPath(Namespace.Root, "\\_SB.NUM1.FUNC._ADR", strlen("\\_SB.NUM1.FUNC._ADR"));
    HOST_CHECK(PeerNumber && LbpFunctionNumber(PeerNumber) == 0x00080001);
    HOST_CHECK(!PeerNumber);
    HOST_CHECK(!Warnings);
    HOST_CHECK(Evaluate("\\_SB.NUM2.FUNC.IDEN") == 0x29c08086);
    HOST_CHECK(Warnings == 2);
    HOST_CHECK(AmlHolds == 1 && !LbpNumbering);
    Warnings = 0;
}

static int
Replay(int Count, char **Files)
{
    static uint8_t Data[1024 * 1024];
    size_t Size;
    FILE *File;

    AddFunction(0, 0, 1, 2, 0x15d31022, PCI_BRIDGE_TYPE, 1);
    AddFunction(0, 0, 1, 3, 0x15d31022, PCI_BRIDGE_TYPE, 2);
    AddFunction(0, 0, 1, 5, 0x15d31022, PCI_BRIDGE_TYPE, 3);
    AddFunction(0, 0, 8, 1, 0x15db1022, PCI_BRIDGE_TYPE, 4);
    AddFunction(0, 0, 8, 2, 0x15dc1022, PCI_BRIDGE_TYPE, 5);
    for (int I = 0; I < Count; ++I)
    {
        File = fopen(Files[I], "rb");
        Size = File ? fread(Data, 1, sizeof(Data), File) : 0;
        if (File)
            fclose(File);
        HOST_CHECK(Size > 36);
        if (Size > 36)
        {
            uint8_t *Copy = Allocate(NULL, Size);
            memcpy(Copy, Data, Size);
            HOST_CHECK(AmlLoad(&Namespace, Copy + 36, Size - 36));
        }
    }
    Read();
    for (LONG I = 0; I < LbpRouteCount; ++I)
        printf("bus %u device %u pin %u: %u\n", LbpRoutes[I].Bus, LbpRoutes[I].Device, LbpRoutes[I].Pin, LbpRoutes[I].Gsi);
    return HOST_CHECK_DONE();
}

int
main(int argc, char **argv)
{
    ULONG Gsi = 0;
    AML_NODE *Model;

    Start();
    if (argc > 1)
        return Replay(argc - 1, argv + 1);
    AddFunction(0, 0, 8, 1, 0x15db1022, PCI_BRIDGE_TYPE, 4);
    AddFunction(0, 0, 8, 2, 0x15dc1022, PCI_DEVICE_TYPE, 0);
    AddFunction(0, 0, 0x14, 3, 0x790e1022, PCI_DEVICE_TYPE, 0);
    AddFunction(0, 0, 0, 0, 0x29c08086, PCI_DEVICE_TYPE, 0);
    AddFunction(0, 9, 0, 0, 0x12348086, PCI_DEVICE_TYPE, 0);
    memcpy(Devices[3].Data + 0x48, &(ULONG){0xfed10001}, sizeof(ULONG));
    HOST_CHECK(AmlLoad(&Namespace, BridgeRoutes + 36, sizeof(BridgeRoutes) - 36));
    TestNumbers();
    Read();
    Model = AmlPath(Namespace.Root, "PICM", 4);
    HOST_CHECK(Model && Model->Value.Number == 1);
    HOST_CHECK(Devices[2].Data[0x40] == 1);
    HOST_CHECK(!Warnings && LbpRouteCount == 4);
    HOST_CHECK(Route(0, 2, 1, &Gsi) && Gsi == 40);
    HOST_CHECK(Route(4, 0, 1, &Gsi) && Gsi == 52);
    HOST_CHECK(Route(4, 0, 4, &Gsi) && Gsi == 55);
    HOST_CHECK(!Route(4, 0, 2, &Gsi));
    HOST_CHECK(Route(5, 0, 2, &Gsi) && Gsi == 41);
    HOST_CHECK(!Route(5, 1, 2, &Gsi));
    HOST_CHECK(Route(6, 0, 4, &Gsi) && Gsi == 41);
    CheckLinks(1, 0, 1);
    TestLinks();
    Madt.Entries[8] = 0x0b;
    HOST_CHECK(LbpInterruptModel() == 4);
    Madt.Entries[8] = 0x7f;
    HOST_CHECK(LbpInterruptModel() == 0);
    Madt.Entries[1] = 0;
    HOST_CHECK(LbpInterruptModel() == 0);
    free(LbpRoutes);
    return HOST_CHECK_DONE();
}
