/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Descriptions and locations that ACPI and PCI devices report
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <initguid.h>
#include <devpkey.h>
#include <ntstrsafe.h>

#define NDEBUG
#include <debug.h>

static
NTSTATUS
QueryText(
    _In_ PDEVICE_OBJECT Device,
    _In_ DEVICE_TEXT_TYPE Type,
    _In_ LCID Locale,
    _Out_ PWSTR *Text)
{
    IO_STATUS_BLOCK IoStatus = {{STATUS_NOT_SUPPORTED}};
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    *Text = NULL;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Device, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_DEVICE_TEXT;
    Stack->Parameters.QueryDeviceText.DeviceTextType = Type;
    Stack->Parameters.QueryDeviceText.LocaleId = Locale;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status))
        *Text = (PWSTR)IoStatus.Information;
    return Status;
}

static
VOID
CheckQuery(PDEVICE_OBJECT Device, DEVICE_TEXT_TYPE Type, LCID Locale, PCWSTR Expected)
{
    PWSTR Text;
    NTSTATUS Status = QueryText(Device, Type, Locale, &Text);

    if (Expected)
        ok(Status == STATUS_SUCCESS && Text && !_wcsicmp(Text, Expected),
           "type %d locale %lx status %lx '%ls' expected '%ls'\n", Type, Locale, Status, Text ? Text : L"", Expected);
    else
        ok(Status == STATUS_NOT_SUPPORTED && !Text, "type %d status %lx\n", Type, Status);
    if (Text)
        ExFreePool(Text);
}

static ULONG
DescriptionNumber(PDEVICE_OBJECT Device)
{
    static const USHORT Codes[] =
    {
        0x0000, 0x0001, 0x0100, 0x0101, 0x0102, 0x0103, 0x0104, 0x0105, 0x0106, 0x0107,
        0x0180, 0x0200, 0x0201, 0x0202, 0x0203, 0x0204, 0x0205, 0x0280, 0x0300, 0x0301,
        0x0302, 0x0380, 0x0400, 0x0401, 0x0402, 0x0480, 0x0500, 0x0501, 0x0580, 0x0600,
        0x0601, 0x0602, 0x0603, 0x0604, 0x0605, 0x0606, 0x0607, 0x0608, 0x0609, 0x060a,
        0x0680, 0x0700, 0x0701, 0x0702, 0x0703, 0x0704, 0x0705, 0x0780, 0x0800, 0x0801,
        0x0802, 0x0803, 0x0804, 0x0805, 0x0880, 0x0900, 0x0901, 0x0902, 0x0903, 0x0904,
        0x0980, 0x0a00, 0x0a80, 0x0b00, 0x0b01, 0x0b02, 0x0b10, 0x0b20, 0x0b40, 0x0c00,
        0x0c01, 0x0c02, 0x0c03, 0x0c04, 0x0c05, 0x0c06, 0x0c07, 0x0c08, 0x0c09, 0x0d00,
        0x0d01, 0x0d10, 0x0d11, 0x0d12, 0x0d20, 0x0d21, 0x0d80, 0x0e00, 0x0f01, 0x0f02,
        0x0f03, 0x0f04, 0x1000, 0x1010, 0x1080, 0x1100, 0x1101, 0x1110, 0x1120, 0x1180
    };
    WCHAR Ids[512] = {0};
    PWSTR Id, Class;
    ULONG Length, Index, Code;
    UNICODE_STRING Digits;
    NTSTATUS Status;

    Status = IoGetDeviceProperty(Device, DevicePropertyHardwareID, sizeof(Ids) - 2 * sizeof(WCHAR), Ids, &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (Id = Ids; NT_SUCCESS(Status) && *Id; Id += wcslen(Id) + 1)
    {
        Class = wcsstr(Id, L"&CC_");
        if (!Class || wcslen(Class + 4) != 4)
            continue;
        RtlInitUnicodeString(&Digits, Class + 4);
        Status = RtlUnicodeStringToInteger(&Digits, 16, &Code);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;
        for (Index = 0; Index < RTL_NUMBER_OF(Codes); ++Index)
            if (Code == Codes[Index])
                return Code;
        return 65538;
    }
    ok(FALSE, "no class code for %ls\n", Ids);
    return 65538;
}

#define PCI_KEY L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\pci,"
#define PCI_FILE L"@System32\\drivers\\pci.sys,#"

static VOID
CheckPci(PDEVICE_OBJECT Device)
{
    static const LCID Locales[] = {0x409, 0, 0x40c, 0x7f, 0xffffffff};
    ULONG I, Bus, Address, Length, Number = DescriptionNumber(Device);
    WCHAR Description[128], Location[128], Text[256] = {0};
    DEVPROPTYPE Type = 0;
    NTSTATUS Status;

    Status = IoGetDeviceProperty(Device, DevicePropertyBusNumber, sizeof(Bus), &Bus, &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = IoGetDeviceProperty(Device, DevicePropertyAddress, sizeof(Address), &Address, &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    RtlStringCbPrintfW(Description, sizeof(Description), PCI_KEY L"%lu", Number);
    RtlStringCbPrintfW(Location, sizeof(Location), PCI_KEY L"65536,%lu,%lu,%lu", Bus, Address >> 16, Address & 0xffff);
    for (I = 0; I < RTL_NUMBER_OF(Locales); ++I)
    {
        CheckQuery(Device, DeviceTextDescription, Locales[I], Description);
        CheckQuery(Device, DeviceTextLocationInformation, Locales[I], Location);
    }

    RtlStringCbPrintfW(Description, sizeof(Description), PCI_FILE L"%lu;", Number);
    Status = IoGetDevicePropertyData(Device, &DEVPKEY_Device_BusReportedDeviceDesc, 0, 0, sizeof(Text) - sizeof(WCHAR), Text, &Length, &Type);
    ok(Status == STATUS_SUCCESS && Type == DEVPROP_TYPE_STRING_INDIRECT && !_wcsnicmp(Text, Description, wcslen(Description)) &&
       Text[wcslen(Description)] && Length == (wcslen(Text) + 1) * sizeof(WCHAR),
       "bus description %lx type %lx '%ls' expected prefix %ls\n", Status, Type, Text, Description);

    RtlStringCbPrintfW(Location, sizeof(Location), PCI_FILE L"65536;PCI bus %%1, device %%2, function %%3;(%lu,%lu,%lu)",
                       Bus, Address >> 16, Address & 0xffff);
    Status = IoGetDevicePropertyData(Device, &DEVPKEY_Device_LocationInfo, 0, 0, sizeof(Text) - sizeof(WCHAR), Text, &Length, &Type);
    ok(Status == STATUS_SUCCESS && Type == DEVPROP_TYPE_STRING_INDIRECT && !_wcsicmp(Text, Location) &&
       Length == (wcslen(Location) + 1) * sizeof(WCHAR), "location %lx type %lx '%ls' expected %ls\n", Status, Type, Text, Location);
    RtlStringCbPrintfW(Description, sizeof(Description), L"PCI bus %lu, device %lu, function %lu", Bus, Address >> 16, Address & 0xffff);
    Status = IoGetDeviceProperty(Device, DevicePropertyLocationInformation, sizeof(Text) - sizeof(WCHAR), Text, &Length);
    ok(Status == STATUS_SUCCESS && !wcscmp(Text, Description) && Length == (wcslen(wcschr(Location, L';') + 1) + 1) * sizeof(WCHAR),
       "legacy location %lx length %lu '%ls' expected %ls\n", Status, Length, Text, Description);
}

static VOID
CheckDriver(PCWSTR Name, BOOLEAN Pci)
{
    UNICODE_STRING DriverName;
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    ULONG Count = 0, Index, Checked = 0, Bytes;
    NTSTATUS Status;

    RtlInitUnicodeString(&DriverName, Name);
    Status = ObReferenceObjectByName(&DriverName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Bytes = (Count + 16) * sizeof(*List);
    List = ExAllocatePoolWithTag(NonPagedPool, Bytes, 'tDpK');
    Status = List ? IoEnumerateDeviceObjectList(Driver, List, Bytes, &Count) : STATUS_NO_MEMORY;
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (Index = 0; NT_SUCCESS(Status) && Index < Count; ++Index)
    {
        PDEVICE_OBJECT Device = List[Index];

        if (Device->Flags & DO_BUS_ENUMERATED_DEVICE)
        {
            ++Checked;
            if (Pci)
                CheckPci(Device);
            else
            {
                CheckQuery(Device, DeviceTextDescription, 0x409, NULL);
                CheckQuery(Device, DeviceTextLocationInformation, 0x409, NULL);
            }
            CheckQuery(Device, (DEVICE_TEXT_TYPE)2, 0x409, NULL);
            CheckQuery(Device, (DEVICE_TEXT_TYPE)-1, 0x409, NULL);
        }
        ObDereferenceObject(Device);
    }
    ok(Checked != 0, "%ls has no PDOs\n", Name);
    if (List)
        ExFreePoolWithTag(List, 'tDpK');
    ObDereferenceObject(Driver);
}

START_TEST(IoBusDeviceText)
{
    CheckDriver(L"\\Driver\\ACPI", FALSE);
    CheckDriver(L"\\Driver\\pci", TRUE);
}
