/*
 * PROJECT:     LiberNT Kernel-Mode Driver Framework
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GPIO KMDF class extension
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 */

#include "classlibrary.h"
#include <gpio.h>
#include <gpioclx.h>
#include <initguid.h>
#include <libernt/drivers/reshubio.h>
#include <libernt/drivers/acpigpio.h>
#include <ndk/haltypes.h>

#define NDEBUG
#include <debug.h>

#define GPIOCLX_MAX_CONNECTION_PINS 64
#define GPIOCLX_CLIENT_VERSION_MAX 4

typedef struct _GPIOCLX_DRIVER_CONTEXT
{
    GPIO_CLIENT_REGISTRATION_PACKET Packet;
    BOOLEAN Registered;
} GPIOCLX_DRIVER_CONTEXT, *PGPIOCLX_DRIVER_CONTEXT;

struct _GPIOCLX_DEVICE_CONTEXT;

typedef struct _GPIOCLX_BANK
{
    struct _GPIOCLX_DEVICE_CONTEXT *Device;
    BANK_ID BankId;
    ULONG Gsiv;
    WDFINTERRUPT Interrupt;
    KSPIN_LOCK Lock;
    KIRQL OldIrql;
    ULONG64 EnabledMask;
    ULONG64 PendingMask;
    ULONG64 EventMask;
    ULONG64 RunningMask;
    PACPI_GPIO_EVENT Events[64];
} GPIOCLX_BANK, *PGPIOCLX_BANK;

typedef struct _GPIOCLX_INTERRUPT_CONTEXT
{
    PGPIOCLX_BANK Bank;
} GPIOCLX_INTERRUPT_CONTEXT, *PGPIOCLX_INTERRUPT_CONTEXT;

typedef struct _GPIOCLX_CONTROLLER
{
    struct _GPIOCLX_DEVICE_CONTEXT *Device;
    PVOID Reserved;
    DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) UCHAR Context[1];
} GPIOCLX_CONTROLLER, *PGPIOCLX_CONTROLLER;

#define GPIOCLX_MAX_LINES 640

typedef struct _GPIOCLX_DEVICE_CONTEXT
{
    WDFDRIVER Driver;
    PDEVICE_OBJECT Pdo;
    BOOLEAN HalRegistered;
    UCHAR LineMode[GPIOCLX_MAX_LINES];
    UCHAR LinePolarity[GPIOCLX_MAX_LINES];
    ULONG LineGsiv[GPIOCLX_MAX_LINES];
    HAL_SECONDARY_INTERRUPT_INFORMATION HalInfo;
    CHAR OwnerName[64];
    USHORT OwnerNameLength;
    PIO_WORKITEM WorkItem;
    KSPIN_LOCK PendingLock;
    KEVENT WorkIdle;
    BOOLEAN WorkQueued;
    BOOLEAN LinesReady;
    ULONG PendingCount;
    struct { ULONG Gsiv; KINTERRUPT_MODE Mode; KINTERRUPT_POLARITY Polarity; BOOLEAN Enable; } Pending[64];
    PGPIO_CLIENT_REGISTRATION_PACKET Packet;
    PGPIOCLX_CONTROLLER Controller;
    CLIENT_CONTROLLER_BASIC_INFORMATION Info;
    USHORT BankCount;
    PGPIOCLX_BANK Banks;
    KSPIN_LOCK FallbackLock;
    KIRQL FallbackIrql;
    BOOLEAN Initialized;
    BOOLEAN Prepared;
    BOOLEAN Started;
    BOOLEAN StartedOnce;
    WDFQUEUE Queue;
    ACPI_GPIO_REGION_INTERFACE RegionInterface;
    BOOLEAN RegionConnected;
    KMUTEX RegionLock;
    LIST_ENTRY RegionConnections;
} GPIOCLX_DEVICE_CONTEXT, *PGPIOCLX_DEVICE_CONTEXT;

typedef struct _GPIOCLX_FILE_CONTEXT
{
    LARGE_INTEGER ConnectionId;
    BANK_ID BankId;
    USHORT PinCount;
    PIN_NUMBER Pins[GPIOCLX_MAX_CONNECTION_PINS];
    GPIO_CONNECT_IO_PINS_MODE Mode;
    UCHAR IoRestriction;
    UCHAR PullConfiguration;
    USHORT DebounceTimeout;
    USHORT DriveStrength;
    BOOLEAN Connected;
} GPIOCLX_FILE_CONTEXT, *PGPIOCLX_FILE_CONTEXT;

/* A GeneralPurposeIo Connection the firmware has used, kept connected in the direction of its first access */
typedef struct _GPIOCLX_REGION_CONNECTION
{
    LIST_ENTRY Link;
    GPIOCLX_FILE_CONTEXT File;
    ULONG Length;
    UCHAR Descriptor[ANYSIZE_ARRAY];
} GPIOCLX_REGION_CONNECTION, *PGPIOCLX_REGION_CONNECTION;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(GPIOCLX_DRIVER_CONTEXT, GpioCxGetDriverContext)
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(GPIOCLX_DEVICE_CONTEXT, GpioCxGetDeviceContext)
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(GPIOCLX_INTERRUPT_CONTEXT, GpioCxGetInterruptContext)
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(GPIOCLX_FILE_CONTEXT, GpioCxGetFileContext)

#pragma pack(push, 1)
typedef struct _GPIOCLX_ACPI_GPIO_DESCRIPTOR
{
    UCHAR Tag;
    USHORT Length;
    UCHAR RevisionId;
    UCHAR ConnectionType;
    USHORT GeneralFlags;
    USHORT InterruptIoFlags;
    UCHAR PinConfiguration;
    USHORT DriveStrength;
    USHORT DebounceTimeout;
    USHORT PinTableOffset;
    UCHAR ResourceSourceIndex;
    USHORT ResourceSourceNameOffset;
    USHORT VendorDataOffset;
    USHORT VendorDataLength;
} GPIOCLX_ACPI_GPIO_DESCRIPTOR, *PGPIOCLX_ACPI_GPIO_DESCRIPTOR;

static VOID GpioCxConnectRegion(_In_ PGPIOCLX_DEVICE_CONTEXT Device);
static VOID GpioCxDisconnectRegion(_In_ PGPIOCLX_DEVICE_CONTEXT Device);
static NTSTATUS GpioCxParseDescriptor(_In_ PGPIOCLX_DEVICE_CONTEXT Device,
                                      _In_ PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties,
                                      _In_ UCHAR ExpectedType,
                                      _Inout_ PGPIOCLX_FILE_CONTEXT File);
#pragma pack(pop)

#define GPIOCLX_ACPI_GPIO_TAG 0x8C
#define GPIOCLX_ACPI_GPIO_CONNECTION_INT 0x00
#define GPIOCLX_ACPI_GPIO_CONNECTION_IO 0x01
#define GPIOCLX_ACPI_IO_RESTRICTION_MASK 0x03
#define GPIOCLX_ACPI_IO_RESTRICTION_INPUT 0x01
#define GPIOCLX_ACPI_IO_RESTRICTION_OUTPUT 0x02
#define GPIOCLX_ACPI_INT_EDGE 0x0001
#define GPIOCLX_ACPI_INT_POLARITY_MASK 0x0006
#define GPIOCLX_ACPI_INT_POLARITY_LOW 0x0002
#define GPIOCLX_ACPI_INT_POLARITY_BOTH 0x0004

static
PGPIOCLX_DEVICE_CONTEXT
GpioCxDeviceFromControllerContext(
    _In_ PVOID Context)
{
    PGPIOCLX_CONTROLLER Controller;

    if (Context == NULL)
        return NULL;

    Controller = CONTAINING_RECORD(Context, GPIOCLX_CONTROLLER, Context);
    return Controller->Device;
}

static
VOID
GpioCxAcquireBankLock(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ BANK_ID BankId)
{
    PGPIOCLX_BANK Bank;

    if (Device->Banks == NULL || BankId >= Device->BankCount)
    {
        KeAcquireSpinLock(&Device->FallbackLock, &Device->FallbackIrql);
        return;
    }

    Bank = &Device->Banks[BankId];
    if (Bank->Interrupt != NULL)
        WdfInterruptAcquireLock(Bank->Interrupt);
    else
        KeAcquireSpinLock(&Bank->Lock, &Bank->OldIrql);
}

static
VOID
GpioCxReleaseBankLock(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ BANK_ID BankId)
{
    PGPIOCLX_BANK Bank;

    if (Device->Banks == NULL || BankId >= Device->BankCount)
    {
        KeReleaseSpinLock(&Device->FallbackLock, Device->FallbackIrql);
        return;
    }

    Bank = &Device->Banks[BankId];
    if (Bank->Interrupt != NULL)
        WdfInterruptReleaseLock(Bank->Interrupt);
    else
        KeReleaseSpinLock(&Bank->Lock, Bank->OldIrql);
}

static
ULONG
GpioCxLowestPin(
    _In_ ULONG64 Mask)
{
#ifdef _MSC_VER
    ULONG Index;

    if (!_BitScanForward(&Index, (ULONG)Mask))
    {
        _BitScanForward(&Index, (ULONG)(Mask >> 32));
        Index += 32;
    }
    return Index;
#else
    return (ULONG)__builtin_ctzll(Mask);
#endif
}

static
VOID
GpioCxEventParameters(
    _In_ PGPIOCLX_BANK Bank,
    _In_ PIN_NUMBER Pin,
    _In_ PACPI_GPIO_EVENT Event,
    _Out_ GPIO_ENABLE_INTERRUPT_PARAMETERS *Params)
{
    USHORT Flags = Event->InterruptFlags;

    ASSERT(Pin < Bank->Device->Info.NumberOfPinsPerBank);
    ASSERT(Event->Pin == (ULONG)Bank->BankId * Bank->Device->Info.NumberOfPinsPerBank + Pin);
    RtlZeroMemory(Params, sizeof(*Params));
    Params->BankId = Bank->BankId;
    Params->PinNumber = Pin;
    Params->InterruptMode = (Flags & GPIOCLX_ACPI_INT_EDGE) ? Latched : LevelSensitive;
    if ((Flags & GPIOCLX_ACPI_INT_POLARITY_MASK) == GPIOCLX_ACPI_INT_POLARITY_LOW)
        Params->Polarity = InterruptActiveLow;
    else if ((Flags & GPIOCLX_ACPI_INT_POLARITY_MASK) == GPIOCLX_ACPI_INT_POLARITY_BOTH)
        Params->Polarity = InterruptActiveBoth;
    else
        Params->Polarity = InterruptActiveHigh;
    Params->PullConfiguration = Event->PullConfiguration;
    Params->DebounceTimeout = Event->DebounceTimeout;
    Params->VendorDataLength = Event->VendorDataLength;
    Params->VendorData = Event->VendorDataLength ? Event->VendorData : NULL;
}

static
BOOLEAN
GpioCxServiceBank(
    _In_ PGPIOCLX_BANK Bank)
{
    PGPIOCLX_DEVICE_CONTEXT Device = Bank->Device;
    PGPIO_CLIENT_REGISTRATION_PACKET Packet = Device->Packet;
    PVOID Context = Device->Controller->Context;
    GPIO_QUERY_ACTIVE_INTERRUPTS_PARAMETERS Query;
    GPIO_MASK_INTERRUPT_PARAMETERS Mask;
    GPIO_CLEAR_ACTIVE_INTERRUPTS_PARAMETERS Clear;
    NTSTATUS Status;

    if (!Device->Started || Bank->EnabledMask == 0)
        return FALSE;

    if (Packet->CLIENT_PreProcessControllerInterrupt != NULL)
        Packet->CLIENT_PreProcessControllerInterrupt(Context, Bank->BankId, Bank->EnabledMask);

    if (Packet->CLIENT_QueryActiveInterrupts == NULL)
        return FALSE;

    RtlZeroMemory(&Query, sizeof(Query));
    Query.BankId = Bank->BankId;
    Query.EnabledMask = Bank->EnabledMask & ~(Bank->PendingMask | Bank->RunningMask);
    if (!Query.EnabledMask)
        return FALSE;
    Status = Packet->CLIENT_QueryActiveInterrupts(Context, &Query);
    Query.ActiveMask &= Query.EnabledMask;
    if (!NT_SUCCESS(Status) || Query.ActiveMask == 0)
        return FALSE;

    if (Packet->CLIENT_MaskInterrupts != NULL)
    {
        RtlZeroMemory(&Mask, sizeof(Mask));
        Mask.BankId = Bank->BankId;
        Mask.PinMask = Query.ActiveMask;
        Status = Packet->CLIENT_MaskInterrupts(Context, &Mask);
        if (!NT_SUCCESS(Status) && !Mask.FailedMask)
            return FALSE;
        Query.ActiveMask &= ~Mask.FailedMask;
        if (!Query.ActiveMask)
            return FALSE;
    }

    if (!Device->Info.Flags.ActiveInterruptsAutoClearOnRead && Packet->CLIENT_ClearActiveInterrupts != NULL)
    {
        RtlZeroMemory(&Clear, sizeof(Clear));
        Clear.BankId = Bank->BankId;
        Clear.ClearActiveMask = Query.ActiveMask;
        Status = Packet->CLIENT_ClearActiveInterrupts(Context, &Clear);
        if (!NT_SUCCESS(Status) && !Clear.FailedClearMask)
            Clear.FailedClearMask = Query.ActiveMask;
        Bank->EnabledMask &= ~(Clear.FailedClearMask & Query.ActiveMask & Bank->EventMask);
        Query.ActiveMask &= ~Clear.FailedClearMask;
    }

    {
        ULONG64 Active = Query.ActiveMask & ~Bank->EventMask;

        while (Active != 0)
        {
            ULONG Pin = GpioCxLowestPin(Active);
            ULONG Line = (ULONG)Bank->BankId * Device->Info.NumberOfPinsPerBank + Pin;

            Active &= ~(1ULL << Pin);
            if (Line < GPIOCLX_MAX_LINES && Device->LineGsiv[Line] != 0 &&
                Device->HalInfo.DispatchInterrupt != NULL &&
                Device->HalInfo.DispatchInterrupt(Device->LineGsiv[Line]) &&
                Packet->CLIENT_UnmaskInterrupt != NULL)
            {
                GPIO_ENABLE_INTERRUPT_PARAMETERS Unmask;

                RtlZeroMemory(&Unmask, sizeof(Unmask));
                Unmask.BankId = Bank->BankId;
                Unmask.PinNumber = (PIN_NUMBER)Pin;
                Unmask.InterruptMode = (KINTERRUPT_MODE)Device->LineMode[Line];
                Unmask.Polarity = (KINTERRUPT_POLARITY)Device->LinePolarity[Line];
                Packet->CLIENT_UnmaskInterrupt(Context, &Unmask);
            }
        }
    }

    Bank->PendingMask |= Query.ActiveMask & Bank->EventMask;
    ASSERT(!(Bank->PendingMask & Bank->RunningMask));
    return TRUE;
}

static
BOOLEAN
NTAPI
GpioCxEvtInterruptIsr(
    _In_ WDFINTERRUPT Interrupt,
    _In_ ULONG MessageId)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetInterruptContext(Interrupt)->Bank->Device;
    BOOLEAN Handled = FALSE;
    BOOLEAN Queue = FALSE;
    USHORT Index;

    UNREFERENCED_PARAMETER(MessageId);

    for (Index = 0; Index < Device->BankCount; Index++)
    {
        PGPIOCLX_BANK Bank = &Device->Banks[Index];

        if (Bank->Interrupt == Interrupt && GpioCxServiceBank(Bank))
        {
            Handled = TRUE;
            if (Bank->PendingMask)
                Queue = TRUE;
        }
    }
    if (Queue)
        WdfInterruptQueueWorkItemForIsr(Interrupt);
    return Handled;
}

static
NTSTATUS
GpioCxResolveInterruptLine(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ ULONG Gsiv,
    _Out_ PGPIOCLX_FILE_CONTEXT Line,
    _Out_ KINTERRUPT_MODE *Mode,
    _Out_ KINTERRUPT_POLARITY *Polarity)
{
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties;
    LARGE_INTEGER ConnectionId;
    USHORT Flags;
    NTSTATUS Status;

    ConnectionId.QuadPart = (LONGLONG)RH_SECONDARY_INTERRUPT_CONNECTION_ID(Gsiv);
    Status = WdfCxQueryConnectionProperties(ConnectionId, &Properties);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlZeroMemory(Line, sizeof(*Line));
    Status = GpioCxParseDescriptor(Device, Properties, GPIOCLX_ACPI_GPIO_CONNECTION_INT, Line);
    if (NT_SUCCESS(Status))
    {
        Flags = ((PGPIOCLX_ACPI_GPIO_DESCRIPTOR)Properties->ConnectionProperties)->InterruptIoFlags;
        *Mode = (Flags & GPIOCLX_ACPI_INT_EDGE) ? Latched : LevelSensitive;
        if ((Flags & GPIOCLX_ACPI_INT_POLARITY_MASK) == GPIOCLX_ACPI_INT_POLARITY_LOW)
            *Polarity = InterruptActiveLow;
        else if ((Flags & GPIOCLX_ACPI_INT_POLARITY_MASK) == GPIOCLX_ACPI_INT_POLARITY_BOTH)
            *Polarity = InterruptActiveBoth;
        else
            *Polarity = InterruptActiveHigh;
    }
    ExFreePoolWithTag(Properties, WDFCX_TAG);
    if (NT_SUCCESS(Status) && Line->PinCount != 1)
        Status = STATUS_NOT_SUPPORTED;
    return Status;
}

static
VOID
GpioCxApplyInterruptLine(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ ULONG Gsiv,
    _In_ KINTERRUPT_MODE Mode,
    _In_ KINTERRUPT_POLARITY Polarity,
    _In_ BOOLEAN Enable)
{
    GPIOCLX_FILE_CONTEXT Line;
    PGPIOCLX_BANK Bank;
    ULONG PinsPerBank = Device->Info.NumberOfPinsPerBank;
    ULONG LineNumber;
    NTSTATUS Status;

    if (PinsPerBank == 0 || !Device->Started)
        return;
    if (!NT_SUCCESS(GpioCxResolveInterruptLine(Device, Gsiv, &Line, &Mode, &Polarity)) || Line.BankId >= Device->BankCount)
        return;
    Bank = &Device->Banks[Line.BankId];
    LineNumber = (ULONG)Line.BankId * PinsPerBank + Line.Pins[0];
    if (LineNumber >= GPIOCLX_MAX_LINES || Line.Pins[0] >= 64)
        return;

    if (Enable)
    {
        GPIO_ENABLE_INTERRUPT_PARAMETERS Params;

        if (Device->Packet->CLIENT_EnableInterrupt == NULL)
            return;
        RtlZeroMemory(&Params, sizeof(Params));
        Params.BankId = Bank->BankId;
        Params.PinNumber = Line.Pins[0];
        Params.InterruptMode = Mode;
        Params.Polarity = Polarity;
        Params.PullConfiguration = Line.PullConfiguration;
        Params.DebounceTimeout = Line.DebounceTimeout;

        /*
         * CLIENT_EnableInterrupt runs at PASSIVE_LEVEL and owns the
         * responsibility for taking the bank interrupt lock while changing
         * memory-mapped interrupt registers.  Publish the line to the ISR
         * under that lock, but do not hold it across the client callback.
         */
        GpioCxAcquireBankLock(Device, Bank->BankId);
        if ((Bank->EventMask & (1ULL << Params.PinNumber)) ||
            (Device->LineGsiv[LineNumber] && Device->LineGsiv[LineNumber] != Gsiv))
        {
            GpioCxReleaseBankLock(Device, Bank->BankId);
            return;
        }
        Device->LineMode[LineNumber] = (UCHAR)Mode;
        Device->LinePolarity[LineNumber] = (UCHAR)Polarity;
        Device->LineGsiv[LineNumber] = Gsiv;
        Bank->EnabledMask |= 1ULL << Params.PinNumber;
        GpioCxReleaseBankLock(Device, Bank->BankId);
        Status = Device->Packet->CLIENT_EnableInterrupt(Device->Controller->Context, &Params);
        if (!NT_SUCCESS(Status))
        {
            GpioCxAcquireBankLock(Device, Bank->BankId);
            Bank->EnabledMask &= ~(1ULL << Params.PinNumber);
            Device->LineGsiv[LineNumber] = 0;
            GpioCxReleaseBankLock(Device, Bank->BankId);
        }
    }
    else
    {
        GPIO_DISABLE_INTERRUPT_PARAMETERS Params;

        if (Device->Packet->CLIENT_DisableInterrupt == NULL)
            return;
        RtlZeroMemory(&Params, sizeof(Params));
        Params.BankId = Bank->BankId;
        Params.PinNumber = Line.Pins[0];
        GpioCxAcquireBankLock(Device, Bank->BankId);
        if ((Bank->EventMask & (1ULL << Params.PinNumber)) || Device->LineGsiv[LineNumber] != Gsiv)
        {
            GpioCxReleaseBankLock(Device, Bank->BankId);
            return;
        }
        GpioCxReleaseBankLock(Device, Bank->BankId);
        Status = Device->Packet->CLIENT_DisableInterrupt(Device->Controller->Context, &Params);
        if (NT_SUCCESS(Status))
        {
            GpioCxAcquireBankLock(Device, Bank->BankId);
            Bank->EnabledMask &= ~(1ULL << Params.PinNumber);
            Device->LineGsiv[LineNumber] = 0;
            GpioCxReleaseBankLock(Device, Bank->BankId);
        }
    }
}

static
VOID
NTAPI
GpioCxSecondaryWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PGPIOCLX_DEVICE_CONTEXT Device = Context;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);
    if (Device == NULL)
        return;
    for (;;)
    {
        ULONG Gsiv;
        KINTERRUPT_MODE Mode;
        KINTERRUPT_POLARITY Polarity;
        BOOLEAN Enable;

        KeAcquireSpinLock(&Device->PendingLock, &OldIrql);
        if (Device->PendingCount == 0)
        {
            Device->WorkQueued = FALSE;
            KeSetEvent(&Device->WorkIdle, IO_NO_INCREMENT, FALSE);
            KeReleaseSpinLock(&Device->PendingLock, OldIrql);
            return;
        }
        Gsiv = Device->Pending[0].Gsiv;
        Mode = Device->Pending[0].Mode;
        Polarity = Device->Pending[0].Polarity;
        Enable = Device->Pending[0].Enable;
        Device->PendingCount--;
        RtlMoveMemory(&Device->Pending[0], &Device->Pending[1], Device->PendingCount * sizeof(Device->Pending[0]));
        KeReleaseSpinLock(&Device->PendingLock, OldIrql);
        GpioCxApplyInterruptLine(Device, Gsiv, Mode, Polarity, Enable);
    }
}

static
NTSTATUS
GpioCxQueueInterruptLine(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ ULONG Gsiv,
    _In_ KINTERRUPT_MODE Mode,
    _In_ KINTERRUPT_POLARITY Polarity,
    _In_ BOOLEAN Enable)
{
    KIRQL OldIrql;
    BOOLEAN Queue = FALSE;

    KeAcquireSpinLock(&Device->PendingLock, &OldIrql);
    if (!Device->LinesReady)
    {
        KeReleaseSpinLock(&Device->PendingLock, OldIrql);
        return STATUS_INVALID_DEVICE_STATE;
    }
    ASSERT(Device->WorkItem != NULL);
    if (Device->PendingCount >= RTL_NUMBER_OF(Device->Pending))
    {
        KeReleaseSpinLock(&Device->PendingLock, OldIrql);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Device->Pending[Device->PendingCount].Gsiv = Gsiv;
    Device->Pending[Device->PendingCount].Mode = Mode;
    Device->Pending[Device->PendingCount].Polarity = Polarity;
    Device->Pending[Device->PendingCount].Enable = Enable;
    Device->PendingCount++;
    if (!Device->WorkQueued)
    {
        Device->WorkQueued = TRUE;
        KeClearEvent(&Device->WorkIdle);
        Queue = TRUE;
    }
    KeReleaseSpinLock(&Device->PendingLock, OldIrql);
    if (Queue)
        IoQueueWorkItem(Device->WorkItem, GpioCxSecondaryWorker, DelayedWorkQueue, Device);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GpioCxHalEnableInterrupt(
    _In_ PVOID Context,
    _In_ ULONG Gsiv,
    _In_ KINTERRUPT_MODE Mode,
    _In_ KINTERRUPT_POLARITY Polarity)
{
    return GpioCxQueueInterruptLine(Context, Gsiv, Mode, Polarity, TRUE);
}

static
VOID
NTAPI
GpioCxHalDisableInterrupt(
    _In_ PVOID Context,
    _In_ ULONG Gsiv)
{
    GpioCxQueueInterruptLine(Context, Gsiv, LevelSensitive, InterruptActiveHigh, FALSE);
}

static
VOID
GpioCxRegisterSecondaryController(
    _In_ WDFDEVICE DeviceHandle,
    _In_ PGPIOCLX_DEVICE_CONTEXT Device)
{
    HAL_SECONDARY_INTERRUPT_INTERFACE Interface;
    WDF_INTERRUPT_INFO Info;
    WCHAR NameBuffer[96];
    UNICODE_STRING Name;
    ANSI_STRING Owner;
    ULONG Length = 0;
    NTSTATUS Status;

    ASSERT(Device->WorkItem != NULL);
    if (!Device->HalRegistered)
    {
        Device->Pdo = WdfDeviceWdmGetPhysicalDevice(DeviceHandle);
        RtlZeroMemory(&Device->HalInfo, sizeof(Device->HalInfo));
        Status = HalQuerySystemInformation(HalSecondaryInterruptInformation, sizeof(Device->HalInfo), &Device->HalInfo, &Length);
        if (!NT_SUCCESS(Status))
            return;
        Status = IoGetDeviceProperty(Device->Pdo, DevicePropertyPhysicalDeviceObjectName, sizeof(NameBuffer), NameBuffer, &Length);
        if (!NT_SUCCESS(Status))
            return;
        Name.Buffer = NameBuffer;
        Name.Length = (USHORT)(Length >= sizeof(WCHAR) ? Length - sizeof(WCHAR) : 0);
        Name.MaximumLength = sizeof(NameBuffer);
        Owner.Buffer = Device->OwnerName;
        Owner.Length = 0;
        Owner.MaximumLength = sizeof(Device->OwnerName);
        if (!NT_SUCCESS(RtlUnicodeStringToAnsiString(&Owner, &Name, FALSE)))
            return;
        Device->OwnerNameLength = Owner.Length;
    }

    RtlZeroMemory(&Interface, sizeof(Interface));
    Interface.Size = sizeof(Interface);
    Interface.Context = Device;
    Interface.OwnerName = Device->OwnerName;
    Interface.OwnerNameLength = Device->OwnerNameLength;
    Interface.EnableInterrupt = GpioCxHalEnableInterrupt;
    Interface.DisableInterrupt = GpioCxHalDisableInterrupt;
    if (Device->BankCount != 0 && Device->Banks[0].Interrupt != NULL)
    {
        WDF_INTERRUPT_INFO_INIT(&Info);
        WdfInterruptGetInfo(Device->Banks[0].Interrupt, &Info);
        Interface.Irql = Info.Irql;
        Interface.PrimaryGsiv = Device->Banks[0].Gsiv;
    }
    if (NT_SUCCESS(HalSetSystemInformation(HalRegisterSecondaryInterruptInterface, sizeof(Interface), &Interface)))
        Device->HalRegistered = TRUE;
}

static
VOID
GpioCxUnregisterSecondaryController(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->PendingLock, &OldIrql);
    Device->PendingCount = 0;
    KeReleaseSpinLock(&Device->PendingLock, OldIrql);
}

static
VOID
NTAPI
GpioCxEvtInterruptWorkItem(
    _In_ WDFINTERRUPT Interrupt,
    _In_ WDFOBJECT AssociatedObject)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetInterruptContext(Interrupt)->Bank->Device;
    USHORT Index;

    UNREFERENCED_PARAMETER(AssociatedObject);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    for (Index = 0; Index < Device->BankCount; Index++)
    {
        PGPIOCLX_BANK Bank = &Device->Banks[Index];
        ULONG64 Pending;

        if (Bank->Interrupt != Interrupt)
            continue;
        WdfInterruptAcquireLock(Interrupt);
        Pending = Bank->PendingMask;
        while (Pending & Bank->PendingMask)
        {
            PIN_NUMBER Pin = (PIN_NUMBER)GpioCxLowestPin(Pending & Bank->PendingMask);
            ULONG64 Bit = 1ULL << Pin;
            BOOLEAN Edge;
            USHORT Line;
            NTSTATUS Status;

            ASSERT(Bank->EventMask & Bit);
            ASSERT(Bank->Events[Pin] != NULL);
            ASSERT(!(Bank->RunningMask & Bit));
            Pending &= ~Bit;
            Bank->PendingMask &= ~Bit;
            Bank->RunningMask |= Bit;
            Line = Bank->Events[Pin]->Pin;
            Edge = (Bank->Events[Pin]->InterruptFlags & GPIOCLX_ACPI_INT_EDGE) != 0;
            WdfInterruptReleaseLock(Interrupt);
            Status = Device->RegionInterface.DispatchEvent(Device->RegionInterface.Context, Line, Edge);
            WdfInterruptAcquireLock(Interrupt);
            ASSERT(Bank->RunningMask & Bit);
            Bank->RunningMask &= ~Bit;
            if (Bank->EventMask & Bit)
            {
                GPIO_ENABLE_INTERRUPT_PARAMETERS Unmask;

                ASSERT(Bank->Events[Pin] != NULL);
                ASSERT(Bank->Events[Pin]->Pin == Line);
                if (NT_SUCCESS(Status))
                {
                    GpioCxEventParameters(Bank, Pin, Bank->Events[Pin], &Unmask);
                    Status = Device->Packet->CLIENT_UnmaskInterrupt(Device->Controller->Context, &Unmask);
                }
                if (!NT_SUCCESS(Status))
                    Bank->EnabledMask &= ~Bit;
            }
        }
        WdfInterruptReleaseLock(Interrupt);
    }
}

static
VOID
GpioCxEnableEvents(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device)
{
    PGPIO_CLIENT_REGISTRATION_PACKET Packet = Device->Packet;
    USHORT PinsPerBank = Device->Info.NumberOfPinsPerBank;
    PACPI_GPIO_EVENT Events, Event;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Started);
    if (!Device->RegionConnected || !Device->RegionInterface.QueryEvents || !Device->RegionInterface.DispatchEvent ||
        !Packet->CLIENT_EnableInterrupt || !Packet->CLIENT_DisableInterrupt || !Packet->CLIENT_QueryActiveInterrupts ||
        !Packet->CLIENT_MaskInterrupts || !Packet->CLIENT_UnmaskInterrupt ||
        (!Device->Info.Flags.ActiveInterruptsAutoClearOnRead && !Packet->CLIENT_ClearActiveInterrupts) ||
        !PinsPerBank || PinsPerBank > 64)
        return;

    Status = Device->RegionInterface.QueryEvents(Device->RegionInterface.Context, Device->Info.TotalPins, &Events);
    if (!NT_SUCCESS(Status))
        return;
    while ((Event = Events) != NULL)
    {
        GPIO_ENABLE_INTERRUPT_PARAMETERS Params;
        BANK_ID Id = Event->Pin / PinsPerBank;
        PIN_NUMBER Pin = Event->Pin % PinsPerBank;
        ULONG64 Bit = 1ULL << Pin;
        PGPIOCLX_BANK Bank;

        Events = Event->Next;
        Event->Next = NULL;
        if (Event->Pin < Device->Info.TotalPins && Id < Device->BankCount && Device->Banks[Id].Interrupt)
        {
            Bank = &Device->Banks[Id];
            GpioCxEventParameters(Bank, Pin, Event, &Params);
            WdfInterruptAcquireLock(Bank->Interrupt);
            if (!((Bank->EnabledMask | Bank->EventMask | Bank->RunningMask) & Bit))
            {
                ASSERT(!Bank->Events[Pin]);
                Bank->Events[Pin] = Event;
                Bank->EventMask |= Bit;
                Bank->EnabledMask |= Bit;
                WdfInterruptReleaseLock(Bank->Interrupt);
                Status = Packet->CLIENT_EnableInterrupt(Device->Controller->Context, &Params);
                if (NT_SUCCESS(Status))
                    continue;

                WdfInterruptAcquireLock(Bank->Interrupt);
                ASSERT(Bank->Events[Pin] == Event);
                Bank->Events[Pin] = NULL;
                Bank->EventMask &= ~Bit;
                Bank->EnabledMask &= ~Bit;
                Bank->PendingMask &= ~Bit;
            }
            WdfInterruptReleaseLock(Bank->Interrupt);
        }
        ExFreePoolWithTag(Event, ACPI_GPIO_EVENT_TAG);
    }
}

static
VOID
GpioCxDisableEvents(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device)
{
    USHORT Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    for (Index = 0; Index < Device->BankCount; Index++)
    {
        PGPIOCLX_BANK Bank = &Device->Banks[Index];

        if (!Bank->Interrupt)
            continue;
        WdfInterruptAcquireLock(Bank->Interrupt);
        while (Bank->EventMask)
        {
            GPIO_DISABLE_INTERRUPT_PARAMETERS Params;
            PIN_NUMBER Pin = (PIN_NUMBER)GpioCxLowestPin(Bank->EventMask);
            ULONG64 Bit = 1ULL << Pin;
            PACPI_GPIO_EVENT Event = Bank->Events[Pin];

            ASSERT(Event != NULL);
            Bank->Events[Pin] = NULL;
            Bank->EventMask &= ~Bit;
            Bank->EnabledMask &= ~Bit;
            Bank->PendingMask &= ~Bit;
            WdfInterruptReleaseLock(Bank->Interrupt);
            RtlZeroMemory(&Params, sizeof(Params));
            Params.BankId = Bank->BankId;
            Params.PinNumber = Pin;
            Device->Packet->CLIENT_DisableInterrupt(Device->Controller->Context, &Params);
            ExFreePoolWithTag(Event, ACPI_GPIO_EVENT_TAG);
            WdfInterruptAcquireLock(Bank->Interrupt);
        }
        ASSERT(!Bank->PendingMask);
        WdfInterruptReleaseLock(Bank->Interrupt);
    }
}

static
VOID
GpioCxFreeBanks(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device)
{
    if (Device->Banks != NULL)
    {
        USHORT Index;
        for (Index = 0; Index < Device->BankCount; ++Index)
        {
            ASSERT(!Device->Banks[Index].EventMask);
            ASSERT(!Device->Banks[Index].PendingMask);
            ASSERT(!Device->Banks[Index].RunningMask);
        }
        ExFreePoolWithTag(Device->Banks, WDFCX_TAG);
        Device->Banks = NULL;
    }
    Device->BankCount = 0;
}

static
VOID
GpioCxQueryInterruptBinding(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated,
    _Out_writes_(Device->BankCount) PULONG Mapping)
{
    CLIENT_CONTROLLER_QUERY_SET_INFORMATION_INPUT Input;
    PCLIENT_CONTROLLER_QUERY_SET_INFORMATION_OUTPUT Output;
    ULONG Count = min(WdfCmResourceListGetCount(ResourcesTranslated), WdfCmResourceListGetCount(ResourcesRaw));
    ULONG InterruptIndex = 0;
    ULONG OutputSize;
    ULONG Index;

    for (Index = 0; Index < Device->BankCount; Index++)
        Mapping[Index] = MAXULONG;
    for (Index = 0; Index < Count && InterruptIndex < Device->BankCount; Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Translated = WdfCmResourceListGetDescriptor(ResourcesTranslated, Index);

        if (Translated != NULL && Translated->Type == CmResourceTypeInterrupt)
            Mapping[InterruptIndex++] = Index;
    }

    if (Device->Packet->CLIENT_QuerySetControllerInformation == NULL || Device->BankCount < 2)
        return;
    OutputSize = FIELD_OFFSET(CLIENT_CONTROLLER_QUERY_SET_INFORMATION_OUTPUT, BankInterruptBinding.ResourceMapping) + Device->BankCount * sizeof(ULONG);
    OutputSize = max(OutputSize, sizeof(*Output));
    Output = ExAllocatePoolWithTag(NonPagedPool, OutputSize, WDFCX_TAG);
    if (Output == NULL)
        return;
    RtlZeroMemory(Output, OutputSize);
    Output->Version = GPIO_BANK_INTERRUPT_BINDING_INFORMATION_OUTPUT_VERSION;
    Output->Size = (USHORT)OutputSize;
    RtlZeroMemory(&Input, sizeof(Input));
    Input.RequestType = QueryBankInterruptBindingInformation;
    Input.Size = sizeof(Input);
    Input.BankInterruptBinding.ResourcesTranslated = ResourcesTranslated;
    Input.BankInterruptBinding.ResourcesRaw = ResourcesRaw;
    Input.BankInterruptBinding.TotalBanks = Device->BankCount;
    if (NT_SUCCESS(Device->Packet->CLIENT_QuerySetControllerInformation(Device->Controller->Context, &Input, Output)))
    {
        for (Index = 0; Index < Device->BankCount; Index++)
        {
            ULONG ResourceIndex = Output->BankInterruptBinding.ResourceMapping[Index];
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Translated = ResourceIndex < Count ? WdfCmResourceListGetDescriptor(ResourcesTranslated, ResourceIndex) : NULL;

            Mapping[Index] = (Translated != NULL && Translated->Type == CmResourceTypeInterrupt) ? ResourceIndex : MAXULONG;
        }
    }
    ExFreePoolWithTag(Output, WDFCX_TAG);
}

static
NTSTATUS
GpioCxCreateBanks(
    _In_ WDFDEVICE DeviceHandle,
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    USHORT PinsPerBank = Device->Info.NumberOfPinsPerBank;
    USHORT BankCount;
    PULONG Mapping;
    ULONG Index;
    ULONG Shared;
    NTSTATUS Status = STATUS_SUCCESS;

    if (PinsPerBank == 0 || PinsPerBank > 64)
        return STATUS_INVALID_PARAMETER;

    BankCount = (Device->Info.TotalPins + PinsPerBank - 1) / PinsPerBank;
    if (BankCount == 0)
        BankCount = 1;

    Device->Banks = ExAllocatePoolWithTag(NonPagedPool, BankCount * sizeof(GPIOCLX_BANK), WDFCX_TAG);
    if (Device->Banks == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Device->Banks, BankCount * sizeof(GPIOCLX_BANK));
    Device->BankCount = BankCount;
    for (Index = 0; Index < BankCount; Index++)
    {
        Device->Banks[Index].Device = Device;
        Device->Banks[Index].BankId = (BANK_ID)Index;
        KeInitializeSpinLock(&Device->Banks[Index].Lock);
    }

    Mapping = ExAllocatePoolWithTag(NonPagedPool, BankCount * sizeof(ULONG), WDFCX_TAG);
    if (Mapping == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    GpioCxQueryInterruptBinding(Device, ResourcesRaw, ResourcesTranslated, Mapping);

    for (Index = 0; Index < BankCount; Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Translated;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Raw;
        WDF_INTERRUPT_CONFIG InterruptConfig;
        WDF_OBJECT_ATTRIBUTES Attributes;
        PGPIOCLX_BANK Bank = &Device->Banks[Index];
        WDFINTERRUPT Interrupt;

        if (Mapping[Index] == MAXULONG)
            continue;
        for (Shared = 0; Shared < Index; Shared++)
        {
            if (Mapping[Shared] == Mapping[Index])
                break;
        }
        if (Shared < Index)
        {
            Bank->Gsiv = Device->Banks[Shared].Gsiv;
            Bank->Interrupt = Device->Banks[Shared].Interrupt;
            continue;
        }

        Translated = WdfCmResourceListGetDescriptor(ResourcesTranslated, Mapping[Index]);
        Raw = WdfCmResourceListGetDescriptor(ResourcesRaw, Mapping[Index]);
        if (Translated == NULL || Raw == NULL)
            continue;
        Bank->Gsiv = Raw->u.Interrupt.Vector;

        WDF_INTERRUPT_CONFIG_INIT(&InterruptConfig, GpioCxEvtInterruptIsr, NULL);
        InterruptConfig.EvtInterruptWorkItem = GpioCxEvtInterruptWorkItem;
        InterruptConfig.PassiveHandling = !Device->Info.Flags.MemoryMappedController;
        InterruptConfig.InterruptRaw = Raw;
        InterruptConfig.InterruptTranslated = Translated;
        InterruptConfig.AutomaticSerialization = FALSE;

        WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, GPIOCLX_INTERRUPT_CONTEXT);
        Status = WdfInterruptCreate(DeviceHandle, &InterruptConfig, &Attributes, &Interrupt);
        if (!NT_SUCCESS(Status))
            break;

        GpioCxGetInterruptContext(Interrupt)->Bank = Bank;
        Bank->Interrupt = Interrupt;
    }

    ExFreePoolWithTag(Mapping, WDFCX_TAG);
    return Status;
}

static
NTSTATUS
NTAPI
GpioCxEvtPrePrepareHardware(
    _In_ WDFDEVICE DeviceHandle,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(DeviceHandle);
    PGPIO_CLIENT_REGISTRATION_PACKET Packet;
    SIZE_T ControllerSize;
    NTSTATUS Status;

    if (Device == NULL || !Device->Initialized)
        return STATUS_INVALID_DEVICE_STATE;
    Packet = Device->Packet;

    if (Device->Controller == NULL)
    {
        ControllerSize = FIELD_OFFSET(GPIOCLX_CONTROLLER, Context) + max(Packet->ControllerContextSize, 1);
        Device->Controller = ExAllocatePoolWithTag(NonPagedPool, ControllerSize, WDFCX_TAG);
        if (Device->Controller == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Device->Controller, ControllerSize);
        Device->Controller->Device = Device;
    }

    Status = Packet->CLIENT_PrepareController(DeviceHandle,
                                              Device->Controller->Context,
                                              ResourcesRaw,
                                              ResourcesTranslated);
    if (!NT_SUCCESS(Status))
        return Status;
    Device->Prepared = TRUE;

    RtlZeroMemory(&Device->Info, sizeof(Device->Info));
    Device->Info.Version = GPIO_CONTROLLER_BASIC_INFORMATION_VERSION;
    Device->Info.Size = sizeof(Device->Info);
    Status = Packet->CLIENT_QueryControllerBasicInformation(Device->Controller->Context, &Device->Info);
    if (!NT_SUCCESS(Status))
        return Status;

    return GpioCxCreateBanks(DeviceHandle, Device, ResourcesRaw, ResourcesTranslated);
}

static
NTSTATUS
NTAPI
GpioCxEvtPostReleaseHardware(
    _In_ WDFDEVICE DeviceHandle,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(DeviceHandle);
    USHORT Index;

    UNREFERENCED_PARAMETER(ResourcesTranslated);

    if (Device == NULL)
        return STATUS_SUCCESS;

    if (Device->Prepared)
    {
        Device->Prepared = FALSE;
        Device->Packet->CLIENT_ReleaseController(DeviceHandle, Device->Controller->Context);
    }

    for (Index = 0; Index < Device->BankCount; Index++)
        Device->Banks[Index].Interrupt = NULL;
    GpioCxFreeBanks(Device);
    if (Device->WorkItem != NULL)
    {
        IoFreeWorkItem(Device->WorkItem);
        Device->WorkItem = NULL;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GpioCxEvtPreD0Entry(
    _In_ WDFDEVICE DeviceHandle,
    _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(DeviceHandle);
    NTSTATUS Status;

    if (Device == NULL || !Device->Prepared)
        return STATUS_INVALID_DEVICE_STATE;

    Status = Device->Packet->CLIENT_StartController(Device->Controller->Context,
                                                    Device->StartedOnce,
                                                    PreviousState);
    if (!NT_SUCCESS(Status))
        return Status;

    Device->Started = TRUE;
    Device->StartedOnce = TRUE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GpioCxEvtPreD0EntryPostHardwareEnabled(
    _In_ WDFDEVICE DeviceHandle,
    _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(DeviceHandle);
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(PreviousState);

    if (Device == NULL || !Device->Started)
        return STATUS_SUCCESS;

    GpioCxConnectRegion(Device);
    GpioCxEnableEvents(Device);
    if (!Device->WorkItem)
        Device->WorkItem = IoAllocateWorkItem(WdfDeviceWdmGetDeviceObject(DeviceHandle));
    if (!Device->WorkItem)
        return STATUS_SUCCESS;

    KeAcquireSpinLock(&Device->PendingLock, &OldIrql);
    Device->LinesReady = TRUE;
    KeReleaseSpinLock(&Device->PendingLock, OldIrql);
    GpioCxRegisterSecondaryController(DeviceHandle, Device);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GpioCxEvtPreD0ExitPreHardwareDisabled(
    _In_ WDFDEVICE DeviceHandle,
    _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(DeviceHandle);
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(TargetState);

    if (Device == NULL)
        return STATUS_SUCCESS;

    KeAcquireSpinLock(&Device->PendingLock, &OldIrql);
    Device->LinesReady = FALSE;
    Device->PendingCount = 0;
    KeReleaseSpinLock(&Device->PendingLock, OldIrql);
    KeWaitForSingleObject(&Device->WorkIdle, Executive, KernelMode, FALSE, NULL);
    GpioCxDisableEvents(Device);
    GpioCxDisconnectRegion(Device);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GpioCxEvtPostD0Exit(
    _In_ WDFDEVICE DeviceHandle,
    _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(DeviceHandle);

    if (Device == NULL || !Device->Started)
        return STATUS_SUCCESS;

    GpioCxUnregisterSecondaryController(Device);
    Device->Started = FALSE;
    return Device->Packet->CLIENT_StopController(Device->Controller->Context,
                                                 TargetState != WdfPowerDeviceD3Final,
                                                 TargetState);
}

static
VOID
NTAPI
GpioCxEvtDeviceCleanup(
    _In_ WDFOBJECT Object)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(Object);

    if (Device == NULL)
        return;

    GpioCxFreeBanks(Device);
    ASSERT(!Device->RegionConnected);
    if (Device->RegionInterface.InterfaceDereference != NULL)
    {
        Device->RegionInterface.InterfaceDereference(Device->RegionInterface.Context);
        RtlZeroMemory(&Device->RegionInterface, sizeof(Device->RegionInterface));
    }
    if (Device->Controller != NULL)
    {
        ExFreePoolWithTag(Device->Controller, WDFCX_TAG);
        Device->Controller = NULL;
    }
}

static
NTSTATUS
GpioCxParseDescriptor(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties,
    _In_ UCHAR ExpectedType,
    _Inout_ PGPIOCLX_FILE_CONTEXT File)
{
    PGPIOCLX_ACPI_GPIO_DESCRIPTOR Descriptor;
    PUCHAR Base;
    ULONG DescriptorLength;
    ULONG PinTableEnd;
    ULONG PinCount;
    ULONG Index;
    USHORT PinsPerBank = Device->Info.NumberOfPinsPerBank;
    USHORT IoRestriction;

    if (Properties->PropertiesLength < sizeof(GPIOCLX_ACPI_GPIO_DESCRIPTOR))
        return STATUS_INVALID_PARAMETER;

    Base = Properties->ConnectionProperties;
    Descriptor = (PGPIOCLX_ACPI_GPIO_DESCRIPTOR)Base;
    if (Descriptor->Tag != GPIOCLX_ACPI_GPIO_TAG)
        return STATUS_INVALID_PARAMETER;

    DescriptorLength = 3 + Descriptor->Length;
    if (DescriptorLength > Properties->PropertiesLength)
        return STATUS_INVALID_PARAMETER;

    if (Descriptor->ConnectionType != ExpectedType)
        return STATUS_NOT_SUPPORTED;

    PinTableEnd = Descriptor->ResourceSourceNameOffset;
    if (PinTableEnd == 0 || PinTableEnd > DescriptorLength)
        PinTableEnd = Descriptor->VendorDataOffset != 0 ? Descriptor->VendorDataOffset : DescriptorLength;
    if (Descriptor->PinTableOffset < sizeof(GPIOCLX_ACPI_GPIO_DESCRIPTOR) ||
        Descriptor->PinTableOffset > PinTableEnd ||
        PinTableEnd > DescriptorLength)
    {
        return STATUS_INVALID_PARAMETER;
    }

    PinCount = (PinTableEnd - Descriptor->PinTableOffset) / sizeof(USHORT);
    if (PinCount == 0 || PinCount > GPIOCLX_MAX_CONNECTION_PINS || PinsPerBank == 0)
        return STATUS_INVALID_PARAMETER;

    for (Index = 0; Index < PinCount; Index++)
    {
        USHORT Pin;
        BANK_ID BankId;

        RtlCopyMemory(&Pin, Base + Descriptor->PinTableOffset + Index * sizeof(USHORT), sizeof(USHORT));
        if (Pin >= Device->Info.TotalPins)
            return STATUS_INVALID_PARAMETER;

        BankId = Pin / PinsPerBank;
        if (Index == 0)
            File->BankId = BankId;
        else if (File->BankId != BankId)
            return STATUS_NOT_SUPPORTED;

        File->Pins[Index] = Pin % PinsPerBank;
    }

    File->PinCount = (USHORT)PinCount;
    IoRestriction = Descriptor->InterruptIoFlags & GPIOCLX_ACPI_IO_RESTRICTION_MASK;
    File->IoRestriction = (UCHAR)IoRestriction;
    File->Mode = IoRestriction == GPIOCLX_ACPI_IO_RESTRICTION_OUTPUT ? ConnectModeOutput : ConnectModeInput;
    File->PullConfiguration = Descriptor->PinConfiguration;
    File->DebounceTimeout = Descriptor->DebounceTimeout;
    File->DriveStrength = Descriptor->DriveStrength;
    return STATUS_SUCCESS;
}

static
NTSTATUS
GpioCxConnectPins(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ PGPIOCLX_FILE_CONTEXT File,
    _In_ GPIO_CONNECT_IO_PINS_MODE Mode)
{
    GPIO_CONNECT_IO_PINS_PARAMETERS Parameters;
    NTSTATUS Status;

    if (Device->Packet->CLIENT_ConnectIoPins == NULL)
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.BankId = File->BankId;
    Parameters.PinNumberTable = File->Pins;
    Parameters.PinCount = File->PinCount;
    Parameters.ConnectMode = Mode;
    Parameters.PullConfiguration = File->PullConfiguration;
    Parameters.DebounceTimeout = File->DebounceTimeout;
    Parameters.DriveStrength = File->DriveStrength;

    Status = Device->Packet->CLIENT_ConnectIoPins(Device->Controller->Context, &Parameters);
    if (NT_SUCCESS(Status))
    {
        File->Mode = Mode;
        File->Connected = TRUE;
    }
    return Status;
}

static
VOID
GpioCxDisconnectPins(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ PGPIOCLX_FILE_CONTEXT File,
    _In_ BOOLEAN PreserveConfiguration)
{
    GPIO_DISCONNECT_IO_PINS_PARAMETERS Parameters;

    if (!File->Connected)
        return;
    File->Connected = FALSE;

    if (Device->Packet->CLIENT_DisconnectIoPins == NULL || !Device->Prepared)
        return;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.BankId = File->BankId;
    Parameters.PinNumberTable = File->Pins;
    Parameters.PinCount = File->PinCount;
    Parameters.DisconnectMode = File->Mode;
    Parameters.DisconnectFlags.PreserveConfiguration = PreserveConfiguration;
    Device->Packet->CLIENT_DisconnectIoPins(Device->Controller->Context, &Parameters);
}

static
BOOLEAN
NTAPI
GpioCxEvtCxDeviceFileCreate(
    _In_ WDFDEVICE DeviceHandle,
    _In_ WDFREQUEST Request,
    _In_opt_ WDFFILEOBJECT FileObject)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(DeviceHandle);
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties;
    PGPIOCLX_FILE_CONTEXT File;
    NTSTATUS Status;

    if (FileObject == NULL || Device == NULL || !Device->Initialized)
    {
        WdfRequestComplete(Request, STATUS_INVALID_DEVICE_REQUEST);
        return TRUE;
    }

    File = GpioCxGetFileContext(FileObject);
    if (!WdfCxParseConnectionId(WdfFileObjectGetFileName(FileObject), &File->ConnectionId))
    {
        WdfRequestComplete(Request, STATUS_OBJECT_NAME_INVALID);
        return TRUE;
    }

    if (!Device->Started)
    {
        WdfRequestComplete(Request, STATUS_DEVICE_NOT_READY);
        return TRUE;
    }

    Status = WdfCxQueryConnectionProperties(File->ConnectionId, &Properties);
    if (NT_SUCCESS(Status))
    {
        Status = GpioCxParseDescriptor(Device, Properties, GPIOCLX_ACPI_GPIO_CONNECTION_IO, File);
        ExFreePoolWithTag(Properties, WDFCX_TAG);
    }

    if (NT_SUCCESS(Status))
        Status = GpioCxConnectPins(Device, File, File->Mode);

    WdfRequestComplete(Request, Status);
    return TRUE;
}

static
VOID
NTAPI
GpioCxEvtFileClose(
    _In_ WDFFILEOBJECT FileObject)
{
    WDFDEVICE DeviceHandle = WdfFileObjectGetDevice(FileObject);
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(DeviceHandle);
    PGPIOCLX_FILE_CONTEXT File = GpioCxGetFileContext(FileObject);

    if (Device == NULL || File == NULL)
        return;

    GpioCxDisconnectPins(Device, File, FALSE);
}

static
NTSTATUS
GpioCxReadPinTable(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ PGPIOCLX_FILE_CONTEXT File,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ size_t Length)
{
    GPIO_READ_PINS_PARAMETERS Parameters;
    NTSTATUS Status;

    ASSERT(!Device->Info.Flags.FormatIoRequestsAsMasks);
    ASSERT(File->PinCount != 0);
    if (Device->Packet->CLIENT_ReadGpioPins == NULL)
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(Buffer, Length);
    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.BankId = File->BankId;
    Parameters.PinNumberTable = File->Pins;
    Parameters.PinCount = File->PinCount;
    Parameters.Buffer = Buffer;
    Parameters.Flags.WriteConfiguredPins = File->Mode == ConnectModeOutput;

    if (!Device->Info.Flags.IndependentIoHwSupported)
        GpioCxAcquireBankLock(Device, File->BankId);
    Status = Device->Packet->CLIENT_ReadGpioPins(Device->Controller->Context, &Parameters);
    if (!Device->Info.Flags.IndependentIoHwSupported)
        GpioCxReleaseBankLock(Device, File->BankId);
    return Status;
}

static
NTSTATUS
GpioCxWritePinTable(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ PGPIOCLX_FILE_CONTEXT File,
    _In_reads_bytes_(Length) PUCHAR Buffer,
    _In_ size_t Length)
{
    GPIO_WRITE_PINS_PARAMETERS Parameters;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Length);
    ASSERT(!Device->Info.Flags.FormatIoRequestsAsMasks);
    ASSERT(Device->Packet->CLIENT_WriteGpioPins != NULL);
    ASSERT(File->Mode == ConnectModeOutput);

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.BankId = File->BankId;
    Parameters.PinNumberTable = File->Pins;
    Parameters.PinCount = File->PinCount;
    Parameters.Buffer = Buffer;

    if (!Device->Info.Flags.IndependentIoHwSupported)
        GpioCxAcquireBankLock(Device, File->BankId);
    Status = Device->Packet->CLIENT_WriteGpioPins(Device->Controller->Context, &Parameters);
    if (!Device->Info.Flags.IndependentIoHwSupported)
        GpioCxReleaseBankLock(Device, File->BankId);
    return Status;
}

static
NTSTATUS
GpioCxReadPins(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ PGPIOCLX_FILE_CONTEXT File,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ size_t Length)
{
    GPIO_READ_PINS_MASK_PARAMETERS Parameters;
    ULONG64 PinValues = 0;
    ULONG Index;
    NTSTATUS Status;

    ASSERT(Length >= (size_t)(File->PinCount + 7) / 8);
    if (!Device->Info.Flags.FormatIoRequestsAsMasks)
        return GpioCxReadPinTable(Device, File, Buffer, Length);
    if (Device->Packet->CLIENT_ReadGpioPinsUsingMask == NULL)
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.BankId = File->BankId;
    Parameters.PinValues = &PinValues;
    Parameters.Flags.WriteConfiguredPins = File->Mode == ConnectModeOutput;

    if (!Device->Info.Flags.IndependentIoHwSupported)
        GpioCxAcquireBankLock(Device, File->BankId);
    Status = Device->Packet->CLIENT_ReadGpioPinsUsingMask(Device->Controller->Context, &Parameters);
    if (!Device->Info.Flags.IndependentIoHwSupported)
        GpioCxReleaseBankLock(Device, File->BankId);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(Buffer, Length);
    for (Index = 0; Index < File->PinCount; Index++)
    {
        if ((PinValues >> File->Pins[Index]) & 1)
            Buffer[Index / 8] |= (UCHAR)(1 << (Index % 8));
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
GpioCxWritePins(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_ PGPIOCLX_FILE_CONTEXT File,
    _In_reads_bytes_(Length) PUCHAR Buffer,
    _In_ size_t Length)
{
    GPIO_WRITE_PINS_MASK_PARAMETERS Parameters;
    ULONG Index;
    NTSTATUS Status;

    ASSERT(Length >= (size_t)(File->PinCount + 7) / 8);
    if (Device->Info.Flags.FormatIoRequestsAsMasks ?
        Device->Packet->CLIENT_WriteGpioPinsUsingMask == NULL :
        Device->Packet->CLIENT_WriteGpioPins == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }

    if (File->Mode != ConnectModeOutput)
    {
        if (File->IoRestriction == GPIOCLX_ACPI_IO_RESTRICTION_INPUT)
            return STATUS_INVALID_DEVICE_REQUEST;

        GpioCxDisconnectPins(Device, File, TRUE);
        Status = GpioCxConnectPins(Device, File, ConnectModeOutput);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (!Device->Info.Flags.FormatIoRequestsAsMasks)
        return GpioCxWritePinTable(Device, File, Buffer, Length);

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.BankId = File->BankId;
    for (Index = 0; Index < File->PinCount; Index++)
    {
        if ((Buffer[Index / 8] >> (Index % 8)) & 1)
            Parameters.SetMask |= 1ULL << File->Pins[Index];
        else
            Parameters.ClearMask |= 1ULL << File->Pins[Index];
    }

    if (!Device->Info.Flags.IndependentIoHwSupported)
        GpioCxAcquireBankLock(Device, File->BankId);
    Status = Device->Packet->CLIENT_WriteGpioPinsUsingMask(Device->Controller->Context, &Parameters);
    if (!Device->Info.Flags.IndependentIoHwSupported)
        GpioCxReleaseBankLock(Device, File->BankId);

    return Status;
}

static
NTSTATUS
GpioCxFindRegionConnection(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device,
    _In_reads_bytes_(Length) const UCHAR *Descriptor,
    _In_ ULONG Length,
    _In_ BOOLEAN Write,
    _Out_ PGPIOCLX_REGION_CONNECTION *Connection)
{
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties;
    PGPIOCLX_REGION_CONNECTION Entry;
    PLIST_ENTRY Link;
    NTSTATUS Status;

    ASSERT(Device->RegionLock.OwnerThread == KeGetCurrentThread());
    *Connection = NULL;

    for (Link = Device->RegionConnections.Flink; Link != &Device->RegionConnections; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, GPIOCLX_REGION_CONNECTION, Link);
        if (Entry->Length == Length && RtlEqualMemory(Entry->Descriptor, Descriptor, Length))
        {
            ASSERT(Entry->File.Connected);
            *Connection = Entry;
            return STATUS_SUCCESS;
        }
    }

    if (Length == 0 || Length > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;

    Properties = ExAllocatePoolZero(PagedPool,
                                    FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties) + Length,
                                    WDFCX_TAG);
    if (Properties == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Properties->PropertiesLength = Length;
    RtlCopyMemory(Properties->ConnectionProperties, Descriptor, Length);

    Entry = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(GPIOCLX_REGION_CONNECTION, Descriptor) + Length, WDFCX_TAG);
    if (Entry == NULL)
    {
        ExFreePoolWithTag(Properties, WDFCX_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = GpioCxParseDescriptor(Device, Properties, GPIOCLX_ACPI_GPIO_CONNECTION_IO, &Entry->File);
    ExFreePoolWithTag(Properties, WDFCX_TAG);
    if (NT_SUCCESS(Status) && Write && Entry->File.IoRestriction == GPIOCLX_ACPI_IO_RESTRICTION_INPUT)
        Status = STATUS_INVALID_DEVICE_REQUEST;

    /* The first access fixes the direction (Microsoft GPIO bring-up, GeneralPurposeIO OpRegions) */
    if (NT_SUCCESS(Status))
        Status = GpioCxConnectPins(Device, &Entry->File, Write ? ConnectModeOutput : Entry->File.Mode);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Entry, WDFCX_TAG);
        return Status;
    }

    ASSERT(Entry->File.Connected);
    Entry->Length = Length;
    RtlCopyMemory(Entry->Descriptor, Descriptor, Length);
    InsertTailList(&Device->RegionConnections, &Entry->Link);
    *Connection = Entry;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GpioCxRegionAccess(
    _In_ PVOID Context,
    _In_ BOOLEAN Write,
    _In_reads_bytes_(ConnectionLength) const UCHAR *Connection,
    _In_ ULONG ConnectionLength,
    _In_ ULONG PinIndex,
    _In_ ULONG PinCount,
    _Inout_ PULONG64 Value)
{
    PGPIOCLX_DEVICE_CONTEXT Device = Context;
    PGPIOCLX_REGION_CONNECTION Entry;
    GPIOCLX_FILE_CONTEXT Pins;
    UCHAR Buffer[sizeof(ULONG64)];
    ULONG Index;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device != NULL);
    ASSERT(Connection != NULL);
    ASSERT(Value != NULL);
    ASSERT(Device->Started);

    if (PinCount == 0 || PinCount > sizeof(ULONG64) * 8)
        return STATUS_INVALID_PARAMETER;

    KeWaitForSingleObject(&Device->RegionLock, Executive, KernelMode, FALSE, NULL);
    Status = GpioCxFindRegionConnection(Device, Connection, ConnectionLength, Write, &Entry);
    if (NT_SUCCESS(Status) && (PinIndex >= Entry->File.PinCount || PinCount > Entry->File.PinCount - PinIndex))
        Status = STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(Status) && Write && Entry->File.Mode != ConnectModeOutput)
        Status = STATUS_INVALID_DEVICE_REQUEST;

    if (NT_SUCCESS(Status))
    {
        Pins = Entry->File;
        Pins.PinCount = (USHORT)PinCount;
        RtlMoveMemory(Pins.Pins, &Entry->File.Pins[PinIndex], PinCount * sizeof(Pins.Pins[0]));

        if (Write)
        {
            for (Index = 0; Index < sizeof(Buffer); Index++)
                Buffer[Index] = (UCHAR)(*Value >> (Index * 8));
            Status = GpioCxWritePins(Device, &Pins, Buffer, sizeof(Buffer));
            ASSERT(Pins.Mode == ConnectModeOutput);
        }
        else
        {
            Status = GpioCxReadPins(Device, &Pins, Buffer, sizeof(Buffer));
            if (NT_SUCCESS(Status))
            {
                *Value = 0;
                for (Index = 0; Index < sizeof(Buffer); Index++)
                    *Value |= (ULONG64)Buffer[Index] << (Index * 8);
            }
        }
    }
    KeReleaseMutex(&Device->RegionLock, FALSE);

    return Status;
}

static
VOID
GpioCxConnectRegion(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Started);

    if (Device->RegionInterface.Connect == NULL || Device->RegionConnected)
        return;

    /* The ACPI driver runs the controller's _REG here, which may already access the region */
    Device->RegionConnected = TRUE;
    Status = Device->RegionInterface.Connect(Device->RegionInterface.Context, GpioCxRegionAccess, Device);
    if (!NT_SUCCESS(Status))
    {
        Device->RegionConnected = FALSE;
        DPRINT1("GPIOCLX: GeneralPurposeIo region not connected: 0x%lx\n", Status);
    }
}

static
VOID
GpioCxDisconnectRegion(
    _In_ PGPIOCLX_DEVICE_CONTEXT Device)
{
    PGPIOCLX_REGION_CONNECTION Entry;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!Device->RegionConnected)
        return;

    /* Returns once no access is left in the handler */
    Device->RegionInterface.Disconnect(Device->RegionInterface.Context);
    Device->RegionConnected = FALSE;

    KeWaitForSingleObject(&Device->RegionLock, Executive, KernelMode, FALSE, NULL);
    while (!IsListEmpty(&Device->RegionConnections))
    {
        Entry = CONTAINING_RECORD(RemoveHeadList(&Device->RegionConnections), GPIOCLX_REGION_CONNECTION, Link);
        GpioCxDisconnectPins(Device, &Entry->File, TRUE);
        ExFreePoolWithTag(Entry, WDFCX_TAG);
    }
    KeReleaseMutex(&Device->RegionLock, FALSE);
}

static
VOID
NTAPI
GpioCxEvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode)
{
    WDFDEVICE DeviceHandle = WdfIoQueueGetDevice(Queue);
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxGetDeviceContext(DeviceHandle);
    WDFFILEOBJECT FileObject = WdfRequestGetFileObject(Request);
    PGPIOCLX_FILE_CONTEXT File;
    PVOID Buffer;
    size_t Required;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    if (FileObject == NULL || Device == NULL || !Device->Started)
    {
        WdfRequestComplete(Request, STATUS_INVALID_DEVICE_STATE);
        return;
    }

    File = GpioCxGetFileContext(FileObject);
    if (!File->Connected)
    {
        WdfRequestComplete(Request, STATUS_INVALID_DEVICE_STATE);
        return;
    }

    Required = (File->PinCount + 7) / 8;
    switch (IoControlCode)
    {
        case IOCTL_GPIO_READ_PINS:
            Status = WdfRequestRetrieveOutputBuffer(Request, Required, &Buffer, NULL);
            if (NT_SUCCESS(Status))
                Status = GpioCxReadPins(Device, File, Buffer, Required);
            if (NT_SUCCESS(Status))
            {
                WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, Required);
                return;
            }
            break;

        case IOCTL_GPIO_WRITE_PINS:
            Status = WdfRequestRetrieveInputBuffer(Request, Required, &Buffer, NULL);
            if (NT_SUCCESS(Status))
                Status = GpioCxWritePins(Device, File, Buffer, Required);
            break;

        default:
            Status = STATUS_NOT_SUPPORTED;
            break;
    }

    WdfRequestComplete(Request, Status);
}

static
NTSTATUS
NTAPI
GpioCxDdiRegisterClient(
    _In_ WDFDRIVER Driver,
    _In_ PGPIO_CLIENT_REGISTRATION_PACKET Packet,
    _In_ PUNICODE_STRING RegistryPath)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    PGPIOCLX_DRIVER_CONTEXT Context;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(RegistryPath);

    if (Driver == NULL || Packet == NULL ||
        Packet->Version < GPIO_CLIENT_VERSION ||
        Packet->Version > GPIOCLX_CLIENT_VERSION_MAX ||
        Packet->Size < sizeof(GPIO_CLIENT_REGISTRATION_PACKET) ||
        Packet->CLIENT_PrepareController == NULL ||
        Packet->CLIENT_ReleaseController == NULL ||
        Packet->CLIENT_StartController == NULL ||
        Packet->CLIENT_StopController == NULL ||
        Packet->CLIENT_QueryControllerBasicInformation == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, GPIOCLX_DRIVER_CONTEXT);
    Status = WdfObjectAllocateContext(Driver, &Attributes, (PVOID *)&Context);
    if (Status == STATUS_OBJECT_NAME_EXISTS)
    {
        Context = GpioCxGetDriverContext(Driver);
        Status = STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    if (Context->Registered)
        return STATUS_INVALID_DEVICE_STATE;

    RtlCopyMemory(&Context->Packet, Packet, sizeof(GPIO_CLIENT_REGISTRATION_PACKET));
    Context->Registered = TRUE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GpioCxDdiUnregisterClient(
    _In_ WDFDRIVER Driver)
{
    PGPIOCLX_DRIVER_CONTEXT Context;

    if (Driver == NULL)
        return STATUS_INVALID_PARAMETER;

    Context = GpioCxGetDriverContext(Driver);
    if (Context == NULL || !Context->Registered)
        return STATUS_INVALID_DEVICE_STATE;

    Context->Registered = FALSE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GpioCxDdiProcessAddDevicePreDeviceCreate(
    _In_ WDFDRIVER Driver,
    _In_ PWDFDEVICE_INIT DeviceInit,
    _Out_ PWDF_OBJECT_ATTRIBUTES FdoAttributes)
{
    PGPIOCLX_DRIVER_CONTEXT Context;
    PWDFCXDEVICE_INIT CxInit;
    WDFCX_PNPPOWER_EVENT_CALLBACKS PnpCallbacks;
    WDFCX_FILEOBJECT_CONFIG FileConfig;
    WDF_OBJECT_ATTRIBUTES Attributes;

    if (Driver == NULL || DeviceInit == NULL || FdoAttributes == NULL)
        return STATUS_INVALID_PARAMETER;

    Context = GpioCxGetDriverContext(Driver);
    if (Context == NULL || !Context->Registered)
        return STATUS_INVALID_DEVICE_STATE;

    CxInit = WdfCxDeviceInitAllocate(WdfDriverGlobals, DeviceInit);
    if (CxInit == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(&PnpCallbacks, sizeof(PnpCallbacks));
    PnpCallbacks.Size = sizeof(PnpCallbacks);
    PnpCallbacks.EvtCxDevicePrePrepareHardware = GpioCxEvtPrePrepareHardware;
    PnpCallbacks.EvtCxDevicePostReleaseHardware = GpioCxEvtPostReleaseHardware;
    PnpCallbacks.EvtCxDevicePreD0Entry = GpioCxEvtPreD0Entry;
    PnpCallbacks.EvtCxDevicePreD0EntryPostHardwareEnabled = GpioCxEvtPreD0EntryPostHardwareEnabled;
    PnpCallbacks.EvtCxDevicePreD0ExitPreHardwareDisabled = GpioCxEvtPreD0ExitPreHardwareDisabled;
    PnpCallbacks.EvtCxDevicePostD0Exit = GpioCxEvtPostD0Exit;
    WdfCxDeviceInitSetPnpPowerEventCallbacks(WdfDriverGlobals, CxInit, &PnpCallbacks);

    RtlZeroMemory(&FileConfig, sizeof(FileConfig));
    FileConfig.Size = sizeof(FileConfig);
    FileConfig.EvtCxDeviceFileCreate = GpioCxEvtCxDeviceFileCreate;
    FileConfig.EvtFileClose = GpioCxEvtFileClose;
    FileConfig.AutoForwardCleanupClose = WdfFalse;
    FileConfig.FileObjectClass = WdfFileObjectWdfCannotUseFsContexts;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, GPIOCLX_FILE_CONTEXT);
    Attributes.ExecutionLevel = WdfExecutionLevelPassive;
    WdfCxDeviceInitSetFileObjectConfig(WdfDriverGlobals, CxInit, &FileConfig, &Attributes);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(FdoAttributes, GPIOCLX_DEVICE_CONTEXT);
    FdoAttributes->EvtCleanupCallback = GpioCxEvtDeviceCleanup;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GpioCxDdiProcessAddDevicePostDeviceCreate(
    _In_ WDFDRIVER Driver,
    _In_ WDFDEVICE DeviceHandle)
{
    PGPIOCLX_DRIVER_CONTEXT DriverContext;
    PGPIOCLX_DEVICE_CONTEXT Device;
    WDF_IO_QUEUE_CONFIG QueueConfig;
    NTSTATUS Status;

    if (Driver == NULL || DeviceHandle == NULL)
        return STATUS_INVALID_PARAMETER;

    DriverContext = GpioCxGetDriverContext(Driver);
    Device = GpioCxGetDeviceContext(DeviceHandle);
    if (DriverContext == NULL || !DriverContext->Registered || Device == NULL)
        return STATUS_INVALID_DEVICE_STATE;

    Device->Driver = Driver;
    Device->Packet = &DriverContext->Packet;
    KeInitializeSpinLock(&Device->PendingLock);
    KeInitializeEvent(&Device->WorkIdle, NotificationEvent, TRUE);
    KeInitializeSpinLock(&Device->FallbackLock);
    KeInitializeMutex(&Device->RegionLock, 0);
    InitializeListHead(&Device->RegionConnections);

    /* Only an ACPI controller answers; a device tree one has no GeneralPurposeIo regions */
    Status = WdfFdoQueryForInterface(DeviceHandle, &GUID_ACPI_GPIO_REGION_INTERFACE, (PINTERFACE)&Device->RegionInterface, sizeof(Device->RegionInterface), ACPI_GPIO_REGION_INTERFACE_VERSION, NULL);
    if (!NT_SUCCESS(Status))
    {
        RtlZeroMemory(&Device->RegionInterface, sizeof(Device->RegionInterface));
        Status = WdfFdoQueryForInterface(DeviceHandle, &GUID_ACPI_GPIO_REGION_INTERFACE, (PINTERFACE)&Device->RegionInterface, ACPI_GPIO_REGION_INTERFACE_V1_SIZE, 1, NULL);
        if (!NT_SUCCESS(Status))
            RtlZeroMemory(&Device->RegionInterface, sizeof(Device->RegionInterface));
    }

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&QueueConfig, WdfIoQueueDispatchSequential);
    QueueConfig.EvtIoDeviceControl = GpioCxEvtIoDeviceControl;
    Status = WdfIoQueueCreate(DeviceHandle, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, &Device->Queue);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WdfDeviceCreateDeviceInterface(DeviceHandle, &GUID_DEVINTERFACE_RESOURCE_HUB_CONTROLLER, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Device->Initialized = TRUE;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
GpioCxDdiAcquireInterruptLock(
    _In_ PVOID Context,
    _In_ BANK_ID BankId)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxDeviceFromControllerContext(Context);

    if (Device != NULL)
        GpioCxAcquireBankLock(Device, BankId);
}

static
VOID
NTAPI
GpioCxDdiReleaseInterruptLock(
    _In_ PVOID Context,
    _In_ BANK_ID BankId)
{
    PGPIOCLX_DEVICE_CONTEXT Device = GpioCxDeviceFromControllerContext(Context);

    if (Device != NULL)
        GpioCxReleaseBankLock(Device, BankId);
}

static PVOID GpioCxFunctions[GpioExportLastExportIndex] =
{
    GpioCxDdiRegisterClient,
    GpioCxDdiUnregisterClient,
    GpioCxDdiProcessAddDevicePreDeviceCreate,
    GpioCxDdiProcessAddDevicePostDeviceCreate,
    GpioCxDdiAcquireInterruptLock,
    GpioCxDdiReleaseInterruptLock
};

static
NTSTATUS
NTAPI
GpioCxLibraryBindClient(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_COMPONENT_GLOBALS ClientGlobals)
{
    return WdfCxBindClient(ClassBindInfo,
                           ClientGlobals,
                           GpioCxFunctions,
                           RTL_NUMBER_OF(GpioCxFunctions),
                           1);
}

static
VOID
NTAPI
GpioCxLibraryUnbindClient(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_COMPONENT_GLOBALS ClientGlobals)
{
    UNREFERENCED_PARAMETER(ClientGlobals);
    WdfCxUnbindClient(ClassBindInfo);
}

static WDF_CLASS_LIBRARY_INFO GpioCxLibraryInfo =
{
    sizeof(WDF_CLASS_LIBRARY_INFO),
    {1, 0, 0},
    NULL,
    NULL,
    GpioCxLibraryBindClient,
    GpioCxLibraryUnbindClient
};

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    return WdfCxRegisterLibrary(DriverObject,
                                RegistryPath,
                                L"\\Device\\msgpioclx",
                                &GpioCxLibraryInfo);
}
