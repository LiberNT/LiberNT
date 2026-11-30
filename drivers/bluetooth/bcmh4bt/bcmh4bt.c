/*
 * PROJECT:     LiberNT Broadcom Bluetooth UART transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Broadcom H4 UART Bluetooth transport bus driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "bcmh4bt.h"
#include <acpiioct.h>

#define NDEBUG
#include <debug.h>

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD BcmH4EvtDeviceAdd;
static EVT_WDF_DEVICE_PREPARE_HARDWARE BcmH4EvtPrepareHardware;
static EVT_WDF_DEVICE_D0_ENTRY BcmH4EvtD0Entry;
static EVT_WDF_DEVICE_D0_EXIT BcmH4EvtD0Exit;
static EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL BcmH4EvtPdoIoctl;

static
NTSTATUS
BcmH4Ioctl(
    _In_ WDFIOTARGET Target,
    _In_ ULONG Code,
    _In_reads_bytes_opt_(Length) PVOID Input,
    _In_ ULONG Length)
{
    WDF_MEMORY_DESCRIPTOR Descriptor;
    WDF_REQUEST_SEND_OPTIONS Options;

    WDF_REQUEST_SEND_OPTIONS_INIT(&Options, 0);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&Options, WDF_REL_TIMEOUT_IN_MS(1000));
    if (Input && Length)
    {
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Descriptor, Input, Length);
        return WdfIoTargetSendIoctlSynchronously(Target, NULL, Code, &Descriptor, NULL, &Options, NULL);
    }
    return WdfIoTargetSendIoctlSynchronously(Target, NULL, Code, NULL, NULL, &Options, NULL);
}

static
NTSTATUS
BcmH4OpenConnection(
    _In_ PBCMH4_DEVICE Dev,
    _In_ LARGE_INTEGER Connection,
    _Out_ WDFIOTARGET *Target)
{
    DECLARE_UNICODE_STRING_SIZE(Path, RESOURCE_HUB_PATH_SIZE);
    WDF_IO_TARGET_OPEN_PARAMS Params;
    NTSTATUS Status;

    *Target = NULL;
    Status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&Path, Connection.LowPart, Connection.HighPart);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WdfIoTargetCreate(Dev->Device, WDF_NO_OBJECT_ATTRIBUTES, Target);
    if (!NT_SUCCESS(Status))
        return Status;
    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&Params, &Path, GENERIC_READ | GENERIC_WRITE);
    Status = WdfIoTargetOpen(*Target, &Params);
    if (!NT_SUCCESS(Status))
    {
        WdfObjectDelete(*Target);
        *Target = NULL;
    }
    return Status;
}

static
NTSTATUS
BcmH4SetEnable(
    _In_ PBCMH4_DEVICE Dev,
    _In_ BOOLEAN On)
{
    UCHAR Value = On ? 1 : 0;

    if (!Dev->Gpio)
        return STATUS_SUCCESS;
    return BcmH4Ioctl(Dev->Gpio, IOCTL_GPIO_WRITE_PINS, &Value, sizeof(Value));
}

static
NTSTATUS
BcmH4ConfigureUart(
    _In_ PBCMH4_DEVICE Dev)
{
    SERIAL_BAUD_RATE Baud = { BCMH4_UART_BAUD };
    SERIAL_LINE_CONTROL Line = { STOP_BIT_1, NO_PARITY, 8 };
    SERIAL_HANDFLOW Flow;
    SERIAL_TIMEOUTS Timeouts;
    ULONG Purge = SERIAL_PURGE_RXCLEAR | SERIAL_PURGE_TXCLEAR;
    NTSTATUS Status;

    RtlZeroMemory(&Flow, sizeof(Flow));
    Flow.ControlHandShake = SERIAL_CTS_HANDSHAKE;
    Flow.FlowReplace = SERIAL_RTS_HANDSHAKE;
    RtlZeroMemory(&Timeouts, sizeof(Timeouts));
    Timeouts.ReadIntervalTimeout = MAXULONG;
    Timeouts.ReadTotalTimeoutMultiplier = MAXULONG;
    Timeouts.ReadTotalTimeoutConstant = BCMH4_READ_TIMEOUT_MS;
    Timeouts.WriteTotalTimeoutConstant = 1000;

    Status = BcmH4Ioctl(Dev->Uart, IOCTL_SERIAL_SET_BAUD_RATE, &Baud, sizeof(Baud));
    if (NT_SUCCESS(Status))
        Status = BcmH4Ioctl(Dev->Uart, IOCTL_SERIAL_SET_LINE_CONTROL, &Line, sizeof(Line));
    if (NT_SUCCESS(Status))
        Status = BcmH4Ioctl(Dev->Uart, IOCTL_SERIAL_SET_HANDFLOW, &Flow, sizeof(Flow));
    if (NT_SUCCESS(Status))
        Status = BcmH4Ioctl(Dev->Uart, IOCTL_SERIAL_SET_TIMEOUTS, &Timeouts, sizeof(Timeouts));
    if (NT_SUCCESS(Status))
        Status = BcmH4Ioctl(Dev->Uart, IOCTL_SERIAL_PURGE, &Purge, sizeof(Purge));
    return Status;
}

NTSTATUS
BcmH4SetHostBaudRate(
    _In_ PBCMH4_DEVICE Dev,
    _In_ ULONG BaudRate)
{
    SERIAL_BAUD_RATE Baud;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Dev->Uart != NULL);
    Baud.BaudRate = BaudRate;
    return BcmH4Ioctl(Dev->Uart, IOCTL_SERIAL_SET_BAUD_RATE, &Baud, sizeof(Baud));
}

static
VOID
NTAPI
BcmH4Thread(
    _In_ PVOID Context)
{
    PBCMH4_DEVICE Dev = Context;
    NTSTATUS Status;

    if (Dev->Gpio)
    {
        BcmH4SetEnable(Dev, FALSE);
        BcmH4Sleep(50);
        BcmH4SetEnable(Dev, TRUE);
        BcmH4Sleep(300);
    }

    Status = BcmH4ConfigureUart(Dev);
    if (NT_SUCCESS(Status))
    {
        BcmH4ResetParser(Dev);
        Status = BcmH4InitializeController(Dev);
    }
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("BCMH4BT: controller bring-up failed 0x%08lx\n", Status);
        PsTerminateSystemThread(Status);
    }

    BcmH4FlushPackets(Dev);
    Dev->Ready = TRUE;
    if (!Dev->Child && !NT_SUCCESS(BcmH4CreatePdo(Dev)))
        DPRINT1("BCMH4BT: radio PDO not created\n");

    while (!Dev->StopThread)
        BcmH4Pump(Dev);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static const UCHAR BcmH4DsdUuid[16] =
{
    0x14, 0xD8, 0xFF, 0xDA, 0xBA, 0x6E, 0x8C, 0x4D,
    0x8A, 0x91, 0xBC, 0x9B, 0xBF, 0x4A, 0xA3, 0x01
};

static
BOOLEAN
BcmH4ArgumentFits(
    _In_ PACPI_METHOD_ARGUMENT Argument,
    _In_ PUCHAR End)
{
    return (PUCHAR)Argument + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) <= End &&
           (PUCHAR)Argument->Data + Argument->DataLength <= End;
}

static
BOOLEAN
BcmH4ParseAddress(
    _In_ PACPI_METHOD_ARGUMENT Value,
    _Out_writes_(BCMH4_BD_ADDR_LENGTH) PUCHAR Address)
{
    PUCHAR End = Value->Data + Value->DataLength;
    PACPI_METHOD_ARGUMENT Element = (PACPI_METHOD_ARGUMENT)Value->Data;
    ULONG Index;
    UCHAR Or = 0, And = 0xFF;

    if (Value->Type != ACPI_METHOD_ARGUMENT_PACKAGE)
        return FALSE;
    for (Index = 0; Index < BCMH4_BD_ADDR_LENGTH; Index++)
    {
        if (!BcmH4ArgumentFits(Element, End) ||
            Element->Type != ACPI_METHOD_ARGUMENT_INTEGER ||
            Element->DataLength != sizeof(ULONG) ||
            Element->Argument > 0xFF)
        {
            return FALSE;
        }
        Address[Index] = (UCHAR)Element->Argument;
        Or |= Address[Index];
        And &= Address[Index];
        Element = ACPI_METHOD_NEXT_ARGUMENT(Element);
    }
    return (PUCHAR)Element == End && Or != 0 && And != 0xFF;
}

static
VOID
BcmH4ReadDeviceTreeAddress(
    _In_ PBCMH4_DEVICE Dev)
{
    DECLARE_CONST_UNICODE_STRING(ValueName, L"local-bd-address");
    UCHAR Address[BCMH4_BD_ADDR_LENGTH];
    UCHAR Or = 0, And = 0xFF;
    ULONG Length = 0, Type = REG_NONE, Index;
    WDFKEY Key;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Dev->HavePlatformAddress);
    Status = WdfDeviceOpenRegistryKey(Dev->Device, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &Key);
    if (!NT_SUCCESS(Status))
        return;
    Status = WdfRegistryQueryValue(Key, &ValueName, sizeof(Address), Address, &Length, &Type);
    WdfRegistryClose(Key);
    if (!NT_SUCCESS(Status) || Type != REG_BINARY || Length != sizeof(Address))
        return;
    for (Index = 0; Index < BCMH4_BD_ADDR_LENGTH; Index++)
    {
        Or |= Address[Index];
        And &= Address[Index];
    }
    if (Or == 0 || And == 0xFF)
        return;
    RtlCopyMemory(Dev->PlatformAddress, Address, sizeof(Address));
    Dev->HavePlatformAddress = TRUE;
}

static
VOID
BcmH4ReadPlatformAddress(
    _In_ PBCMH4_DEVICE Dev)
{
    ULONG OutputStorage[128];
    ACPI_EVAL_INPUT_BUFFER Input;
    PACPI_EVAL_OUTPUT_BUFFER Output = (PACPI_EVAL_OUTPUT_BUFFER)OutputStorage;
    WDF_MEMORY_DESCRIPTOR InputDescriptor, OutputDescriptor;
    PACPI_METHOD_ARGUMENT Uuid, Properties, Pair;
    ULONG_PTR Returned = 0;
    PUCHAR End;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Dev->HavePlatformAddress = FALSE;
    RtlZeroMemory(&Input, sizeof(Input));
    RtlZeroMemory(OutputStorage, sizeof(OutputStorage));
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    Input.MethodNameAsUlong = 'DSD_';
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&InputDescriptor, &Input, sizeof(Input));
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&OutputDescriptor, OutputStorage, sizeof(OutputStorage));
    Status = WdfIoTargetSendIoctlSynchronously(WdfDeviceGetIoTarget(Dev->Device), NULL, IOCTL_ACPI_EVAL_METHOD,
                                               &InputDescriptor, &OutputDescriptor, NULL, &Returned);
    if (!NT_SUCCESS(Status) || Returned < sizeof(ACPI_EVAL_OUTPUT_BUFFER) ||
        Output->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE || Output->Count < 2)
    {
        DPRINT("BCMH4BT: no platform address in _DSD (0x%08lx)\n", Status);
        BcmH4ReadDeviceTreeAddress(Dev);
        return;
    }

    End = (PUCHAR)OutputStorage + min(Returned, sizeof(OutputStorage));
    Uuid = Output->Argument;
    if (!BcmH4ArgumentFits(Uuid, End) || Uuid->Type != ACPI_METHOD_ARGUMENT_BUFFER ||
        Uuid->DataLength != sizeof(BcmH4DsdUuid) ||
        RtlCompareMemory(Uuid->Data, BcmH4DsdUuid, sizeof(BcmH4DsdUuid)) != sizeof(BcmH4DsdUuid))
    {
        return;
    }
    Properties = ACPI_METHOD_NEXT_ARGUMENT(Uuid);
    if (!BcmH4ArgumentFits(Properties, End) || Properties->Type != ACPI_METHOD_ARGUMENT_PACKAGE)
        return;

    End = Properties->Data + Properties->DataLength;
    for (Pair = (PACPI_METHOD_ARGUMENT)Properties->Data; BcmH4ArgumentFits(Pair, End);
         Pair = ACPI_METHOD_NEXT_ARGUMENT(Pair))
    {
        PUCHAR PairEnd = Pair->Data + Pair->DataLength;
        PACPI_METHOD_ARGUMENT Name = (PACPI_METHOD_ARGUMENT)Pair->Data;

        if (Pair->Type != ACPI_METHOD_ARGUMENT_PACKAGE || !BcmH4ArgumentFits(Name, PairEnd) ||
            Name->Type != ACPI_METHOD_ARGUMENT_STRING || Name->DataLength != sizeof("local-bd-address") ||
            RtlCompareMemory(Name->Data, "local-bd-address", sizeof("local-bd-address")) != sizeof("local-bd-address"))
        {
            continue;
        }
        if (BcmH4ArgumentFits(ACPI_METHOD_NEXT_ARGUMENT(Name), PairEnd) &&
            BcmH4ParseAddress(ACPI_METHOD_NEXT_ARGUMENT(Name), Dev->PlatformAddress))
        {
            Dev->HavePlatformAddress = TRUE;
        }
        break;
    }
    DPRINT("BCMH4BT: %s platform address\n", Dev->HavePlatformAddress ? "valid" : "no valid");
}

static
NTSTATUS
NTAPI
BcmH4EvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PBCMH4_DEVICE Dev = BcmH4GetDevice(Device);
    ULONG Index;

    UNREFERENCED_PARAMETER(ResourcesRaw);
    for (Index = 0; Index < WdfCmResourceListGetCount(ResourcesTranslated); Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = WdfCmResourceListGetDescriptor(ResourcesTranslated, Index);

        if (!Resource || Resource->Type != CmResourceTypeConnection)
            continue;
        if (Resource->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            Resource->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_UART && !Dev->HasUart)
        {
            Dev->UartConnection.LowPart = Resource->u.Connection.IdLowPart;
            Dev->UartConnection.HighPart = Resource->u.Connection.IdHighPart;
            Dev->HasUart = TRUE;
        }
        else if (Resource->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_GPIO &&
                 Resource->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_GPIO_IO && !Dev->HasGpio)
        {
            Dev->GpioConnection.LowPart = Resource->u.Connection.IdLowPart;
            Dev->GpioConnection.HighPart = Resource->u.Connection.IdHighPart;
            Dev->HasGpio = TRUE;
        }
    }
    if (!Dev->HasUart)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    BcmH4ReadPlatformAddress(Dev);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
BcmH4EvtD0Entry(
    _In_ WDFDEVICE Device,
    _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PBCMH4_DEVICE Dev = BcmH4GetDevice(Device);
    HANDLE Thread;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(PreviousState);
    ASSERT(Dev->Thread == NULL);
    Status = BcmH4OpenConnection(Dev, Dev->UartConnection, &Dev->Uart);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("BCMH4BT: UART connection unavailable 0x%08lx\n", Status);
        return Status;
    }
    if (Dev->HasGpio && !NT_SUCCESS(BcmH4OpenConnection(Dev, Dev->GpioConnection, &Dev->Gpio)))
        DPRINT1("BCMH4BT: enable GPIO unavailable\n");

    Dev->StopThread = FALSE;
    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, BcmH4Thread, Dev);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(Thread, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Dev->Thread, NULL);
    ZwClose(Thread);
    return Status;
}

static
NTSTATUS
NTAPI
BcmH4EvtD0Exit(
    _In_ WDFDEVICE Device,
    _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PBCMH4_DEVICE Dev = BcmH4GetDevice(Device);

    UNREFERENCED_PARAMETER(TargetState);
    Dev->Ready = FALSE;
    Dev->StopThread = TRUE;
    if (Dev->Thread)
    {
        KeWaitForSingleObject(Dev->Thread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(Dev->Thread);
        Dev->Thread = NULL;
    }
    BcmH4FlushPackets(Dev);
    if (Dev->Uart && !Dev->Gpio)
    {
        Dev->StopThread = FALSE;
        BcmH4ResetParser(Dev);
        BcmH4RestoreBaudRate(Dev);
        BcmH4FlushPackets(Dev);
        Dev->StopThread = TRUE;
    }
    BcmH4SetEnable(Dev, FALSE);
    if (Dev->Gpio)
    {
        WdfObjectDelete(Dev->Gpio);
        Dev->Gpio = NULL;
    }
    if (Dev->Uart)
    {
        WdfObjectDelete(Dev->Uart);
        Dev->Uart = NULL;
    }
    return STATUS_SUCCESS;
}

static
WDFQUEUE
BcmH4ReadQueueForType(
    _In_ PBCMH4_DEVICE Dev,
    _In_ UCHAR Type)
{
    return Type == BCMH4_PKT_EVENT ? Dev->EventQueue : Dev->AclQueue;
}

VOID
BcmH4DeliverPackets(
    _In_ PBCMH4_DEVICE Dev)
{
    for (;;)
    {
        PBCMH4_PACKET Packet;
        WDFREQUEST Request;
        WDFMEMORY Memory;
        PBTHX_HCI_READ_WRITE_CONTEXT Context;
        size_t Size;
        KIRQL OldIrql;

        KeAcquireSpinLock(&Dev->Lock, &OldIrql);
        if (IsListEmpty(&Dev->RxPackets))
        {
            KeReleaseSpinLock(&Dev->Lock, OldIrql);
            return;
        }
        Packet = CONTAINING_RECORD(Dev->RxPackets.Flink, BCMH4_PACKET, Link);
        KeReleaseSpinLock(&Dev->Lock, OldIrql);

        if (Packet->Type == BCMH4_PKT_SCO)
        {
            ExFreePoolWithTag(BcmH4TakePacket(Dev), BCMH4_TAG);
            continue;
        }
        if (!NT_SUCCESS(WdfIoQueueRetrieveNextRequest(BcmH4ReadQueueForType(Dev, Packet->Type), &Request)))
            return;

        Packet = BcmH4TakePacket(Dev);
        ASSERT(Packet != NULL);
        if (NT_SUCCESS(WdfRequestRetrieveOutputMemory(Request, &Memory)))
        {
            Context = WdfMemoryGetBuffer(Memory, &Size);
            if (Size >= FIELD_OFFSET(BTHX_HCI_READ_WRITE_CONTEXT, Data) + Packet->Length)
            {
                Context->DataLen = Packet->Length;
                Context->Type = Packet->Type == BCMH4_PKT_EVENT ? HciPacketEvent : HciPacketAclData;
                RtlCopyMemory(Context->Data, Packet->Data, Packet->Length);
                WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS,
                                                  FIELD_OFFSET(BTHX_HCI_READ_WRITE_CONTEXT, Data) + Packet->Length);
            }
            else
            {
                WdfRequestComplete(Request, STATUS_BUFFER_TOO_SMALL);
            }
        }
        else
        {
            WdfRequestComplete(Request, STATUS_INVALID_PARAMETER);
        }
        ExFreePoolWithTag(Packet, BCMH4_TAG);
    }
}

VOID
BcmH4FlushPackets(
    _In_ PBCMH4_DEVICE Dev)
{
    PBCMH4_PACKET Packet;

    while ((Packet = BcmH4TakePacket(Dev)) != NULL)
        ExFreePoolWithTag(Packet, BCMH4_TAG);
}

static
VOID
NTAPI
BcmH4EvtPdoIoctl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode)
{
    PBCMH4_DEVICE Dev = BcmH4GetPdo(WdfIoQueueGetDevice(Queue))->Parent;
    WDFMEMORY Input, Output;
    PVOID InBuffer, OutBuffer;
    size_t InSize, OutSize;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    switch (IoControlCode)
    {
        case IOCTL_BTHX_GET_VERSION:
            Status = WdfRequestRetrieveOutputMemory(Request, &Output);
            if (!NT_SUCCESS(Status))
                break;
            OutBuffer = WdfMemoryGetBuffer(Output, &OutSize);
            if (OutSize < sizeof(BTHX_VERSION))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            ((PBTHX_VERSION)OutBuffer)->Version = BTHX_DDI_VERSION_1;
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(BTHX_VERSION));
            return;

        case IOCTL_BTHX_SET_VERSION:
            Status = WdfRequestRetrieveInputMemory(Request, &Input);
            if (!NT_SUCCESS(Status))
                break;
            InBuffer = WdfMemoryGetBuffer(Input, &InSize);
            Status = InSize >= sizeof(BTHX_VERSION) && ((PBTHX_VERSION)InBuffer)->Version == BTHX_DDI_VERSION_1 ?
                     STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
            break;

        case IOCTL_BTHX_QUERY_CAPABILITIES:
            Status = WdfRequestRetrieveOutputMemory(Request, &Output);
            if (!NT_SUCCESS(Status))
                break;
            OutBuffer = WdfMemoryGetBuffer(Output, &OutSize);
            if (OutSize < sizeof(BTHX_CAPABILITIES))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            RtlZeroMemory(OutBuffer, sizeof(BTHX_CAPABILITIES));
            ((PBTHX_CAPABILITIES)OutBuffer)->MaxAclTransferInSize = BCMH4_MAX_ACL_IN;
            ((PBTHX_CAPABILITIES)OutBuffer)->ScoSupport = ScoSupportNone;
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(BTHX_CAPABILITIES));
            return;

        case IOCTL_BTHX_WRITE_HCI:
        {
            PBTHX_HCI_READ_WRITE_CONTEXT Context;

            Status = WdfRequestRetrieveInputMemory(Request, &Input);
            if (!NT_SUCCESS(Status))
                break;
            Context = WdfMemoryGetBuffer(Input, &InSize);
            if (InSize < FIELD_OFFSET(BTHX_HCI_READ_WRITE_CONTEXT, Data) ||
                Context->DataLen > InSize - FIELD_OFFSET(BTHX_HCI_READ_WRITE_CONTEXT, Data) ||
                (Context->Type != HciPacketCommand && Context->Type != HciPacketAclData))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            if (!Dev->Ready)
            {
                Status = STATUS_DEVICE_NOT_READY;
                break;
            }
            Status = BcmH4Send(Dev,
                               Context->Type == HciPacketCommand ? BCMH4_PKT_COMMAND : BCMH4_PKT_ACL,
                               Context->Data, Context->DataLen);
            if (NT_SUCCESS(Status) && NT_SUCCESS(WdfRequestRetrieveOutputMemory(Request, &Output)))
            {
                OutBuffer = WdfMemoryGetBuffer(Output, &OutSize);
                if (OutSize >= sizeof(ULONG))
                {
                    *(PULONG)OutBuffer = Context->DataLen;
                    WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(ULONG));
                    return;
                }
            }
            break;
        }

        case IOCTL_BTHX_READ_HCI:
        {
            UCHAR Type;

            Status = WdfRequestRetrieveInputMemory(Request, &Input);
            if (!NT_SUCCESS(Status))
                break;
            InBuffer = WdfMemoryGetBuffer(Input, &InSize);
            if (InSize < sizeof(UCHAR))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Type = *(PUCHAR)InBuffer;
            if (Type != HciPacketEvent && Type != HciPacketAclData)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Status = WdfRequestForwardToIoQueue(Request,
                                                BcmH4ReadQueueForType(Dev, Type == HciPacketEvent ? BCMH4_PKT_EVENT : BCMH4_PKT_ACL));
            if (NT_SUCCESS(Status))
                return;
            break;
        }

        default:
            Status = STATUS_NOT_SUPPORTED;
            break;
    }
    WdfRequestComplete(Request, Status);
}

NTSTATUS
BcmH4CreatePdo(
    _In_ PBCMH4_DEVICE Dev)
{
    DECLARE_CONST_UNICODE_STRING(CompatibleId, BCMH4_PDO_COMPATIBLE_ID);
    DECLARE_CONST_UNICODE_STRING(InstanceId, L"00");
    const BCMH4_CHIP *Chip = BcmH4FindChip(Dev->LmpSubversion);
    UNICODE_STRING HardwareId;
    UNICODE_STRING Description;
    WDF_IO_QUEUE_CONFIG QueueConfig;
    WDF_OBJECT_ATTRIBUTES Attributes;
    PWDFDEVICE_INIT Init;
    WDFDEVICE Child;
    WDFQUEUE Queue;
    NTSTATUS Status;

    ASSERT(Dev->Child == NULL);
    RtlInitUnicodeString(&HardwareId, Chip ? Chip->HardwareId : BCMH4_PDO_HARDWARE_ID);
    RtlInitUnicodeString(&Description, Chip ? Chip->Description : BCMH4_PDO_DESCRIPTION);
    Init = WdfPdoInitAllocate(Dev->Device);
    if (!Init)
        return STATUS_INSUFFICIENT_RESOURCES;
    WdfDeviceInitSetDeviceType(Init, FILE_DEVICE_BLUETOOTH);
    Status = WdfPdoInitAssignDeviceID(Init, &HardwareId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddHardwareID(Init, &HardwareId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddCompatibleID(Init, &CompatibleId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAssignInstanceID(Init, &InstanceId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddDeviceText(Init, &Description, &Description, 0x409);
    if (!NT_SUCCESS(Status))
    {
        WdfDeviceInitFree(Init);
        return Status;
    }
    WdfPdoInitSetDefaultLocale(Init, 0x409);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, BCMH4_PDO);
    Attributes.ExecutionLevel = WdfExecutionLevelPassive;
    Status = WdfDeviceCreate(&Init, &Attributes, &Child);
    if (!NT_SUCCESS(Status))
    {
        WdfDeviceInitFree(Init);
        return Status;
    }
    BcmH4GetPdo(Child)->Parent = Dev;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&QueueConfig, WdfIoQueueDispatchParallel);
    QueueConfig.EvtIoDeviceControl = BcmH4EvtPdoIoctl;
    QueueConfig.EvtIoInternalDeviceControl = BcmH4EvtPdoIoctl;
    Status = WdfIoQueueCreate(Child, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, &Queue);
    if (NT_SUCCESS(Status))
    {
        WDF_IO_QUEUE_CONFIG_INIT(&QueueConfig, WdfIoQueueDispatchManual);
        Status = WdfIoQueueCreate(Child, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, &Dev->EventQueue);
    }
    if (NT_SUCCESS(Status))
        Status = WdfIoQueueCreate(Child, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, &Dev->AclQueue);
    if (NT_SUCCESS(Status))
        Status = WdfFdoAddStaticChild(Dev->Device, Child);
    if (!NT_SUCCESS(Status))
    {
        WdfObjectDelete(Child);
        return Status;
    }
    Dev->Child = Child;
    IoInvalidateDeviceRelations(WdfDeviceWdmGetPhysicalDevice(Dev->Device), BusRelations);
    DPRINT("BCMH4BT: radio ready\n");
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
BcmH4EvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS Callbacks;
    WDF_OBJECT_ATTRIBUTES Attributes;
    PBCMH4_DEVICE Dev;
    WDFDEVICE Device;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Driver);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&Callbacks);
    Callbacks.EvtDevicePrepareHardware = BcmH4EvtPrepareHardware;
    Callbacks.EvtDeviceD0Entry = BcmH4EvtD0Entry;
    Callbacks.EvtDeviceD0Exit = BcmH4EvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &Callbacks);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, BCMH4_DEVICE);
    Status = WdfDeviceCreate(&DeviceInit, &Attributes, &Device);
    if (!NT_SUCCESS(Status))
        return Status;

    Dev = BcmH4GetDevice(Device);
    Dev->Device = Device;
    KeInitializeSpinLock(&Dev->Lock);
    KeInitializeMutex(&Dev->WriteLock, 0);
    InitializeListHead(&Dev->RxPackets);
    KeInitializeEvent(&Dev->RxEvent, SynchronizationEvent, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG Config;

    WDF_DRIVER_CONFIG_INIT(&Config, BcmH4EvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &Config, WDF_NO_HANDLE);
}
