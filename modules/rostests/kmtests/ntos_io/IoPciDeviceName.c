/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The object names of the PCI functions, and opening one by its name
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define PCI_NAME_PREFIX L"\\Device\\NTPNP_PCI"
#define PCI_NAME_DIGITS 4

typedef struct _TEST_NAME
{
    OBJECT_NAME_INFORMATION Information;
    WCHAR Buffer[64];
} TEST_NAME;

static
ULONG
NameNumber(
    _In_ PCUNICODE_STRING Name)
{
    static const UNICODE_STRING Prefix = RTL_CONSTANT_STRING(PCI_NAME_PREFIX);
    ULONG Index, Number = 0;

    if (Name->Length != Prefix.Length + PCI_NAME_DIGITS * sizeof(WCHAR) || !RtlPrefixUnicodeString(&Prefix, Name, FALSE))
        return MAXULONG;
    for (Index = Prefix.Length / sizeof(WCHAR); Index < Name->Length / sizeof(WCHAR); Index++)
    {
        if (Name->Buffer[Index] < L'0' || Name->Buffer[Index] > L'9')
            return MAXULONG;
        Number = Number * 10 + Name->Buffer[Index] - L'0';
    }
    return Number;
}

static
ULONG
TestFunction(
    _In_ PDEVICE_OBJECT Pdo,
    _Inout_ PULONG Opened)
{
    PDEVICE_OBJECT Device = NULL, Top;
    PFILE_OBJECT File = NULL;
    WCHAR Property[64];
    TEST_NAME Name;
    ULONG Length, Number;
    NTSTATUS Status;

    RtlZeroMemory(&Name, sizeof(Name));
    Status = ObQueryNameString(Pdo, &Name.Information, sizeof(Name), &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "No name\n"))
        return MAXULONG;

    Number = NameNumber(&Name.Information.Name);
    ok(Number != MAXULONG, "The PCI function is named %wZ\n", &Name.Information.Name);

    RtlZeroMemory(Property, sizeof(Property));
    Status = IoGetDeviceProperty(Pdo, DevicePropertyPhysicalDeviceObjectName, sizeof(Property), Property, &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok_eq_wstr(Property, Name.Information.Name.Buffer);

    if (Pdo->AttachedDevice != NULL)
        return Number;

    /* A function without a driver has nothing above the bus that could answer the open */
    Status = IoGetDeviceObjectPointer(&Name.Information.Name, GENERIC_READ, &File, &Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Top = IoGetAttachedDeviceReference(Pdo);
        ok_eq_pointer(Device, Top);
        ObDereferenceObject(Top);
        ObDereferenceObject(File);
        ++*Opened;
    }
    return Number;
}

START_TEST(IoPciDeviceName)
{
    UNICODE_STRING PciName = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    ULONG Count = 0, Index, Functions = 0, Opened = 0, Number, First = MAXULONG;
    PDEVICE_OBJECT *List = NULL;
    PDRIVER_OBJECT PciDriver;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&PciName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&PciDriver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "No PCI driver\n"))
        return;

    IoEnumerateDeviceObjectList(PciDriver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPoolNx, (Count + 16) * sizeof(PDEVICE_OBJECT), 'nPmK');
    Status = List ? IoEnumerateDeviceObjectList(PciDriver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count) : STATUS_INSUFFICIENT_RESOURCES;
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!skip(NT_SUCCESS(Status), "No device list\n"))
    {
        for (Index = 0; Index < Count; Index++)
        {
            if (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE)
            {
                Functions++;
                Number = TestFunction(List[Index], &Opened);
                First = min(First, Number);
            }
            ObDereferenceObject(List[Index]);
        }
        ok(Functions != 0, "No PCI function\n");
        ok_eq_ulong(First, 0UL);
        trace("%lu PCI functions, %lu opened by name\n", Functions, Opened);
    }

    if (List)
        ExFreePoolWithTag(List, 'nPmK');
    ObDereferenceObject(PciDriver);
}
