/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the GPIO class extension's shared bank ISR and ACPI event delivery
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>
#include <stdint.h>
#include <string.h>

typedef void VOID, *PVOID, *WDFOBJECT;
typedef void *WDFDEVICE;
typedef int KIRQL, WDF_POWER_DEVICE_STATE;
typedef uint64_t ULONG64;
typedef unsigned ULONG, KINTERRUPT_MODE, KINTERRUPT_POLARITY;
typedef uint16_t USHORT, BANK_ID, PIN_NUMBER;
typedef uint8_t BOOLEAN, UCHAR;
typedef int NTSTATUS;
typedef struct _GPIOCLX_BANK GPIOCLX_BANK, *PGPIOCLX_BANK;
typedef struct { PGPIOCLX_BANK Bank; } TEST_INTERRUPT, *WDFINTERRUPT;
typedef struct { PVOID Context; } TEST_CONTROLLER;
typedef struct { BANK_ID BankId; ULONG64 EnabledMask, ActiveMask; } GPIO_QUERY_ACTIVE_INTERRUPTS_PARAMETERS;
typedef struct { BANK_ID BankId; ULONG64 PinMask, FailedMask; } GPIO_MASK_INTERRUPT_PARAMETERS;
typedef struct { BANK_ID BankId; ULONG64 ClearActiveMask, FailedClearMask; } GPIO_CLEAR_ACTIVE_INTERRUPTS_PARAMETERS;
typedef struct
{
    BANK_ID BankId;
    PIN_NUMBER PinNumber;
    KINTERRUPT_MODE InterruptMode;
    KINTERRUPT_POLARITY Polarity;
    UCHAR PullConfiguration;
    USHORT DebounceTimeout;
    PVOID VendorData;
    ULONG VendorDataLength;
} GPIO_ENABLE_INTERRUPT_PARAMETERS;
typedef struct { BANK_ID BankId; PIN_NUMBER PinNumber; } GPIO_DISABLE_INTERRUPT_PARAMETERS;
typedef struct
{
    VOID (*CLIENT_PreProcessControllerInterrupt)(PVOID, BANK_ID, ULONG64);
    NTSTATUS (*CLIENT_QueryActiveInterrupts)(PVOID, GPIO_QUERY_ACTIVE_INTERRUPTS_PARAMETERS *);
    NTSTATUS (*CLIENT_MaskInterrupts)(PVOID, GPIO_MASK_INTERRUPT_PARAMETERS *);
    NTSTATUS (*CLIENT_ClearActiveInterrupts)(PVOID, GPIO_CLEAR_ACTIVE_INTERRUPTS_PARAMETERS *);
    NTSTATUS (*CLIENT_UnmaskInterrupt)(PVOID, GPIO_ENABLE_INTERRUPT_PARAMETERS *);
    NTSTATUS (*CLIENT_EnableInterrupt)(PVOID, GPIO_ENABLE_INTERRUPT_PARAMETERS *);
    NTSTATUS (*CLIENT_DisableInterrupt)(PVOID, GPIO_DISABLE_INTERRUPT_PARAMETERS *);
} GPIO_CLIENT_REGISTRATION_PACKET, *PGPIO_CLIENT_REGISTRATION_PACKET;

#define _In_
#define _Out_
#define NTAPI
#define ASSERT HOST_CHECK
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define RtlZeroMemory(p,n) memset(p, 0, n)
#define NT_SUCCESS(s) ((s) >= 0)
#define GpioCxGetInterruptContext(i) (i)
#define KeGetCurrentIrql() Locked
#define WdfInterruptAcquireLock(i) do { HOST_CHECK(!Locked && (i) == &Shared); Locked = 1; } while (0)
#define WdfInterruptReleaseLock(i) do { HOST_CHECK(Locked && (i) == &Shared); Locked = 0; } while (0)
#define WdfInterruptQueueWorkItemForIsr(i) do { HOST_CHECK(Locked && (i) == &Shared); ++Queues; } while (0)
#define ExFreePoolWithTag(p,t) do { HOST_CHECK(!Locked && Allocated); --Allocated; free(p); } while (0)
#define KeAcquireSpinLock(l,k) do { HOST_CHECK(!Locked); *(k) = 0; Locked = 1; } while (0)
#define KeReleaseSpinLock(l,k) do { HOST_CHECK(Locked && !(k)); Locked = 0; } while (0)
#define KeWaitForSingleObject(e,r,m,a,t) HOST_CHECK(!Locked && !Device->LinesReady)
#define GpioCxGetDeviceContext(h) (h)
#define GpioCxConnectRegion(d) ((d)->RegionConnected = TRUE)
#define GpioCxDisconnectRegion(d) do { HOST_CHECK(!Allocated && !Locked); (d)->RegionConnected = FALSE; } while (0)
#define GpioCxRegisterSecondaryController(h,d) HOST_CHECK(!Locked && (d)->LinesReady && (d)->WorkItem && Allocated == 2)
#define IoAllocateWorkItem(d) (Device)
#define STATUS_SUCCESS 0
#define DEFINE_GUID(...)
#define ANYSIZE_ARRAY 1
#define _IRQL_requires_(i)
#define _In_reads_bytes_(n)
#define _Inout_
#define GPIOCLX_MAX_LINES 640
#include "gpioclx_region_defines.h"
enum { FALSE, TRUE, PASSIVE_LEVEL = 0, LevelSensitive = 0, Latched, InterruptActiveHigh, InterruptActiveLow, InterruptActiveBoth };
typedef ULONG64 *PULONG64;
typedef void (*PINTERFACE_REFERENCE)(PVOID), (*PINTERFACE_DEREFERENCE)(PVOID);
#include <libernt/drivers/acpigpio.h>
typedef struct
{
    PGPIO_CLIENT_REGISTRATION_PACKET Packet;
    TEST_CONTROLLER *Controller;
    struct { USHORT TotalPins, NumberOfPinsPerBank; struct { BOOLEAN ActiveInterruptsAutoClearOnRead; } Flags; } Info;
    struct { BOOLEAN (*DispatchInterrupt)(ULONG); } HalInfo;
    ACPI_GPIO_REGION_INTERFACE RegionInterface;
    BOOLEAN Started, RegionConnected;
    BOOLEAN LinesReady;
    PVOID WorkItem;
    unsigned PendingCount;
    USHORT BankCount;
    PGPIOCLX_BANK Banks;
    ULONG LineGsiv[GPIOCLX_MAX_LINES], LineMode[GPIOCLX_MAX_LINES], LinePolarity[GPIOCLX_MAX_LINES];
} GPIOCLX_DEVICE_CONTEXT, *PGPIOCLX_DEVICE_CONTEXT;
struct _GPIOCLX_BANK
{
    PGPIOCLX_DEVICE_CONTEXT Device;
    BANK_ID BankId;
    WDFINTERRUPT Interrupt;
    ULONG64 EnabledMask, PendingMask, EventMask, RunningMask;
    PACPI_GPIO_EVENT Events[64];
};
unsigned int HostChecks, HostCheckFailures;
static GPIOCLX_DEVICE_CONTEXT Device;
static GPIOCLX_BANK Banks[2];
static TEST_INTERRUPT Shared;
static unsigned Locked, Queues, Dispatched, Handled, Allocated, Enabled, Disabled;
static unsigned Stop, Nested, FailEnable, FailDispatch, FailUnmask;
static ULONG64 FailMask, FailClear;
static ULONG64 Active[2], Masked[2], Cleared[2], Unmasked[2];

#include "gpioclx_events.h"

static NTSTATUS
Events(PVOID Context, ULONG TotalPins, PACPI_GPIO_EVENT *List)
{
    static const USHORT Pins[] = {63, 65, 63, 0, 100};
    unsigned I;

    HOST_CHECK(!Locked && Context == &Device && TotalPins == 96);
    for (I = 0; I < sizeof(Pins) / sizeof(*Pins); ++I)
    {
        PACPI_GPIO_EVENT Event = calloc(1, sizeof(*Event));
        HOST_CHECK(Event != NULL);
        ++Allocated;
        Event->Pin = Pins[I];
        Event->InterruptFlags = I ? 2 : 5;
        Event->PullConfiguration = I ? 1 : 0;
        Event->DebounceTimeout = 12;
        Event->VendorDataLength = 1;
        Event->VendorData[0] = 9;
        *List = Event;
        List = &Event->Next;
    }
    return 0;
}

static void
CheckParams(GPIO_ENABLE_INTERRUPT_PARAMETERS *Params)
{
    HOST_CHECK(Params->DebounceTimeout == 12 && Params->PullConfiguration == Params->BankId);
    HOST_CHECK(Params->VendorDataLength == 1 && *(UCHAR *)Params->VendorData == 9);
    if (Params->BankId == 0)
        HOST_CHECK(Params->PinNumber == 63 && Params->InterruptMode == Latched && Params->Polarity == InterruptActiveBoth);
    else
        HOST_CHECK(Params->BankId == 1 && Params->PinNumber == 1 && Params->InterruptMode == LevelSensitive && Params->Polarity == InterruptActiveLow);
}

static NTSTATUS
Enable(PVOID Context, GPIO_ENABLE_INTERRUPT_PARAMETERS *Params)
{
    HOST_CHECK(Context == &Device && !Locked);
    CheckParams(Params);
    HOST_CHECK(Banks[Params->BankId].EnabledMask & (1ULL << Params->PinNumber));
    if (FailEnable && Params->BankId == 1)
        return -1;
    ++Enabled;
    return 0;
}

static NTSTATUS
Disable(PVOID Context, GPIO_DISABLE_INTERRUPT_PARAMETERS *Params)
{
    HOST_CHECK(Context == &Device && !Locked);
    HOST_CHECK(!(Banks[Params->BankId].EnabledMask & (1ULL << Params->PinNumber)));
    HOST_CHECK(!Banks[Params->BankId].Events[Params->PinNumber]);
    ++Disabled;
    return 0;
}

static NTSTATUS
Query(PVOID Context, GPIO_QUERY_ACTIVE_INTERRUPTS_PARAMETERS *Params)
{
    HOST_CHECK(Context == &Device && Locked);
    Params->ActiveMask = Active[Params->BankId];
    return 0;
}

static NTSTATUS
Mask(PVOID Context, GPIO_MASK_INTERRUPT_PARAMETERS *Params)
{
    HOST_CHECK(Context == &Device && Locked);
    Params->FailedMask = Params->PinMask & FailMask;
    Masked[Params->BankId] |= Params->PinMask & ~FailMask;
    return Params->FailedMask ? -1 : 0;
}

static NTSTATUS
Clear(PVOID Context, GPIO_CLEAR_ACTIVE_INTERRUPTS_PARAMETERS *Params)
{
    HOST_CHECK(Context == &Device && Locked);
    HOST_CHECK(!(Params->ClearActiveMask & ~Masked[Params->BankId]));
    Params->FailedClearMask = Params->ClearActiveMask & FailClear;
    Cleared[Params->BankId] |= Params->ClearActiveMask & ~FailClear;
    Active[Params->BankId] &= ~(Params->ClearActiveMask & ~FailClear);
    return Params->FailedClearMask ? -1 : 0;
}

static NTSTATUS
Unmask(PVOID Context, GPIO_ENABLE_INTERRUPT_PARAMETERS *Params)
{
    HOST_CHECK(Context == &Device && Locked);
    HOST_CHECK(Cleared[Params->BankId] & (1ULL << Params->PinNumber));
    if (Params->PinNumber)
        CheckParams(Params);
    if (FailUnmask)
        return -1;
    Unmasked[Params->BankId] |= 1ULL << Params->PinNumber;
    return 0;
}

static BOOLEAN
DispatchHal(ULONG Gsiv)
{
    HOST_CHECK(Locked && Gsiv == 32);
    ++Handled;
    return TRUE;
}

static NTSTATUS
DispatchEvent(PVOID Context, USHORT Pin, BOOLEAN Edge)
{
    HOST_CHECK(Context == &Device && !Locked);
    HOST_CHECK((Pin == 63 && Edge) || (Pin == 65 && !Edge));
    HOST_CHECK(!(Unmasked[Pin / 64] & (1ULL << (Pin % 64))));
    ++Dispatched;
    if (Stop)
        GpioCxDisableEvents(&Device);
    else if (Nested)
    {
        Nested = 0;
        HOST_CHECK(Pin == 63);
        Active[0] = 1ULL << 63;
        Active[1] = 2;
        WdfInterruptAcquireLock(&Shared);
        HOST_CHECK(GpioCxEvtInterruptIsr(&Shared, 0));
        WdfInterruptReleaseLock(&Shared);
        HOST_CHECK(!Banks[0].PendingMask && Banks[1].PendingMask == 2);
        GpioCxEvtInterruptWorkItem(&Shared, NULL);
    }
    return FailDispatch ? -1 : 0;
}

static BOOLEAN
Fire(ULONG64 First, ULONG64 Second)
{
    BOOLEAN Handled;
    Active[0] = First;
    Active[1] = Second;
    Unmasked[0] = Unmasked[1] = 0;
    Masked[0] = Masked[1] = 0;
    Cleared[0] = Cleared[1] = 0;
    WdfInterruptAcquireLock(&Shared);
    Handled = GpioCxEvtInterruptIsr(&Shared, 0);
    WdfInterruptReleaseLock(&Shared);
    return Handled;
}

int main(void)
{
    GPIO_CLIENT_REGISTRATION_PACKET Packet = {NULL, Query, Mask, Clear, Unmask, Enable, Disable};
    TEST_CONTROLLER Controller = {&Device};
    const ULONG64 Edge = 1ULL << 63;
    unsigned I;

    Device.Controller = &Controller;
    Device.Packet = &Packet;
    Device.BankCount = 2;
    Device.Banks = Banks;
    Device.Info.NumberOfPinsPerBank = 64;
    Device.Info.TotalPins = 96;
    Device.Started = Device.RegionConnected = TRUE;
    Device.RegionInterface.Context = &Device;
    Device.RegionInterface.QueryEvents = Events;
    Device.RegionInterface.DispatchEvent = DispatchEvent;
    Device.HalInfo.DispatchInterrupt = DispatchHal;
    Device.LineGsiv[0] = 32;
    Shared.Bank = &Banks[0];
    for (I = 0; I < 2; ++I)
    {
        Banks[I].Device = &Device;
        Banks[I].Interrupt = &Shared;
        Banks[I].BankId = I;
    }
    Banks[0].EnabledMask = 1;
    GpioCxEnableEvents(&Device);
    HOST_CHECK(Enabled == 2 && Allocated == 2 && Banks[0].EventMask == Edge && Banks[1].EventMask == 2);
    HOST_CHECK(Fire(Edge | 5, 2));
    HOST_CHECK(Queues == 1 && Handled == 1 && !Dispatched);
    HOST_CHECK(Masked[0] == Banks[0].EnabledMask && Masked[1] == 2);
    HOST_CHECK(Banks[0].PendingMask == (1ULL << 63) && Banks[1].PendingMask == 2);
    HOST_CHECK(Unmasked[0] == 1 && !Unmasked[1]);
    GpioCxEvtInterruptWorkItem(&Shared, NULL);
    HOST_CHECK(Dispatched == 2 && !Locked);
    HOST_CHECK(Unmasked[0] == Banks[0].EnabledMask && Unmasked[1] == 2);
    HOST_CHECK(!Banks[0].PendingMask && !Banks[1].PendingMask);
    HOST_CHECK(Fire(1, 0) && Queues == 1 && Handled == 2);
    HOST_CHECK(!Fire(4, 0) && !Masked[0]);
    Nested = 1;
    HOST_CHECK(Fire(Edge, 0));
    GpioCxEvtInterruptWorkItem(&Shared, NULL);
    HOST_CHECK(Dispatched == 4 && Unmasked[0] == Edge && Unmasked[1] == 2);
    HOST_CHECK(!Banks[0].RunningMask && !Banks[1].RunningMask);
    Stop = 1;
    HOST_CHECK(Fire(Edge, 2));
    GpioCxEvtInterruptWorkItem(&Shared, NULL);
    HOST_CHECK(Dispatched == 5 && !Unmasked[0] && !Unmasked[1] && !Allocated && Disabled == 2);
    HOST_CHECK(Banks[0].EnabledMask == 1 && !Banks[1].EnabledMask && !Banks[1].PendingMask);
    Stop = 0;
    FailEnable = 1;
    GpioCxEnableEvents(&Device);
    HOST_CHECK(Allocated == 1 && !Banks[1].EventMask && !Banks[1].Events[1]);
    FailEnable = 0;
    GpioCxEnableEvents(&Device);
    HOST_CHECK(Allocated == 2 && Enabled == 4);
    FailMask = Edge;
    HOST_CHECK(Fire(Edge | 1, 2));
    HOST_CHECK(Cleared[0] == 1 && !Banks[0].PendingMask && Handled == 3);
    FailMask = 0;
    FailUnmask = 1;
    GpioCxEvtInterruptWorkItem(&Shared, NULL);
    HOST_CHECK(Dispatched == 6 && !Banks[1].EnabledMask);
    FailUnmask = 0;
    FailClear = Edge;
    HOST_CHECK(Fire(Edge, 2));
    HOST_CHECK(!Cleared[0] && !Banks[0].PendingMask && Banks[0].EnabledMask == 1);
    FailClear = 0;
    GpioCxDisableEvents(&Device);
    GpioCxEnableEvents(&Device);
    FailDispatch = 1;
    HOST_CHECK(Fire(Edge, 2));
    GpioCxEvtInterruptWorkItem(&Shared, NULL);
    HOST_CHECK(Dispatched == 8 && !Unmasked[0] && !Unmasked[1] && !Fire(Edge, 2));
    GpioCxDisableEvents(&Device);
    HOST_CHECK(Enabled == Disabled && !Allocated && !Locked);
    FailDispatch = 0;
    HOST_CHECK(GpioCxEvtPreD0EntryPostHardwareEnabled(&Device, 0) == 0);
    HOST_CHECK(Fire(Edge, 2));
    HOST_CHECK(GpioCxEvtPreD0ExitPreHardwareDisabled(&Device, 0) == 0);
    GpioCxEvtInterruptWorkItem(&Shared, NULL);
    HOST_CHECK(!Allocated && !Device.RegionConnected && !Device.LinesReady && Dispatched == 8);
    return HOST_CHECK_DONE();
}
