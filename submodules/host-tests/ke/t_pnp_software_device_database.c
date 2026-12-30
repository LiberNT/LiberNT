/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which devices are configured from the driver database, and when they are looked up again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpdrvdb.c"
#include <hostrt.h>

PDEVICE_NODE IopRootDeviceNode;
static DRIVER_OBJECT SoftwareDeviceDriver, RootDriver, BusDriver;
static int Opened, DatabaseOpens;
static PCWSTR InstalledService, ClassGuid;
static ULONG Flags, Writes, Opens, Closes;
static NTSTATUS ParametersStatus, NameStatus, FlagsStatus, SetStatus;
static int Instance, Parameters;

NTSTATUS NTAPI IopOpenRegistryKeyEx(PHANDLE Handle, HANDLE Parent, PUNICODE_STRING Name, ACCESS_MASK Access)
{
    if (!Parent)
    {
        HOST_CHECK(!_wcsicmp(Name->Buffer, L"\\Registry\\Machine\\System\\DriverDatabase"));
        ++DatabaseOpens;
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    HOST_CHECK(Parent == &Instance);
    HOST_CHECK(!_wcsicmp(Name->Buffer, L"Device Parameters"));
    HOST_CHECK(Access & KEY_QUERY_VALUE);
    if (NT_SUCCESS(ParametersStatus))
    {
        *Handle = &Parameters;
        ++Opens;
    }
    return ParametersStatus;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == &Instance || Handle == &Parameters);
    ++Closes;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IopGetRegistryValue(HANDLE Key, PWSTR Name, PKEY_VALUE_FULL_INFORMATION *Result)
{
    PKEY_VALUE_FULL_INFORMATION Value;
    PCWSTR Text = NULL;
    ULONG Length;

    if (!_wcsicmp(Name, L"PortName"))
    {
        HOST_CHECK(Key == &Parameters);
        if (!NT_SUCCESS(NameStatus))
            return NameStatus;
        Text = L"COM9";
    }
    else
    {
        HOST_CHECK(Key == &Instance);
        if (!_wcsicmp(Name, L"Service"))
            Text = InstalledService;
        else if (!_wcsicmp(Name, L"ClassGUID"))
            Text = ClassGuid;
        else if (!_wcsicmp(Name, L"ConfigFlags"))
        {
            if (!NT_SUCCESS(FlagsStatus))
                return FlagsStatus;
        }
        else
            return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    Length = Text ? (wcslen(Text) + 1) * sizeof(WCHAR) : sizeof(Flags);
    Value = ExAllocatePoolWithTag(PagedPool, sizeof(*Value) + Length, TAG_IO);
    Value->Type = Text ? REG_SZ : REG_DWORD;
    Value->DataOffset = sizeof(*Value);
    Value->DataLength = Length;
    RtlCopyMemory(Value + 1, Text ? (const VOID *)Text : (const VOID *)&Flags, Length);
    *Result = Value;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG Index, ULONG Type, PVOID Data, ULONG Size)
{
    HOST_CHECK(Key == &Instance);
    HOST_CHECK(!_wcsicmp(Name->Buffer, L"ConfigFlags"));
    HOST_CHECK(Index == 0 && Type == REG_DWORD && Size == sizeof(ULONG));
    ++Writes;
    if (NT_SUCCESS(SetStatus))
        Flags = *(PULONG)Data;
    return SetStatus;
}

BOOLEAN PnpSwIsDevice(_In_ PDEVICE_OBJECT DeviceObject)
{
    return DeviceObject->DriverObject == &SoftwareDeviceDriver;
}

NTSTATUS NTAPI IopCreateDeviceKeyPath(_In_ PCUNICODE_STRING RegistryPath, _In_ ULONG CreateOptions,
                                      _Out_ PHANDLE Handle)
{
    (void)RegistryPath; (void)CreateOptions;
    ++Opened;
    if (InstalledService)
    {
        *Handle = &Instance;
        ++Opens;
        return STATUS_SUCCESS;
    }
    *Handle = NULL;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static int Configure(PDEVICE_NODE Parent, PDRIVER_OBJECT PdoDriver, BOOLEAN IdsChanged)
{
    static DEVICE_NODE Node;
    static DEVICE_OBJECT Pdo;
    RtlZeroMemory(&Node, sizeof(Node));
    RtlZeroMemory(&Pdo, sizeof(Pdo));
    Pdo.DriverObject = PdoDriver;
    Node.Parent = Parent;
    Node.PhysicalDeviceObject = &Pdo;
    RtlInitUnicodeString(&Node.InstancePath, L"SWD\\RemoteDisplayEnum\\RdpVdd_RemoteDisplay&SessionId_0001");
    Opened = DatabaseOpens = 0;
    HOST_CHECK(!IopConfigureDeviceFromDriverDatabase(&Node, IdsChanged, FALSE));
    return Opened;
}

static void CheckInstalled(PDEVICE_NODE Bus, ULONG Before, ULONG Expected, ULONG Changes)
{
    Flags = Before;
    Opens = Closes = Writes = 0;
    HOST_CHECK(Configure(Bus, &BusDriver, FALSE) == 1);
    HOST_CHECK(Opens == Closes);
    HOST_CHECK_MSG(Flags == Expected, "instance flags %lx, expected %lx", (unsigned long)Flags, (unsigned long)Expected);
    HOST_CHECK_MSG(Writes == Changes, "wrote the flags %lu times, expected %lu", (unsigned long)Writes, (unsigned long)Changes);
}

static void CheckSerialUpdate(PDEVICE_NODE Bus)
{
    static const WCHAR Ports[] = L"{4d36e978-e325-11ce-bfc1-08002be10318}";

    InstalledService = L"Serial";
    ClassGuid = Ports;
    NameStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    CheckInstalled(Bus, 0, CONFIGFLAG_REINSTALL, 1);
    CheckInstalled(Bus, CONFIGFLAG_MANUAL_INSTALL, CONFIGFLAG_MANUAL_INSTALL | CONFIGFLAG_REINSTALL, 1);
    CheckInstalled(Bus, CONFIGFLAG_REINSTALL, CONFIGFLAG_REINSTALL, 0);
    CheckInstalled(Bus, CONFIGFLAG_DISABLED, CONFIGFLAG_DISABLED, 0);
    CheckInstalled(Bus, CONFIGFLAG_FAILEDINSTALL, CONFIGFLAG_FAILEDINSTALL, 0);
    ParametersStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    CheckInstalled(Bus, 0, CONFIGFLAG_REINSTALL, 1);
    ParametersStatus = STATUS_ACCESS_DENIED;
    CheckInstalled(Bus, 0, 0, 0);
    ParametersStatus = STATUS_SUCCESS;
    NameStatus = STATUS_ACCESS_DENIED;
    CheckInstalled(Bus, 0, 0, 0);
    NameStatus = STATUS_SUCCESS;
    CheckInstalled(Bus, 0, 0, 0);
    NameStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    FlagsStatus = STATUS_INSUFFICIENT_RESOURCES;
    CheckInstalled(Bus, CONFIGFLAG_MANUAL_INSTALL, CONFIGFLAG_MANUAL_INSTALL, 0);
    FlagsStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    CheckInstalled(Bus, 0, CONFIGFLAG_REINSTALL, 1);
    FlagsStatus = STATUS_SUCCESS;
    SetStatus = STATUS_ACCESS_DENIED;
    CheckInstalled(Bus, 0, 0, 1);
    SetStatus = STATUS_SUCCESS;
    ClassGuid = L"{4d36e97d-e325-11ce-bfc1-08002be10318}";
    CheckInstalled(Bus, 0, 0, 0);
    ClassGuid = Ports;
    InstalledService = L"parport";
    CheckInstalled(Bus, 0, 0, 0);
}

static void CheckChangedIds(PDEVICE_NODE Root, PDEVICE_NODE Bus)
{
    InstalledService = L"mouhid";
    Flags = Writes = 0;
    HOST_CHECK(Configure(Bus, &BusDriver, FALSE) == 1);
    HOST_CHECK_MSG(DatabaseOpens == 0, "a device with a driver is looked up again although its IDs are the same");
    HOST_CHECK(Configure(Bus, &BusDriver, TRUE) == 1);
    HOST_CHECK_MSG(DatabaseOpens == 1, "a device with a driver is not looked up again after its IDs changed");
    HOST_CHECK(Configure(Root, &SoftwareDeviceDriver, TRUE) == 1);
    HOST_CHECK_MSG(DatabaseOpens == 1, "a software device with a driver is not looked up again after its IDs changed");
    HOST_CHECK_MSG(Configure(Root, &RootDriver, TRUE) == 0,
                   "a device user mode created under the root is looked up in the driver database");
    HOST_CHECK_MSG(Writes == 0, "the device was changed without a driver database");
}

int main(void)
{
    static DEVICE_NODE Root, Bus;
    IopRootDeviceNode = &Root;
    Bus.Parent = &Root;

    HOST_CHECK_MSG(Configure(&Root, &SoftwareDeviceDriver, FALSE) == 1,
                   "a software device created under the root is not looked up in the driver database");
    HOST_CHECK_MSG(Configure(&Root, &RootDriver, FALSE) == 0,
                   "a device user mode created under the root is looked up in the driver database");
    HOST_CHECK_MSG(Configure(&Bus, &BusDriver, FALSE) == 1, "a device a bus reported is not looked up in the driver database");
    CheckSerialUpdate(&Bus);
    CheckChangedIds(&Root, &Bus);
    return HOST_CHECK_DONE();
}
