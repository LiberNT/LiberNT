/*
 * PROJECT:     LiberNT Loongson SPI controller
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bind the LS7A2000 PCI register BAR to an SpbCx controller
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include "lsspi.h"
#include <wdf.h>
#include <wdmguid.h>
#include <spbcx.h>

#define LSSPI_WINDOW 7
#define LSSPI_MAX_TRANSFERS 16

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(LSSPI_CONTROLLER, LsSpiController)

static NTSTATUS NTAPI
LsSpiPrepare(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    DECLARE_CONST_UNICODE_STRING(ClockName, L"InputClockHz");
    DECLARE_CONST_UNICODE_STRING(MaskName, L"ChipSelectMask");
    PLSSPI_CONTROLLER Controller = LsSpiController(Device);
    BUS_INTERFACE_STANDARD Bus = {0};
    PCI_COMMON_CONFIG Config = {0};
    WDFKEY Key;
    ULONGLONG Bar;
    ULONG Index, Bytes, Count;
    NTSTATUS Status;

    Status = WdfFdoQueryForInterface(Device, &GUID_BUS_INTERFACE_STANDARD,
                                     (PINTERFACE)&Bus, sizeof(Bus), 1, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Bytes = Bus.GetBusData(Bus.Context, PCI_WHICHSPACE_CONFIG, &Config, 0, PCI_COMMON_HDR_LENGTH);
    Bus.InterfaceDereference(Bus.Context);
    if (Bytes != PCI_COMMON_HDR_LENGTH || Config.VendorID != 0x0014 || Config.DeviceID != 0x7a1b ||
        !(Config.Command & PCI_ENABLE_MEMORY_SPACE) ||
        (Config.u.type0.BaseAddresses[0] & (PCI_ADDRESS_MEMORY_TYPE_MASK | PCI_ADDRESS_IO_SPACE)) != PCI_TYPE_64BIT)
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    Bar = ((ULONGLONG)Config.u.type0.BaseAddresses[1] << 32) |
          (Config.u.type0.BaseAddresses[0] & PCI_ADDRESS_MEMORY_ADDRESS_MASK);
    Count = WdfCmResourceListGetCount(Raw);
    if (!Bar || Count != WdfCmResourceListGetCount(Translated))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (Index = 0; Index < Count; Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = WdfCmResourceListGetDescriptor(Raw, Index);
        if (!Resource || Resource->Type != CmResourceTypeMemory ||
            (ULONGLONG)Resource->u.Memory.Start.QuadPart != Bar)
            continue;
        Resource = WdfCmResourceListGetDescriptor(Translated, Index);
        if (!Resource || Resource->Type != CmResourceTypeMemory ||
            Resource->u.Memory.Length < LSSPI_WINDOW || Resource->u.Memory.Start.QuadPart <= 0)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Controller->Base = MmMapIoSpace(Resource->u.Memory.Start, LSSPI_WINDOW, MmNonCached);
        if (!Controller->Base)
            return STATUS_INSUFFICIENT_RESOURCES;
        break;
    }
    if (!Controller->Base)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    Controller->InputClockHz = 0;
    Controller->ChipSelectMask = 0;
    Controller->Faulted = FALSE;
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(Device, PLUGPLAY_REGKEY_DEVICE, KEY_QUERY_VALUE,
                                            WDF_NO_OBJECT_ATTRIBUTES, &Key)))
    {
        ULONG Clock, Mask;
        if (NT_SUCCESS(WdfRegistryQueryULong(Key, &ClockName, &Clock)) &&
            NT_SUCCESS(WdfRegistryQueryULong(Key, &MaskName, &Mask)) && Mask <= 0xf)
        {
            Controller->InputClockHz = Clock;
            Controller->ChipSelectMask = Mask;
        }
        WdfRegistryClose(Key);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
LsSpiRelease(WDFDEVICE Device, WDFCMRESLIST Translated)
{
    PLSSPI_CONTROLLER Controller = LsSpiController(Device);

    UNREFERENCED_PARAMETER(Translated);
    if (Controller->Base)
        MmUnmapIoSpace(Controller->Base, LSSPI_WINDOW);
    Controller->Base = NULL;
    return STATUS_SUCCESS;
}

static NTSTATUS
LsSpiGetTarget(PLSSPI_CONTROLLER Controller, SPBTARGET Target, PLSSPI_TARGET Settings)
{
    SPB_CONNECTION_PARAMETERS Parameters;
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties;

    SPB_CONNECTION_PARAMETERS_INIT(&Parameters);
    SpbTargetGetConnectionParameters(Target, &Parameters);
    Properties = Parameters.ConnectionParameters;
    if (!Properties)
        return STATUS_INVALID_PARAMETER;
    return LsSpiConfigure(Controller, Properties->ConnectionProperties, Properties->PropertiesLength, Settings);
}

static NTSTATUS
LsSpiConnect(WDFDEVICE Device, SPBTARGET Target)
{
    LSSPI_TARGET Settings;
    return LsSpiGetTarget(LsSpiController(Device), Target, &Settings);
}

static NTSTATUS
LsSpiRequest(PLSSPI_CONTROLLER Controller, SPBTARGET Target, SPBREQUEST Request,
             ULONG Count, PSIZE_T Completed)
{
    LSSPI_TRANSFER Transfers[LSSPI_MAX_TRANSFERS];
    SPB_REQUEST_PARAMETERS Parameters;
    LSSPI_TARGET Settings;
    NTSTATUS Status;
    ULONG Index;

    SPB_REQUEST_PARAMETERS_INIT(&Parameters);
    SpbRequestGetParameters(Request, &Parameters);
    if (!Count || Count > RTL_NUMBER_OF(Transfers) || Parameters.SequenceTransferCount != Count ||
        Parameters.Position != SpbRequestSequencePositionSingle)
        return STATUS_NOT_SUPPORTED;
    Status = LsSpiGetTarget(Controller, Target, &Settings);
    if (!NT_SUCCESS(Status))
        return Status;
    for (Index = 0; Index < Count; Index++)
    {
        SPB_TRANSFER_DESCRIPTOR Descriptor;
        PMDL Mdl = NULL;

        SPB_TRANSFER_DESCRIPTOR_INIT(&Descriptor);
        SpbRequestGetTransferParameters(Request, Index, &Descriptor, &Mdl);
        if (!Mdl || Mdl->Next || Descriptor.DelayInUs ||
            Descriptor.TransferLength != MmGetMdlByteCount(Mdl) ||
            (Descriptor.Direction != SpbTransferDirectionFromDevice &&
             Descriptor.Direction != SpbTransferDirectionToDevice))
            return STATUS_NOT_SUPPORTED;
        Transfers[Index].Data = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute);
        if (!Transfers[Index].Data)
            return STATUS_INSUFFICIENT_RESOURCES;
        Transfers[Index].Length = Descriptor.TransferLength;
        Transfers[Index].Read = Descriptor.Direction == SpbTransferDirectionFromDevice;
    }
    return LsSpiExecute(Controller, &Settings, Transfers, Count, Completed);
}

static VOID
LsSpiSequence(WDFDEVICE Device, SPBTARGET Target, SPBREQUEST Request, ULONG Count)
{
    SIZE_T Completed = 0;
    NTSTATUS Status = LsSpiRequest(LsSpiController(Device), Target, Request, Count, &Completed);

    WdfRequestSetInformation((WDFREQUEST)Request, Completed);
    SpbRequestComplete(Request, Status);
}

static VOID
LsSpiSingle(WDFDEVICE Device, SPBTARGET Target, SPBREQUEST Request, size_t Length)
{
    UNREFERENCED_PARAMETER(Length);
    LsSpiSequence(Device, Target, Request, 1);
}

static NTSTATUS NTAPI
LsSpiAdd(WDFDRIVER Driver, PWDFDEVICE_INIT Init)
{
    WDF_PNPPOWER_EVENT_CALLBACKS Pnp;
    WDF_OBJECT_ATTRIBUTES Attributes;
    SPB_CONTROLLER_CONFIG Config;
    WDFDEVICE Device;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Driver);
    Status = SpbDeviceInitConfig(Init);
    if (!NT_SUCCESS(Status))
        return Status;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&Pnp);
    Pnp.EvtDevicePrepareHardware = LsSpiPrepare;
    Pnp.EvtDeviceReleaseHardware = LsSpiRelease;
    WdfDeviceInitSetPnpPowerEventCallbacks(Init, &Pnp);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, LSSPI_CONTROLLER);
    Attributes.ExecutionLevel = WdfExecutionLevelPassive;
    Status = WdfDeviceCreate(&Init, &Attributes, &Device);
    if (!NT_SUCCESS(Status))
        return Status;
    SPB_CONTROLLER_CONFIG_INIT(&Config);
    Config.EvtSpbTargetConnect = LsSpiConnect;
    Config.EvtSpbIoSequence = LsSpiSequence;
    Config.EvtSpbIoRead = LsSpiSingle;
    Config.EvtSpbIoWrite = LsSpiSingle;
    return SpbDeviceInitialize(Device, &Config);
}

NTSTATUS NTAPI
DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG Config;

    WDF_DRIVER_CONFIG_INIT(&Config, LsSpiAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &Config, WDF_NO_HANDLE);
}
