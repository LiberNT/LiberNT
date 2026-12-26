/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Names of the devices in the ACPI namespace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/acpiids.c"
#include <hostrt.h>

#define MAXIMUM_OBJECTS 8

typedef struct _OBJECT
{
    PCSTR Name;
    AML_VALUE Value;
} OBJECT;

static OBJECT Objects[MAXIMUM_OBJECTS];
static ULONG ObjectCount;
static AML_VALUE Items[4];
static PCWSTR Vendor, Identifier, Brand;
static NTSTATUS KeyStatus;
static ULONG KeysOpen, Properties;
static WCHAR Property[128];

BOOLEAN LbpAmlOwned(VOID) { return TRUE; }

BOOLEAN
LbpValue(AML_CONTEXT *Context, AML_NODE *Scope, PCSTR Name, AML_VALUE *Result)
{
    for (ULONG I = 0; I < ObjectCount; ++I)
    {
        if (strcmp(Objects[I].Name, Name))
            continue;
        *Result = Objects[I].Value;
        return TRUE;
    }
    return FALSE;
}

NTSTATUS NTAPI
ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    HOST_CHECK(Attributes->Attributes & OBJ_KERNEL_HANDLE);
    if (!NT_SUCCESS(KeyStatus))
        return KeyStatus;
    ++KeysOpen;
    *Key = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key) { --KeysOpen; return STATUS_SUCCESS; }

NTSTATUS NTAPI
ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length, PULONG Result)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value = Buffer;
    PCWSTR Text = !wcscmp(Name->Buffer, L"VendorIdentifier") ? Vendor : !wcscmp(Name->Buffer, L"Identifier") ? Identifier : Brand;
    ULONG Size;

    HOST_CHECK(Class == KeyValuePartialInformation);
    if (!Text)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Size = (ULONG)(wcslen(Text) + 1) * sizeof(WCHAR);
    *Result = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Size;
    if (*Result > Length)
        return STATUS_BUFFER_OVERFLOW;
    Value->Type = REG_SZ;
    Value->DataLength = Size;
    memcpy(Value->Data, Text, Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
IoSetDevicePropertyData(PDEVICE_OBJECT Pdo, CONST DEVPROPKEY *Key, LCID Lcid, ULONG Flags, DEVPROPTYPE Type, ULONG Size, PVOID Data)
{
    HOST_CHECK(Type == DEVPROP_TYPE_STRING && Size <= sizeof(Property));
    memcpy(Property, Data, Size);
    ++Properties;
    return STATUS_SUCCESS;
}

static AML_VALUE Number(ULONGLONG Value) { return (AML_VALUE){AmlInteger, 0, {.Number = Value}}; }
static AML_VALUE Text(PCSTR Value) { return (AML_VALUE){AmlString, (ULONG)strlen(Value) + 1, {.Bytes = (PUCHAR)Value}}; }
static AML_VALUE Package(ULONG Count) { return (AML_VALUE){AmlPackage, Count, {.Items = Items}}; }

static VOID
Set(PCSTR Name, AML_VALUE Value)
{
    HOST_CHECK(ObjectCount < MAXIMUM_OBJECTS);
    Objects[ObjectCount].Name = Name;
    Objects[ObjectCount++].Value = Value;
}

static PBUS_NAMES
Read(AML_KIND Kind, PCSTR Name, ULONGLONG Address)
{
    AML_NODE Node = {0};
    PBUS_NAMES Names = NULL;

    Node.Value.Kind = Kind;
    Node.Address = Address;
    memcpy(Node.Name, Name, sizeof(Node.Name));
    HOST_CHECK(LbpReadNames(NULL, &Node, &Names) == STATUS_SUCCESS);
    HOST_CHECK(!KeysOpen);
    ObjectCount = 0;
    return Names;
}

/* Compares a list with the entries of Expected, which a semicolon separates; an empty one has to be refused */
static VOID
CheckIds(const BUS_NAMES *Names, BUS_QUERY_ID_TYPE Type, PCWSTR Expected, ULONG Line)
{
    WCHAR Actual[1024] = {0};
    ULONG_PTR Copy = 0;
    ULONG Length = 0;
    NTSTATUS Status = LbpCopyNames(Names, Type, &Copy);

    HOST_CHECK_MSG(Status == (*Expected ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED), "line %u type %d: 0x%x", Line, Type, Status);
    if (!NT_SUCCESS(Status))
        return;
    for (PWSTR Entry = (PWSTR)Copy; *Entry; Entry += wcslen(Entry) + 1)
    {
        if (Length)
            Actual[Length++] = L';';
        wcscpy(Actual + Length, Entry);
        Length += (ULONG)wcslen(Entry);
        if (Type == BusQueryDeviceID || Type == BusQueryInstanceID)
            break;
    }
    HOST_CHECK_MSG(!wcscmp(Actual, Expected), "line %u type %d", Line, Type);
    ExFreePoolWithTag((PVOID)Copy, BUS_TAG);
}

static VOID
Check(PBUS_NAMES Names, PCWSTR Device, PCWSTR Instance, PCWSTR Hardware, PCWSTR Compatible, BOOLEAN Raw, ULONG Line)
{
    ULONG_PTR Copy = 0;

    HOST_CHECK_MSG(Names != NULL, "line %u", Line);
    if (!Names)
        return;
    CheckIds(Names, BusQueryDeviceID, Device, Line);
    CheckIds(Names, BusQueryHardwareIDs, Hardware, Line);
    CheckIds(Names, BusQueryCompatibleIDs, Compatible, Line);
    CheckIds(Names, BusQueryInstanceID, Instance ? Instance : L"", Line);
    HOST_CHECK_MSG(Names->Unique == (Instance != NULL), "line %u", Line);
    HOST_CHECK_MSG(Names->Raw == Raw, "line %u", Line);
    HOST_CHECK(LbpCopyNames(Names, BusQueryDeviceSerialNumber, &Copy) == STATUS_NOT_SUPPORTED && !Copy);
    ExFreePoolWithTag(Names, BUS_TAG);
}

#define CHECK(Names, Device, Instance, Hardware, Compatible, Raw) Check(Names, Device, Instance, Hardware, Compatible, Raw, __LINE__)

static VOID
TestId(VOID)
{
    AML_VALUE Value = Number(0x080ad041);
    WCHAR Id[32];

    HOST_CHECK(LbpId(&Value, Id, 32) && !wcscmp(Id, L"PNP0A08"));
    HOST_CHECK(LbpId(&Value, Id, 8));
    HOST_CHECK(!LbpId(&Value, Id, 7));
    Value = Text("ACPI0007");
    HOST_CHECK(LbpId(&Value, Id, 9) && !wcscmp(Id, L"ACPI0007"));
    HOST_CHECK(!LbpId(&Value, Id, 8));
    Value = Text("BAD\\NAME");
    HOST_CHECK(!LbpId(&Value, Id, 32));
    Value = Text("BAD,NAME");
    HOST_CHECK(!LbpId(&Value, Id, 32));
    Value = Text("");
    HOST_CHECK(!LbpId(&Value, Id, 32));
    Value = Package(0);
    HOST_CHECK(!LbpId(&Value, Id, 32));
}

static VOID
TestIntegerClass(VOID)
{
    /* Windows 11 takes class [63:48], subclass [47:32] and interface [31:24] from a non-package _CLS integer. */
    static const struct
    {
        ULONGLONG Value;
        PCWSTR Compatible;
    } Cases[] =
    {
        {0x0003000000000000ULL, L"ACPI\\CLS_0003&SUBCLS_0000&PI_00;ACPI\\CLS_0003&SUBCLS_0000"},
        {0x00ff00ff00000000ULL, L"ACPI\\CLS_00FF&SUBCLS_00FF&PI_00;ACPI\\CLS_00FF&SUBCLS_00FF"},
        {0, L"ACPI\\CLS_0000&SUBCLS_0000&PI_00;ACPI\\CLS_0000&SUBCLS_0000"},
        {0x1122334455667788ULL, L"ACPI\\CLS_1122&SUBCLS_3344&PI_55;ACPI\\CLS_1122&SUBCLS_3344"},
        {0x8001800181ffffffULL, L"ACPI\\CLS_8001&SUBCLS_8001&PI_81;ACPI\\CLS_8001&SUBCLS_8001"},
        {0x7ffe7ffe7e000000ULL, L"ACPI\\CLS_7FFE&SUBCLS_7FFE&PI_7E;ACPI\\CLS_7FFE&SUBCLS_7FFE"},
        {0x0000000000ffffffULL, L"ACPI\\CLS_0000&SUBCLS_0000&PI_00;ACPI\\CLS_0000&SUBCLS_0000"},
        {0x0104000300000000ULL, L"ACPI\\CLS_0104&SUBCLS_0003&PI_00;ACPI\\CLS_0104&SUBCLS_0003"},
        {0x0004010300000000ULL, L"ACPI\\CLS_0004&SUBCLS_0103&PI_00;ACPI\\CLS_0004&SUBCLS_0103"},
        {0x0004000300010000ULL, L"ACPI\\CLS_0004&SUBCLS_0003&PI_00;ACPI\\CLS_0004&SUBCLS_0003"},
        {0x0004000300000001ULL, L"ACPI\\CLS_0004&SUBCLS_0003&PI_00;ACPI\\CLS_0004&SUBCLS_0003"},
    };

    Set("_HID", Text("LNT0004"));
    Set("_CLS", Number(0x0004000300000000ULL));
    CHECK(Read(AmlDevice, "HDAU", 0), L"ACPI\\LNT0004", NULL,
          L"ACPI\\VEN_LNT&DEV_0004;ACPI\\VEN_LNT&DEV_0004&CLS_0004&SUBCLS_0003&PI_00;"
          L"ACPI\\VEN_LNT&DEV_0004&CLS_0004&SUBCLS_0003;ACPI\\LNT0004;*LNT0004",
          L"ACPI\\VEN_LNT&CLS_0004&SUBCLS_0003&PI_00;ACPI\\VEN_LNT&CLS_0004&SUBCLS_0003;ACPI\\VEN_LNT;"
          L"ACPI\\CLS_0004&SUBCLS_0003&PI_00;ACPI\\CLS_0004&SUBCLS_0003", FALSE);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        Set("_HID", Text("GFXC"));
        Set("_CLS", Number(Cases[I].Value));
        CHECK(Read(AmlDevice, "GFXC", 0), L"ACPI\\GFXC", NULL, L"ACPI\\GFXC;*GFXC", Cases[I].Compatible, FALSE);
    }
}

static VOID
TestForms(VOID)
{
    Set("_HID", Text("LNTT0001"));
    Set("_UID", Text("Unit 1"));
    Set("_SUB", Text("LNT0A0A"));
    Set("_HRV", Number(0x1a));
    Items[0] = Number(1);
    Items[1] = Number(6);
    Items[2] = Number(1);
    Set("_CLS", Package(3));
    CHECK(Read(AmlDevice, "NT01", 0), L"ACPI\\VEN_LNTT&DEV_0001&SUBSYS_LNT0A0A&REV_001A", L"Unit_1",
          L"ACPI\\VEN_LNTT&DEV_0001&SUBSYS_LNT0A0A&REV_001A;ACPI\\VEN_LNTT&DEV_0001&SUBSYS_LNT0A0A;"
          L"ACPI\\VEN_LNTT&DEV_0001&CLS_0001&SUBCLS_0006&PI_01;ACPI\\VEN_LNTT&DEV_0001&CLS_0001&SUBCLS_0006;ACPI\\LNTT0001;*LNTT0001",
          L"ACPI\\VEN_LNTT&DEV_0001&REV_001A;ACPI\\VEN_LNTT&DEV_0001;ACPI\\VEN_LNTT&CLS_0001&SUBCLS_0006&PI_01;"
          L"ACPI\\VEN_LNTT&CLS_0001&SUBCLS_0006;ACPI\\VEN_LNTT;ACPI\\CLS_0001&SUBCLS_0006&PI_01;ACPI\\CLS_0001&SUBCLS_0006", FALSE);

    /* The revision is no part of the device ID without a subsystem, and four digits are the least it has */
    Set("_HID", Text("LNT0002"));
    Set("_HRV", Number(0x01010006));
    Set("_CID", Text("LNT0C02"));
    CHECK(Read(AmlDevice, "NT02", 0), L"ACPI\\LNT0002", NULL,
          L"ACPI\\VEN_LNT&DEV_0002&REV_1010006;ACPI\\VEN_LNT&DEV_0002;ACPI\\LNT0002;*LNT0002", L"ACPI\\LNT0C02;LNT0C02", FALSE);

    Set("_HID", Text("LNTT0003"));
    Set("_UID", Number(0x1122334455661abcULL));
    Set("_SUB", Text("LNT0B0B"));
    CHECK(Read(AmlDevice, "NT03", 0), L"ACPI\\LNTT0003", L"55661abc",
          L"ACPI\\VEN_LNTT&DEV_0003&SUBSYS_LNT0B0B;ACPI\\LNTT0003;*LNTT0003", L"ACPI\\VEN_LNTT&DEV_0003", FALSE);

    /* A numeric compatible ID, one with a bus of its own and one that is no name */
    Set("_HID", Number(0x0303d041));
    Set("_UID", Number(0));
    Items[0] = Number(0x0b03d041);
    Items[1] = Text("PCI\\CC_0C03");
    Items[2] = Text("");
    Items[3] = Text("LNT0C04");
    Set("_CID", Package(4));
    CHECK(Read(AmlDevice, "NT04", 0), L"ACPI\\PNP0303", L"0", L"ACPI\\VEN_PNP&DEV_0303;ACPI\\PNP0303;*PNP0303",
          L"*PNP030B;PCI\\CC_0C03;ACPI\\LNT0C04;LNT0C04", FALSE);

    /* An identifier of another length has no vendor form */
    Set("_HID", Text("LNT12"));
    Set("_UID", Text(""));
    Set("_SUB", Text("LNT0B0B"));
    CHECK(Read(AmlDevice, "NT05", 0), L"ACPI\\LNT12", NULL, L"ACPI\\LNT12;*LNT12", L"", FALSE);

    CHECK(Read(AmlThermal, "TZ01", 0), L"ACPI\\ThermalZone", L"TZ01", L"ACPI\\ThermalZone;*ThermalZone", L"", TRUE);

    /* No _HID, or one that could name another bus */
    HOST_CHECK(!Read(AmlDevice, "NT06", 0));
    Set("_HID", Text("LNT\\0006"));
    HOST_CHECK(!Read(AmlDevice, "NT07", 0));
}

static VOID
TestRaw(VOID)
{
    static const PCSTR Raw[] = {"PNP0A05", "PNP0A06", "PNP0B00", "PNP0C09", "PNP0C0B", "PNP0C0C", "PNP0C0D", "PNP0C0E", "PNP0C32",
                                "PNP0D80", "ACPI0004", "ACPI0010"};
    static const PCSTR Driven[] = {"PNP0C01", "PNP0C02", "PNP0C15", "PNP0C33", "PNP0103", "PNP0A08", "PNP0A03"};
    PBUS_NAMES Names;

    for (ULONG I = 0; I < 2 * (RTL_NUMBER_OF(Raw) + RTL_NUMBER_OF(Driven)); ++I)
    {
        BOOLEAN Compatible = I & 1;
        ULONG J = I / 2;
        PCSTR Id = J < RTL_NUMBER_OF(Raw) ? Raw[J] : Driven[J - RTL_NUMBER_OF(Raw)];

        Set("_HID", Text(Compatible ? "LNTR0000" : Id));
        if (Compatible)
            Set("_CID", Text(Id));
        Names = Read(AmlDevice, "NR00", 0);
        HOST_CHECK_MSG(Names && Names->Raw == (J < RTL_NUMBER_OF(Raw)), "%s", Id);
        ExFreePoolWithTag(Names, BUS_TAG);
    }
    Names = NULL;
    HOST_CHECK(LbpFixedNames(L"FixedButton", &Names) == STATUS_SUCCESS);
    CHECK(Names, L"ACPI\\FixedButton", NULL, L"ACPI\\FixedButton;*FixedButton", L"", TRUE);
}

static VOID
TestProcessors(VOID)
{
    static const PCWSTR Ids = L"ACPI\\GenuineIntel_-_Intel64_Family_6_Model_165;*GenuineIntel_-_Intel64_Family_6_Model_165;"
        L"ACPI\\GenuineIntel_-_Intel64_Family_6;*GenuineIntel_-_Intel64_Family_6;ACPI\\GenuineIntel_-_Intel64;*GenuineIntel_-_Intel64";
    static const PCWSTR Device = L"ACPI\\GenuineIntel_-_Intel64_Family_6_Model_165_-_Intel(R)_Core(TM)_i7-10875H_CPU_@_2.30GHz";
    WCHAR Hardware[512];
    PBUS_NAMES Names;

    /* Without a description a processor keeps the names of its _HID, and the next one reads the description again */
    KeyStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    CHECK(Read(AmlProcessor, "CPU0", 1), L"ACPI\\ACPI0007", L"_1", L"ACPI\\ACPI0007;*ACPI0007", L"", FALSE);
    HOST_CHECK(!LbpProcessorIds);
    LbpNameProcessor(NULL);
    HOST_CHECK(!Properties);

    KeyStatus = STATUS_SUCCESS;
    Vendor = L"GenuineIntel";
    Identifier = L"Intel64 Family 6 Model 165 Stepping 2";
    Brand = L"Intel(R) Core(TM) i7-10875H CPU @ 2.30GHz";
    Names = Read(AmlProcessor, "CPU0", 0xf);
    HOST_CHECK(Names && Names->Processor);
    CHECK(Names, Device, L"_f", Ids, L"ACPI\\Processor", FALSE);
    CHECK(Read(AmlProcessor, "CPU1", 0x10), Device, L"10", Ids, L"ACPI\\Processor", FALSE);

    Set("_HID", Text("ACPI0007"));
    Set("_UID", Number(0x1f));
    wcscpy(Hardware, L"ACPI\\VEN_ACPI&DEV_0007;");
    wcscat(Hardware, Ids);
    CHECK(Read(AmlDevice, "C01F", 0), Device, L"1f", Hardware, L"ACPI\\Processor", FALSE);

    LbpNameProcessor(NULL);
    HOST_CHECK(Properties == 1 && !wcscmp(Property, Brand));
}

/* Devices without _UID get their number from the ones that are still there, whatever left in between */
static VOID
TestNumbers(VOID)
{
    static const PCSTR Hids[] = {"LNTT0001", "LNTT0001", "LNTT0002", "LNTT0001"};
    BUS_DEVICE Bus = {0}, Devices[RTL_NUMBER_OF(Hids)] = {{0}}, Next = {0};
    PBUS_NAMES Names;

    InitializeListHead(&Bus.Children);
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    for (ULONG I = 0; I < RTL_NUMBER_OF(Hids); ++I)
    {
        Set("_HID", Text(Hids[I]));
        Names = Read(AmlDevice, "NT01", 0);
        Devices[I].Parent = &Bus;
        InsertTailList(&Bus.Children, &Devices[I].Link);
        LbpAssignNames(&Devices[I], Names);
        HOST_CHECK(Devices[I].Names == Names);
    }
    HOST_CHECK(Devices[0].Names->Number == 0 && Devices[1].Names->Number == 1);
    HOST_CHECK(Devices[2].Names->Number == 0 && Devices[3].Names->Number == 2);
    /* The first of its kind is told apart by its parent alone */
    CheckIds(Devices[0].Names, BusQueryInstanceID, L"", __LINE__);
    CheckIds(Devices[1].Names, BusQueryInstanceID, L"1", __LINE__);
    CheckIds(Devices[2].Names, BusQueryInstanceID, L"", __LINE__);
    CheckIds(Devices[3].Names, BusQueryInstanceID, L"2", __LINE__);

    RemoveEntryList(&Devices[0].Link);
    Next.Parent = &Bus;
    InsertTailList(&Bus.Children, &Next.Link);
    Set("_HID", Text("LNTT0001"));
    LbpAssignNames(&Next, Read(AmlDevice, "NT01", 0));
    HOST_CHECK(Next.Names->Number == 3);
    ExFreePoolWithTag(Next.Names, BUS_TAG);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Devices); ++I)
        ExFreePoolWithTag(Devices[I].Names, BUS_TAG);
}

int
main(void)
{
    TestId();
    TestForms();
    TestIntegerClass();
    TestRaw();
    TestProcessors();
    TestNumbers();
    return HOST_CHECK_DONE();
}
