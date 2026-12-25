/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A software device created under the root is configured from the driver database, a root device is not
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpdrvdb.c"
#include <hostrt.h>

PDEVICE_NODE IopRootDeviceNode;
static DRIVER_OBJECT SoftwareDeviceDriver, RootDriver, BusDriver;
static int Opened;

BOOLEAN PnpSwIsDevice(_In_ PDEVICE_OBJECT DeviceObject)
{
    return DeviceObject->DriverObject == &SoftwareDeviceDriver;
}

NTSTATUS NTAPI IopCreateDeviceKeyPath(_In_ PCUNICODE_STRING RegistryPath, _In_ ULONG CreateOptions,
                                      _Out_ PHANDLE Handle)
{
    (void)RegistryPath; (void)CreateOptions;
    ++Opened;
    *Handle = NULL;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static int Configure(PDEVICE_NODE Parent, PDRIVER_OBJECT PdoDriver)
{
    static DEVICE_NODE Node;
    static DEVICE_OBJECT Pdo;
    RtlZeroMemory(&Node, sizeof(Node));
    RtlZeroMemory(&Pdo, sizeof(Pdo));
    Pdo.DriverObject = PdoDriver;
    Node.Parent = Parent;
    Node.PhysicalDeviceObject = &Pdo;
    RtlInitUnicodeString(&Node.InstancePath, L"SWD\\RemoteDisplayEnum\\RdpVdd_RemoteDisplay&SessionId_0001");
    Opened = 0;
    HOST_CHECK(!IopConfigureDeviceFromDriverDatabase(&Node));
    return Opened;
}

int main(void)
{
    static DEVICE_NODE Root, Bus;
    IopRootDeviceNode = &Root;
    Bus.Parent = &Root;

    HOST_CHECK_MSG(Configure(&Root, &SoftwareDeviceDriver) == 1,
                   "a software device created under the root is not looked up in the driver database");
    HOST_CHECK_MSG(Configure(&Root, &RootDriver) == 0,
                   "a device user mode created under the root is looked up in the driver database");
    HOST_CHECK_MSG(Configure(&Bus, &BusDriver) == 1, "a device a bus reported is not looked up in the driver database");
    return HOST_CHECK_DONE();
}
