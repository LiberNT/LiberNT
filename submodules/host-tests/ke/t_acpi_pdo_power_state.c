/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the power state with which the ACPI driver starts a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "drivers/bus/acpi/pnp.c"
#include <hostrt.h>

static struct acpi_device Parent, Acpi, Resource;
static BOOLEAN Known, Dock, PscFails, StaFails;
static ULONG Psc;

ACPI_STATUS AcpiGetData(ACPI_HANDLE Object, ACPI_OBJECT_HANDLER Handler, void **Data)
{
    if (!Known)
        return AE_NOT_FOUND;
    *Data = Object;
    return AE_OK;
}

ACPI_STATUS AcpiGetHandle(ACPI_HANDLE Parent, const char *Pathname, ACPI_HANDLE *RetHandle)
{
    HOST_CHECK(!strcmp(Pathname, "_DCK"));
    return Dock ? AE_OK : AE_NOT_FOUND;
}

ACPI_STATUS AcpiGetName(ACPI_HANDLE Object, UINT32 NameType, ACPI_BUFFER *RetPathPtr)
{
    strcpy(RetPathPtr->Pointer, "PRS1");
    return AE_OK;
}

ACPI_STATUS acpi_evaluate_integer(ACPI_HANDLE handle, ACPI_STRING pathname, struct acpi_object_list *arguments, unsigned long long *data)
{
    if (handle == &Resource)
    {
        HOST_CHECK(!strcmp(pathname, "_STA"));
        *data = 1;
        return StaFails ? AE_NOT_FOUND : AE_OK;
    }
    HOST_CHECK(handle == &Acpi && !strcmp(pathname, "_PSC"));
    *data = Psc;
    return PscFails ? AE_NOT_FOUND : AE_OK;
}

static void Reset(void)
{
    RtlZeroMemory(&Parent, sizeof(Parent));
    RtlZeroMemory(&Acpi, sizeof(Acpi));
    RtlZeroMemory(&Resource, sizeof(Resource));
    Known = Dock = PscFails = StaFails = FALSE;
    Psc = 0;
}

static void Starts(const char *What, BOOLEAN Handle, DEVICE_POWER_STATE Expected)
{
    static FDO_DEVICE_DATA Fdo;
    static PDO_DEVICE_DATA Data;
    static DEVICE_OBJECT Bus, Pdo;

    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlFillMemory(&Data, sizeof(Data), 0x5A);
    ExInitializeFastMutex(&Fdo.Mutex);
    InitializeListHead(&Fdo.ListOfPDOs);
    Fdo.Common.Self = &Bus;
    Fdo.Common.SystemPowerState = PowerSystemWorking;
    Pdo.DeviceExtension = &Data;
    Pdo.Flags = DO_DEVICE_INITIALIZING;
    Data.DockDevice = FALSE;
    KeInitializeMutex(&Acpi.power_lock, 0);
    Acpi.handle = &Acpi;
    Data.AcpiHandle = Handle ? &Acpi : NULL;

    Bus_InitializePdo(&Pdo, &Fdo);

    HOST_CHECK_MSG(Data.Common.DevicePowerState == Expected, "%s: state %d", What, Data.Common.DevicePowerState);
    HOST_CHECK(Data.Common.SystemPowerState == PowerSystemWorking);
    HOST_CHECK(!Data.Common.IsFDO && Data.Common.Self == &Pdo && Data.ParentFdo == &Bus);
    HOST_CHECK(Fdo.NumPDOs == 1 && Fdo.ListOfPDOs.Flink == &Data.Link && Fdo.ListOfPDOs.Blink == &Data.Link);
    HOST_CHECK(!(Pdo.Flags & DO_DEVICE_INITIALIZING));
    HOST_CHECK_MSG(Data.DockDevice == Dock, "%s: dock %d", What, Data.DockDevice);
    HOST_CHECK(Acpi.power_lock.Header.SignalState == 1);
    Reset();
}

static void Reported(const char *What, ULONG State, DEVICE_POWER_STATE Expected)
{
    Known = TRUE;
    Acpi.flags.power_manageable = Acpi.power.flags.explicit_get = 1;
    Psc = State;
    Starts(What, TRUE, Expected);
}

static void Resources(const char *What, DEVICE_POWER_STATE Expected)
{
    Known = TRUE;
    Acpi.flags.power_manageable = Acpi.power.flags.power_resources = 1;
    Acpi.power.states[ACPI_STATE_D2].resources.count = 1;
    Acpi.power.states[ACPI_STATE_D2].resources.handles[0] = &Resource;
    Starts(What, TRUE, Expected);
}

int main(void)
{
    Starts("device without a firmware object", FALSE, PowerDeviceD0);
    Starts("firmware object without a device", TRUE, PowerDeviceD0);
    Dock = TRUE;
    Starts("dock without a device", TRUE, PowerDeviceD0);
    Reported("state D0", ACPI_STATE_D0, PowerDeviceD0);
    Reported("state D1", ACPI_STATE_D1, PowerDeviceD1);
    Reported("state D2", ACPI_STATE_D2, PowerDeviceD2);
    Reported("state D3", ACPI_STATE_D3_HOT, PowerDeviceD3);
    PscFails = TRUE;
    Reported("state that cannot be read", ACPI_STATE_D3_HOT, PowerDeviceD0);
    Resources("state of the power resources", PowerDeviceD2);
    StaFails = TRUE;
    Resources("power resources that cannot be read", PowerDeviceD0);
    Known = TRUE;
    Acpi.parent = &Parent;
    Parent.power.state = ACPI_STATE_D1;
    Starts("state of the parent", TRUE, PowerDeviceD1);
    return HOST_CHECK_DONE();
}
