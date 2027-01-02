/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test list of the WMI repository and decoupled provider tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_AsyncQuery(void);
extern void func_ClassDefinition(void);
extern void func_ClassEnum(void);
extern void func_BaseClass(void);
extern void func_DiskPartition(void);
extern void func_Decoupled(void);
extern void func_EventQueryError(void);
extern void func_Firmware(void);
extern void func_InstanceEvent(void);
extern void func_Marshal(void);
extern void func_MarshalObject(void);
extern void func_NetClass(void);
extern void func_NetModules(void);
extern void func_NewClass(void);
extern void func_ObjectPath(void);
extern void func_PhysicalMemory(void);
extern void func_PhysicalMemoryArray(void);
extern void func_PlainString(void);
extern void func_PnPEntity(void);
extern void func_DeviceClasses(void);
extern void func_ProcessCommandLine(void);
extern void func_ProcessMethod(void);
extern void func_ProcessorStatus(void);
extern void func_ProcessProperty(void);
extern void func_ProcessStartup(void);
extern void func_Projection(void);
extern void func_RegistryMethod(void);
extern void func_Repository(void);
extern void func_SerialPort(void);
extern void func_ServiceProperty(void);
extern void func_StatusText(void);
extern void func_USBHub(void);

const struct test winetest_testlist[] =
{
    { "AsyncQuery", func_AsyncQuery },
    { "ClassDefinition", func_ClassDefinition },
    { "ClassEnum", func_ClassEnum },
    { "BaseClass", func_BaseClass },
    { "DiskPartition", func_DiskPartition },
    { "Decoupled", func_Decoupled },
    { "EventQueryError", func_EventQueryError },
    { "Firmware", func_Firmware },
    { "InstanceEvent", func_InstanceEvent },
    { "Marshal", func_Marshal },
    { "MarshalObject", func_MarshalObject },
    { "NetClass", func_NetClass },
    { "NetModules", func_NetModules },
    { "NewClass", func_NewClass },
    { "ObjectPath", func_ObjectPath },
    { "PhysicalMemory", func_PhysicalMemory },
    { "PhysicalMemoryArray", func_PhysicalMemoryArray },
    { "PlainString", func_PlainString },
    { "PnPEntity", func_PnPEntity },
    { "DeviceClasses", func_DeviceClasses },
    { "ProcessCommandLine", func_ProcessCommandLine },
    { "ProcessMethod", func_ProcessMethod },
    { "ProcessorStatus", func_ProcessorStatus },
    { "ProcessProperty", func_ProcessProperty },
    { "ProcessStartup", func_ProcessStartup },
    { "Projection", func_Projection },
    { "RegistryMethod", func_RegistryMethod },
    { "Repository", func_Repository },
    { "SerialPort", func_SerialPort },
    { "ServiceProperty", func_ServiceProperty },
    { "StatusText", func_StatusText },
    { "USBHub", func_USBHub },
    { 0, 0 }
};
