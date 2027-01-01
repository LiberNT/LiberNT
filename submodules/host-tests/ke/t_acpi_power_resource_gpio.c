/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that powering a device on does not read a power resource's GPIO pin before its _ON writes it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "drivers/bus/acpi/busmgr/power.c"
#include <hostrt.h>

/* The direction of a GeneralPurposeIO OpRegion access is fixed by the first access and cannot be changed
   (Microsoft "General-purpose I/O (GPIO)", GeneralPurposeIO operation regions). Firmware such as the Surface RT
   PRS1/PRMU power resources reads the pin in _STA once the GPIO handler is registered (_REG) and writes it in _ON. */
enum { PinUnused, PinInput, PinOutput };

static struct acpi_device Resource, Device, Other;
static BOOLEAN GpioAvailable;
static int PinDirection, PinValue, PinWrites, OnCalls, OffCalls;

/* Region handlers send synchronous IRPs, completed by a kernel APC to the caller, so they need PASSIVE_LEVEL */
static ACPI_STATUS PinAccess(BOOLEAN Write, int *Value)
{
    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL, "GeneralPurposeIo region accessed at IRQL %d", KeGetCurrentIrql());
    if (PinDirection == PinUnused)
        PinDirection = Write ? PinOutput : PinInput;
    if (Write && PinDirection != PinOutput)
        return AE_ERROR;
    if (Write)
    {
        PinValue = *Value;
        PinWrites++;
    }
    else
    {
        *Value = PinValue;
    }
    return AE_OK;
}

ACPI_STATUS AcpiGetData(ACPI_HANDLE Object, ACPI_OBJECT_HANDLER Handler, void **Data)
{
    *Data = Object;
    return AE_OK;
}

ACPI_STATUS AcpiGetName(ACPI_HANDLE Object, UINT32 NameType, ACPI_BUFFER *RetPathPtr)
{
    strcpy(RetPathPtr->Pointer, "PRS1");
    return AE_OK;
}

ACPI_STATUS acpi_evaluate_integer(ACPI_HANDLE handle, ACPI_STRING pathname, struct acpi_object_list *arguments, unsigned long long *data)
{
    int Value = 0;
    ACPI_STATUS Status = AE_OK;

    if (handle != &Resource || strcmp(pathname, "_STA"))
        return AE_NOT_FOUND;
    if (GpioAvailable)
        Status = PinAccess(FALSE, &Value);
    *data = Value;
    return Status;
}

ACPI_STATUS AcpiEvaluateObject(ACPI_HANDLE Object, ACPI_STRING Pathname, ACPI_OBJECT_LIST *ParameterObjects, ACPI_BUFFER *ReturnObjectBuffer)
{
    int Value;

    if (Object != &Resource)
        return AE_NOT_FOUND;
    if (!Pathname)
    {
        HOST_CHECK(ReturnObjectBuffer->Length >= sizeof(ACPI_OBJECT));
        RtlZeroMemory(ReturnObjectBuffer->Pointer, sizeof(ACPI_OBJECT));
        return AE_OK;
    }
    Value = !strcmp(Pathname, "_ON");
    if (Value)
        OnCalls++;
    else if (!strcmp(Pathname, "_OFF"))
        OffCalls++;
    else
        return AE_NOT_FOUND;
    return PinAccess(TRUE, &Value);
}

static void Setup(struct acpi_device *New)
{
    RtlZeroMemory(New, sizeof(*New));
    KeInitializeMutex(&New->power_lock, 0);
    New->handle = New;
    New->flags.power_manageable = 1;
    New->power.state = ACPI_STATE_UNKNOWN;
    New->power.flags.power_resources = 1;
    New->power.states[ACPI_STATE_D0].flags.valid = 1;
    New->power.states[ACPI_STATE_D0].resources.count = 1;
    New->power.states[ACPI_STATE_D0].resources.handles[0] = &Resource;
    New->power.states[ACPI_STATE_D3_HOT].flags.valid = 1;
}

/* The namespace scan adds the power resource before the GPIO controller's driver registers its handler */
static void Boot(void)
{
    GpioAvailable = FALSE;
    PinDirection = PinUnused;
    PinValue = PinWrites = OnCalls = OffCalls = 0;
    RtlZeroMemory(&Resource, sizeof(Resource));
    KeInitializeMutex(&Resource.power_lock, 0);
    Resource.handle = &Resource;
    strcpy(Resource.pnp.bus_id, "PRS1");
    Setup(&Device);
    Setup(&Other);
    HOST_CHECK(acpi_power_add(&Resource) == 0);
    HOST_CHECK_MSG(Resource.power.state == ACPI_STATE_D3_HOT, "resource added in state %d", Resource.power.state);
    HOST_CHECK(PinDirection == PinUnused);
    GpioAvailable = TRUE;
}

static void CheckUnlocked(void)
{
    const struct acpi_power_resource *Data = Resource.driver_data;

    HOST_CHECK(Data->resource_lock.Header.SignalState == 1);
    HOST_CHECK(Device.power_lock.Header.SignalState == 1 && Other.power_lock.Header.SignalState == 1);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
}

static void On(struct acpi_device *Target)
{
    int State = -1;

    /* Creating the device's PDO reads its state first */
    HOST_CHECK(acpi_bus_get_power(Target->handle, &State) == 0);
    HOST_CHECK_MSG(acpi_bus_set_power(Target->handle, ACPI_STATE_D0) == 0, "pin %d, %d _ON", PinDirection, OnCalls);
    HOST_CHECK(Target->power.state == ACPI_STATE_D0);
    HOST_CHECK(Resource.power.state == ACPI_STATE_D0);
    CheckUnlocked();
}

static void Off(struct acpi_device *Target)
{
    HOST_CHECK(acpi_bus_set_power(Target->handle, ACPI_STATE_D3_HOT) == 0);
    HOST_CHECK(Target->power.state == ACPI_STATE_D3_HOT);
    CheckUnlocked();
}

/* D0 writes the pin of the power resource first */
static void PowersOn(void)
{
    Boot();
    On(&Device);
    HOST_CHECK_MSG(PinDirection == PinOutput && PinValue == 1 && OnCalls == 1, "pin %d value %d, %d _ON", PinDirection, PinValue, OnCalls);
}

/* A resource shared by two devices is turned on once */
static void SharedResource(void)
{
    Boot();
    On(&Device);
    On(&Other);
    HOST_CHECK_MSG(OnCalls == 1 && PinWrites == 1 && PinValue == 1, "%d _ON, %d writes, value %d", OnCalls, PinWrites, PinValue);
}

/* The last user turns the resource off, the next one on again */
static void PowersOff(void)
{
    Boot();
    On(&Device);
    On(&Other);
    Off(&Device);
    HOST_CHECK_MSG(OffCalls == 0 && Resource.power.state == ACPI_STATE_D0, "resource still used by another device was turned off");
    Off(&Other);
    HOST_CHECK_MSG(OffCalls == 1 && PinValue == 0, "last user off: %d _OFF, value %d", OffCalls, PinValue);
    HOST_CHECK(Resource.power.state == ACPI_STATE_D3_HOT);
    On(&Device);
    HOST_CHECK(OnCalls == 2 && PinValue == 1);
}

int main(void)
{
    PowersOn();
    SharedResource();
    PowersOff();
    return HOST_CHECK_DONE();
}
