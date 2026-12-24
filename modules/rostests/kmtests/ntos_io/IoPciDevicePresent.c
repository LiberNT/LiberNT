/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Looking for another PCI function through the bus driver's device-present interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <initguid.h>
#include <wdmguid.h>

#define NDEBUG
#include <debug.h>

#define MAX_FUNCTIONS 64
#define USE_IDS PCI_USE_VENDEV_IDS
#define USE_CLASS PCI_USE_CLASS_SUBCLASS
#define USE_DEVICE (PCI_USE_LOCAL_BUS | PCI_USE_LOCAL_DEVICE)

typedef struct _TEST_FUNCTION
{
    PCI_DEVICE_PRESENT_INTERFACE Present;
    PCI_COMMON_HEADER Header;
    ULONG BusNumber, Device;
    USHORT SubVendorID, SubSystemID;
} TEST_FUNCTION, *PTEST_FUNCTION;

static TEST_FUNCTION Functions[MAX_FUNCTIONS];
static ULONG FunctionCount;

static
NTSTATUS
QueryInterface(
    _In_ PDEVICE_OBJECT Target,
    _In_ CONST GUID *Type,
    _In_ USHORT Size,
    _In_ USHORT Version,
    _Out_writes_bytes_(Size) PVOID Interface)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(Interface, Size);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Target, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = Type;
    Stack->Parameters.QueryInterface.Size = Size;
    Stack->Parameters.QueryInterface.Version = Version;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)Interface;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
VOID
DescribeFunction(
    _In_ PDEVICE_OBJECT Pdo)
{
    PTEST_FUNCTION Function = &Functions[FunctionCount];
    BUS_INTERFACE_STANDARD Bus;
    PDEVICE_OBJECT Top;
    ULONG Address, Length;
    NTSTATUS Status;

    if (FunctionCount == MAX_FUNCTIONS ||
        !NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyBusNumber, sizeof(Function->BusNumber), &Function->BusNumber, &Length)) ||
        !NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyAddress, sizeof(Address), &Address, &Length)))
    {
        return;
    }

    Top = IoGetAttachedDeviceReference(Pdo);
    if (NT_SUCCESS(QueryInterface(Top, &GUID_BUS_INTERFACE_STANDARD, sizeof(Bus), 1, &Bus)))
    {
        Length = Bus.GetBusData(Bus.Context, PCI_WHICHSPACE_CONFIG, &Function->Header, 0, sizeof(Function->Header));
        Bus.InterfaceDereference(Bus.Context);
        if (Length == sizeof(Function->Header))
        {
            Status = QueryInterface(Top, &GUID_PCI_DEVICE_PRESENT_INTERFACE, sizeof(Function->Present),
                                    PCI_DEVICE_PRESENT_INTERFACE_VERSION, &Function->Present);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                ok_eq_uint(Function->Present.Size, sizeof(Function->Present));
                ok_eq_uint(Function->Present.Version, PCI_DEVICE_PRESENT_INTERFACE_VERSION);
                Function->Device = Address >> 16;
                if (PCI_CONFIGURATION_TYPE(&Function->Header) == PCI_DEVICE_TYPE)
                {
                    Function->SubVendorID = Function->Header.u.type0.SubVendorID;
                    Function->SubSystemID = Function->Header.u.type0.SubSystemID;
                }
                FunctionCount++;
            }
        }
    }
    ObDereferenceObject(Top);
}

static
VOID
CollectFunctions(VOID)
{
    UNICODE_STRING PciName = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDEVICE_OBJECT *List;
    PDRIVER_OBJECT PciDriver;
    ULONG Count = 0, Index;
    NTSTATUS Status;

    FunctionCount = 0;
    Status = ObReferenceObjectByName(&PciName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&PciDriver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    IoEnumerateDeviceObjectList(PciDriver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'pDpK');
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(PciDriver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            if (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE)
                DescribeFunction(List[Index]);
            ObDereferenceObject(List[Index]);
        }
        ExFreePoolWithTag(List, 'pDpK');
    }
    ObDereferenceObject(PciDriver);
}

/* What the enumerated functions say about a well-formed question */
static
BOOLEAN
Expect(
    _In_ PTEST_FUNCTION Asker,
    _In_ PPCI_DEVICE_PRESENCE_PARAMETERS Wanted)
{
    PTEST_FUNCTION Function;
    ULONG Index;

    for (Index = 0; Index < FunctionCount; Index++)
    {
        Function = &Functions[Index];
        if ((Wanted->Flags & USE_DEVICE) && Function->BusNumber != Asker->BusNumber)
            continue;
        if ((Wanted->Flags & PCI_USE_LOCAL_DEVICE) && Function->Device != Asker->Device)
            continue;
        if ((Wanted->Flags & PCI_USE_VENDEV_IDS) &&
            (Function->Header.VendorID != Wanted->VendorID || Function->Header.DeviceID != Wanted->DeviceID))
            continue;
        if ((Wanted->Flags & PCI_USE_REVISION) && Function->Header.RevisionID != Wanted->RevisionID)
            continue;
        if ((Wanted->Flags & PCI_USE_SUBSYSTEM_IDS) &&
            (Function->SubVendorID != Wanted->SubVendorID || Function->SubSystemID != Wanted->SubSystemID))
            continue;
        if ((Wanted->Flags & PCI_USE_CLASS_SUBCLASS) &&
            (Function->Header.BaseClass != Wanted->BaseClass || Function->Header.SubClass != Wanted->SubClass))
            continue;
        if ((Wanted->Flags & PCI_USE_PROGIF) && Function->Header.ProgIf != Wanted->ProgIf)
            continue;
        return TRUE;
    }
    return FALSE;
}

static
VOID
Describe(
    _In_ PTEST_FUNCTION Function,
    _In_ ULONG Flags,
    _Out_ PPCI_DEVICE_PRESENCE_PARAMETERS Wanted)
{
    RtlZeroMemory(Wanted, sizeof(*Wanted));
    Wanted->Size = sizeof(*Wanted);
    Wanted->Flags = Flags;
    Wanted->VendorID = Function->Header.VendorID;
    Wanted->DeviceID = Function->Header.DeviceID;
    Wanted->RevisionID = Function->Header.RevisionID;
    Wanted->SubVendorID = Function->SubVendorID;
    Wanted->SubSystemID = Function->SubSystemID;
    Wanted->BaseClass = Function->Header.BaseClass;
    Wanted->SubClass = Function->Header.SubClass;
    Wanted->ProgIf = Function->Header.ProgIf;
}

static
VOID
Ask(
    _In_ PTEST_FUNCTION Asker,
    _In_ PPCI_DEVICE_PRESENCE_PARAMETERS Wanted,
    _In_ BOOLEAN Expected)
{
    BOOLEAN Found = Asker->Present.IsDevicePresentEx(Asker->Present.Context, Wanted);

    ok(Found == Expected, "flags %lx %04x:%04x rev %02x sub %04x:%04x class %02x/%02x/%02x asked from %lu:%lx: %u, expected %u\n",
       Wanted->Flags, Wanted->VendorID, Wanted->DeviceID, Wanted->RevisionID, Wanted->SubVendorID, Wanted->SubSystemID,
       Wanted->BaseClass, Wanted->SubClass, Wanted->ProgIf, Asker->BusNumber, Asker->Device, Found, Expected);
}

/* Every function, asked for by every other one, in every documented combination of flags */
static
VOID
TestMatches(VOID)
{
    static const ULONG Kinds[] =
    {
        USE_IDS, USE_IDS | PCI_USE_REVISION, USE_CLASS, USE_CLASS | PCI_USE_PROGIF, USE_IDS | USE_CLASS | PCI_USE_PROGIF
    };
    static const ULONG Scopes[] = { 0, PCI_USE_LOCAL_BUS, USE_DEVICE, PCI_USE_LOCAL_DEVICE };
    PCI_DEVICE_PRESENCE_PARAMETERS Wanted;
    ULONG Asker, Index, Kind, Scope;

    for (Asker = 0; Asker < FunctionCount; Asker++)
    {
        for (Index = 0; Index < FunctionCount; Index++)
        {
            for (Kind = 0; Kind < RTL_NUMBER_OF(Kinds); Kind++)
            {
                for (Scope = 0; Scope < RTL_NUMBER_OF(Scopes); Scope++)
                {
                    Describe(&Functions[Index], Kinds[Kind] | Scopes[Scope], &Wanted);
                    Ask(&Functions[Asker], &Wanted, Expect(&Functions[Asker], &Wanted));
                }
            }
        }
    }
}

/* One wrong value at a time */
static
VOID
TestMismatches(
    _In_ PTEST_FUNCTION Function)
{
    PCI_DEVICE_PRESENCE_PARAMETERS Wanted;

    Describe(Function, USE_IDS, &Wanted);
    Wanted.DeviceID ^= 0x5A5A;
    Ask(Function, &Wanted, FALSE);
    Describe(Function, USE_IDS | PCI_USE_REVISION, &Wanted);
    Wanted.RevisionID ^= 0x5A;
    Ask(Function, &Wanted, FALSE);
    Describe(Function, USE_CLASS, &Wanted);
    Wanted.BaseClass = 0x5A;
    Ask(Function, &Wanted, FALSE);
    Describe(Function, USE_CLASS | PCI_USE_PROGIF, &Wanted);
    Wanted.ProgIf = 0x5A;
    Ask(Function, &Wanted, FALSE);
    if (PCI_CONFIGURATION_TYPE(&Function->Header) != PCI_DEVICE_TYPE)
        return;
    Describe(Function, USE_IDS | PCI_USE_SUBSYSTEM_IDS, &Wanted);
    Ask(Function, &Wanted, TRUE);
    Wanted.SubSystemID ^= 0x5A5A;
    Ask(Function, &Wanted, FALSE);
}

/* Flags that need another one, unknown flags and a wrong size */
static
VOID
TestMalformed(
    _In_ PTEST_FUNCTION Function)
{
    static const ULONG Flags[] =
    {
        0, PCI_USE_REVISION, PCI_USE_SUBSYSTEM_IDS, PCI_USE_PROGIF, PCI_USE_LOCAL_BUS, USE_DEVICE,
        USE_CLASS | PCI_USE_REVISION, USE_CLASS | PCI_USE_SUBSYSTEM_IDS, USE_IDS | PCI_USE_PROGIF
    };
    PCI_DEVICE_PRESENCE_PARAMETERS Wanted;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Flags); Index++)
    {
        Describe(Function, Flags[Index], &Wanted);
        Ask(Function, &Wanted, FALSE);
    }
    Describe(Function, USE_IDS | 0x80, &Wanted);
    Ask(Function, &Wanted, TRUE);
    Describe(Function, USE_IDS, &Wanted);
    Wanted.Size = sizeof(Wanted) - 1;
    Ask(Function, &Wanted, FALSE);
    Wanted.Size = sizeof(Wanted) + 1;
    Ask(Function, &Wanted, TRUE);
}

static
VOID
AskSimple(
    _In_ PTEST_FUNCTION Function,
    _In_ USHORT DeviceID,
    _In_ UCHAR RevisionID,
    _In_ USHORT SubSystemID,
    _In_ ULONG Flags,
    _In_ BOOLEAN Expected)
{
    BOOLEAN Found = Function->Present.IsDevicePresent(Function->Header.VendorID, DeviceID, RevisionID, Function->SubVendorID,
                                                      SubSystemID, Flags);

    ok(Found == Expected, "simple flags %lx %04x:%04x rev %02x sub %04x:%04x: %u, expected %u\n", Flags,
       Function->Header.VendorID, DeviceID, RevisionID, Function->SubVendorID, SubSystemID, Found, Expected);
}

static
VOID
TestSimple(
    _In_ PTEST_FUNCTION Function)
{
    const USHORT Id = Function->Header.DeviceID, Sub = Function->SubSystemID;
    const UCHAR Revision = Function->Header.RevisionID;

    AskSimple(Function, Id, Revision, Sub, 0, TRUE);
    AskSimple(Function, Id, Revision ^ 0x5A, Sub ^ 0x5A5A, 0, TRUE);
    AskSimple(Function, Id ^ 0x5A5A, Revision, Sub, 0, FALSE);
    AskSimple(Function, Id, Revision, Sub, PCI_USE_REVISION, TRUE);
    AskSimple(Function, Id, Revision ^ 0x5A, Sub, PCI_USE_REVISION, FALSE);
    if (PCI_CONFIGURATION_TYPE(&Function->Header) != PCI_DEVICE_TYPE)
        return;
    AskSimple(Function, Id, Revision, Sub, PCI_USE_SUBSYSTEM_IDS, TRUE);
    AskSimple(Function, Id, Revision, Sub ^ 0x5A5A, PCI_USE_SUBSYSTEM_IDS, FALSE);
}

START_TEST(IoPciDevicePresent)
{
    ULONG Index;

    CollectFunctions();
    trace("%lu PCI functions\n", FunctionCount);
    if (skip(FunctionCount != 0, "no PCI function with the device-present interface\n"))
        return;

    TestMatches();
    for (Index = 0; Index < FunctionCount; Index++)
    {
        TestMismatches(&Functions[Index]);
        TestMalformed(&Functions[Index]);
        TestSimple(&Functions[Index]);
    }
    for (Index = 0; Index < FunctionCount; Index++)
        Functions[Index].Present.InterfaceDereference(Functions[Index].Present.Context);
}
