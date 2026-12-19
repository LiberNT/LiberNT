/*
 * PROJECT:     LiberNT ACPI Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GPIO-signaled ACPI events of a GPIO controller's _AEI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <libernt/drivers/reshubio.h>

#define NDEBUG
#include <debug.h>

#define ACPI_GPIO_EVENT_TAG 'eGcA'

typedef struct _ACPI_GPIO_EVENT
{
    PKINTERRUPT Interrupt;
    ACPI_HANDLE Method;
    ULONG Gsiv;
    USHORT Pin;
    BOOLEAN PinArgument;
    BOOLEAN Shared;
    KINTERRUPT_MODE Mode;
} ACPI_GPIO_EVENT, *PACPI_GPIO_EVENT;

typedef struct _ACPI_GPIO_EVENTS
{
    ULONG Count;
    ACPI_GPIO_EVENT Events[ANYSIZE_ARRAY];
} ACPI_GPIO_EVENTS, *PACPI_GPIO_EVENTS;

typedef struct _ACPI_GPIO_EVENT_WALK
{
    PPDO_DEVICE_DATA DeviceData;
    PACPI_GPIO_EVENTS Events;
    ULONG Count;
} ACPI_GPIO_EVENT_WALK, *PACPI_GPIO_EVENT_WALK;

static
BOOLEAN
AcpiGpioEventFindMethod(
    _In_ ACPI_HANDLE Controller,
    _In_ USHORT Pin,
    _In_ BOOLEAN Edge,
    _Out_ ACPI_HANDLE *Method,
    _Out_ PBOOLEAN PinArgument)
{
    static const CHAR Hex[] = "0123456789ABCDEF";
    CHAR Name[5];

    /* ACPI 6.5 section 5.6.5.3: _Exx and _Lxx take precedence over _EVT for event numbers up to 255 */
    if (Pin <= 0xFF)
    {
        Name[0] = '_';
        Name[1] = Edge ? 'E' : 'L';
        Name[2] = Hex[Pin >> 4];
        Name[3] = Hex[Pin & 0xF];
        Name[4] = ANSI_NULL;
        if (ACPI_SUCCESS(AcpiGetHandle(Controller, Name, Method)))
        {
            *PinArgument = FALSE;
            return TRUE;
        }
    }

    if (ACPI_SUCCESS(AcpiGetHandle(Controller, "_EVT", Method)))
    {
        *PinArgument = TRUE;
        return TRUE;
    }

    *Method = NULL;
    *PinArgument = FALSE;
    return FALSE;
}

static
ACPI_STATUS
AcpiGpioEventResource(
    _In_ ACPI_RESOURCE *Resource,
    _In_ PVOID Context)
{
    PACPI_GPIO_EVENT_WALK Walk = Context;
    PPDO_DEVICE_DATA DeviceData = Walk->DeviceData;
    ACPI_HANDLE Source;
    PACPI_GPIO_EVENT Event;
    ACPI_HANDLE Method;
    BOOLEAN PinArgument;
    BOOLEAN Edge;
    USHORT Pin;
    NTSTATUS Status;

    if (Resource->Type != ACPI_RESOURCE_TYPE_GPIO || Resource->Data.Gpio.ConnectionType != ACPI_RESOURCE_GPIO_TYPE_INT)
        return AE_OK;

    if (Resource->Data.Gpio.ResourceSource.StringPtr == NULL ||
        ACPI_FAILURE(AcpiGetHandle(NULL, Resource->Data.Gpio.ResourceSource.StringPtr, &Source)) ||
        Source != DeviceData->AcpiHandle)
    {
        DPRINT1("ACPI: _AEI GpioInt of another controller ignored\n");
        return AE_OK;
    }

    if (Resource->Data.Gpio.PinTableLength != 1 || Resource->Data.Gpio.PinTable == NULL)
    {
        DPRINT1("ACPI: _AEI GpioInt with %u pins ignored\n", Resource->Data.Gpio.PinTableLength);
        return AE_OK;
    }

    Pin = Resource->Data.Gpio.PinTable[0];
    Edge = (Resource->Data.Gpio.Triggering == ACPI_EDGE_SENSITIVE);
    if (!AcpiGpioEventFindMethod(DeviceData->AcpiHandle, Pin, Edge, &Method, &PinArgument))
    {
        DPRINT1("ACPI: _AEI pin 0x%x has no event method\n", Pin);
        return AE_OK;
    }

    if (Walk->Events == NULL)
    {
        Walk->Count++;
        return AE_OK;
    }

    ASSERT(Walk->Count < Walk->Events->Count);
    if (Walk->Count >= Walk->Events->Count)
        return AE_LIMIT;
    Event = &Walk->Events->Events[Walk->Count++];
    ASSERT(Event->Method == NULL);
    ASSERT(Event->Interrupt == NULL);

    Status = BuspAllocateSecondaryGsiv(DeviceData->Common.Self, &Event->Gsiv);
    if (NT_SUCCESS(Status))
    {
        Status = BuspRegisterConnectionResource(DeviceData,
                                                Resource,
                                                RH_SECONDARY_INTERRUPT_CONNECTION_ID(Event->Gsiv),
                                                CM_RESOURCE_CONNECTION_CLASS_GPIO,
                                                CM_RESOURCE_CONNECTION_TYPE_GPIO_IO);
    }
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("ACPI: _AEI pin 0x%x not connected: 0x%lx\n", Pin, Status);
        Event->Gsiv = 0;
        return AE_OK;
    }

    Event->Method = Method;
    Event->Pin = Pin;
    Event->PinArgument = PinArgument;
    Event->Shared = (Resource->Data.Gpio.Shareable == ACPI_SHARED);
    Event->Mode = Edge ? Latched : LevelSensitive;
    return AE_OK;
}

static
BOOLEAN
NTAPI
AcpiGpioEventService(
    _In_ PKINTERRUPT Interrupt,
    _In_ PVOID ServiceContext)
{
    PACPI_GPIO_EVENT Event = ServiceContext;
    ACPI_OBJECT Argument;
    ACPI_OBJECT_LIST Arguments;
    ACPI_STATUS Status;

    UNREFERENCED_PARAMETER(Interrupt);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Event != NULL);
    ASSERT(Event->Method != NULL);

    Argument.Type = ACPI_TYPE_INTEGER;
    Argument.Integer.Value = Event->Pin;
    Arguments.Count = 1;
    Arguments.Pointer = &Argument;
    Status = AcpiEvaluateObject(Event->Method, NULL, Event->PinArgument ? &Arguments : NULL, NULL);
    if (ACPI_FAILURE(Status))
        DPRINT1("ACPI: event method of GPIO pin 0x%x failed: %s\n", Event->Pin, AcpiFormatException(Status));

    return TRUE;
}

static
VOID
AcpiGpioEventConnect(
    _In_ PPDO_DEVICE_DATA DeviceData,
    _Inout_ PACPI_GPIO_EVENT Event)
{
    IO_CONNECT_INTERRUPT_PARAMETERS Parameters;
    KAFFINITY Affinity;
    KIRQL Irql;
    ULONG Vector;
    NTSTATUS Status;

    ASSERT(Event->Method != NULL);
    ASSERT(Event->Interrupt == NULL);

    Vector = HalGetInterruptVector(Internal, 0, Event->Gsiv, Event->Gsiv, &Irql, &Affinity);
    if (Affinity == 0)
    {
        DPRINT1("ACPI: GSIV 0x%lx of GPIO pin 0x%x has no vector\n", Event->Gsiv, Event->Pin);
        return;
    }

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Version = CONNECT_FULLY_SPECIFIED;
    Parameters.FullySpecified.PhysicalDeviceObject = DeviceData->Common.Self;
    Parameters.FullySpecified.InterruptObject = &Event->Interrupt;
    Parameters.FullySpecified.ServiceRoutine = AcpiGpioEventService;
    Parameters.FullySpecified.ServiceContext = Event;
    Parameters.FullySpecified.Vector = Vector;
    Parameters.FullySpecified.Irql = PASSIVE_LEVEL;
    Parameters.FullySpecified.SynchronizeIrql = PASSIVE_LEVEL;
    Parameters.FullySpecified.InterruptMode = Event->Mode;
    Parameters.FullySpecified.ShareVector = Event->Shared;
    Parameters.FullySpecified.ProcessorEnableMask = Affinity;
    Status = IoConnectInterruptEx(&Parameters);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("ACPI: GPIO pin 0x%x interrupt not connected: 0x%lx\n", Event->Pin, Status);
        Event->Interrupt = NULL;
    }
}

VOID
AcpiGpioEventsConnect(
    _In_ PPDO_DEVICE_DATA DeviceData)
{
    PACPI_GPIO_EVENTS Events = DeviceData->GpioEvents;
    ACPI_GPIO_EVENT_WALK Walk;
    ACPI_BUFFER Buffer;
    ACPI_STATUS Status;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    /* The secondary interrupts and their resource hub connections stay with the controller across restarts */
    if (Events == NULL)
    {
        Buffer.Length = ACPI_ALLOCATE_BUFFER;
        Buffer.Pointer = NULL;
        Status = AcpiGetEventResources(DeviceData->AcpiHandle, &Buffer);
        if (ACPI_FAILURE(Status))
            return;

        Walk.DeviceData = DeviceData;
        Walk.Events = NULL;
        Walk.Count = 0;
        Status = AcpiWalkResourceBuffer(&Buffer, AcpiGpioEventResource, &Walk);
        if (ACPI_FAILURE(Status) || Walk.Count == 0)
        {
            ACPI_FREE(Buffer.Pointer);
            return;
        }

        Events = ExAllocatePoolZero(NonPagedPool, FIELD_OFFSET(ACPI_GPIO_EVENTS, Events[Walk.Count]), ACPI_GPIO_EVENT_TAG);
        if (Events == NULL)
        {
            ACPI_FREE(Buffer.Pointer);
            return;
        }
        Events->Count = Walk.Count;
        Walk.Events = Events;
        Walk.Count = 0;
        Status = AcpiWalkResourceBuffer(&Buffer, AcpiGpioEventResource, &Walk);
        ACPI_FREE(Buffer.Pointer);
        ASSERT(ACPI_FAILURE(Status) || Walk.Count == Events->Count);

        DeviceData->GpioEvents = Events;
    }

    for (Index = 0; Index < Events->Count; Index++)
    {
        if (Events->Events[Index].Method != NULL)
            AcpiGpioEventConnect(DeviceData, &Events->Events[Index]);
    }
}

VOID
AcpiGpioEventsDisconnect(
    _In_ PPDO_DEVICE_DATA DeviceData)
{
    PACPI_GPIO_EVENTS Events = DeviceData->GpioEvents;
    IO_DISCONNECT_INTERRUPT_PARAMETERS Parameters;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Events == NULL)
        return;

    for (Index = 0; Index < Events->Count; Index++)
    {
        PACPI_GPIO_EVENT Event = &Events->Events[Index];

        if (Event->Interrupt == NULL)
            continue;

        ASSERT(Event->Method != NULL);

        /* Returns once the service routine has left the event method */
        RtlZeroMemory(&Parameters, sizeof(Parameters));
        Parameters.Version = CONNECT_FULLY_SPECIFIED;
        Parameters.ConnectionContext.InterruptObject = Event->Interrupt;
        IoDisconnectInterruptEx(&Parameters);
        Event->Interrupt = NULL;
    }
}

VOID
AcpiGpioEventsFree(
    _In_ PPDO_DEVICE_DATA DeviceData)
{
    PACPI_GPIO_EVENTS Events = DeviceData->GpioEvents;
    ULONG Index;

    if (Events == NULL)
        return;

    for (Index = 0; Index < Events->Count; Index++)
        ASSERT(Events->Events[Index].Interrupt == NULL);

    DeviceData->GpioEvents = NULL;
    ExFreePoolWithTag(Events, ACPI_GPIO_EVENT_TAG);
}
