/*
 * PROJECT:     LiberNT Loongson I2C controller
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bind a Loongson ACPI I2C register window to SpbCx
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lsi2c.h"
#include <wdf.h>
#include <spbcx.h>

#define LSI2C_WINDOW 5
#define LSI2C_MAX_TRANSFERS 16

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(LSI2C_CONTROLLER, LsI2cController)

static NTSTATUS NTAPI
LsI2cPrepare(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    PLSI2C_CONTROLLER Controller = LsI2cController(Device);
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Window = NULL;
    ULONG Index;

    UNREFERENCED_PARAMETER(Raw);
    for (Index = 0; Index < WdfCmResourceListGetCount(Translated); Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = WdfCmResourceListGetDescriptor(Translated, Index);
        if (!Resource || Resource->Type != CmResourceTypeMemory)
            continue;
        if (Window || Resource->u.Memory.Start.QuadPart <= 0 || Resource->u.Memory.Length < LSI2C_WINDOW)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Window = Resource;
    }
    if (!Window)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Controller->Base = MmMapIoSpace(Window->u.Memory.Start, LSI2C_WINDOW, MmNonCached);
    if (!Controller->Base)
        return STATUS_INSUFFICIENT_RESOURCES;
    Controller->Faulted = FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
LsI2cRelease(WDFDEVICE Device, WDFCMRESLIST Translated)
{
    PLSI2C_CONTROLLER Controller = LsI2cController(Device);

    UNREFERENCED_PARAMETER(Translated);
    if (Controller->Base)
        MmUnmapIoSpace(Controller->Base, LSI2C_WINDOW);
    Controller->Base = NULL;
    return STATUS_SUCCESS;
}

static NTSTATUS
LsI2cGetTarget(SPBTARGET Target, PLSI2C_TARGET Settings)
{
    SPB_CONNECTION_PARAMETERS Parameters;
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties;

    SPB_CONNECTION_PARAMETERS_INIT(&Parameters);
    SpbTargetGetConnectionParameters(Target, &Parameters);
    Properties = Parameters.ConnectionParameters;
    if (!Properties)
        return STATUS_INVALID_PARAMETER;
    return LsI2cConfigure(Properties->ConnectionProperties, Properties->PropertiesLength, Settings);
}

static NTSTATUS
LsI2cConnect(WDFDEVICE Device, SPBTARGET Target)
{
    LSI2C_TARGET Settings;
    UNREFERENCED_PARAMETER(Device);
    return LsI2cGetTarget(Target, &Settings);
}

static NTSTATUS
LsI2cRequest(PLSI2C_CONTROLLER Controller, SPBTARGET Target, SPBREQUEST Request,
             ULONG Count, PSIZE_T Completed)
{
    LSI2C_TRANSFER Transfers[LSI2C_MAX_TRANSFERS];
    SPB_REQUEST_PARAMETERS Parameters;
    LSI2C_TARGET Settings;
    NTSTATUS Status;
    ULONG Index;

    SPB_REQUEST_PARAMETERS_INIT(&Parameters);
    SpbRequestGetParameters(Request, &Parameters);
    if (!Count || Count > RTL_NUMBER_OF(Transfers) || Parameters.SequenceTransferCount != Count ||
        Parameters.Position != SpbRequestSequencePositionSingle)
        return STATUS_NOT_SUPPORTED;
    Status = LsI2cGetTarget(Target, &Settings);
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
    return LsI2cExecute(Controller, &Settings, Transfers, Count, Completed);
}

static VOID
LsI2cSequence(WDFDEVICE Device, SPBTARGET Target, SPBREQUEST Request, ULONG Count)
{
    SIZE_T Completed = 0;
    NTSTATUS Status = LsI2cRequest(LsI2cController(Device), Target, Request, Count, &Completed);

    WdfRequestSetInformation((WDFREQUEST)Request, Completed);
    SpbRequestComplete(Request, Status);
}

static VOID
LsI2cSingle(WDFDEVICE Device, SPBTARGET Target, SPBREQUEST Request, size_t Length)
{
    UNREFERENCED_PARAMETER(Length);
    LsI2cSequence(Device, Target, Request, 1);
}

static NTSTATUS NTAPI
LsI2cAdd(WDFDRIVER Driver, PWDFDEVICE_INIT Init)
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
    Pnp.EvtDevicePrepareHardware = LsI2cPrepare;
    Pnp.EvtDeviceReleaseHardware = LsI2cRelease;
    WdfDeviceInitSetPnpPowerEventCallbacks(Init, &Pnp);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, LSI2C_CONTROLLER);
    Attributes.ExecutionLevel = WdfExecutionLevelPassive;
    Status = WdfDeviceCreate(&Init, &Attributes, &Device);
    if (!NT_SUCCESS(Status))
        return Status;
    SPB_CONTROLLER_CONFIG_INIT(&Config);
    Config.EvtSpbTargetConnect = LsI2cConnect;
    Config.EvtSpbIoSequence = LsI2cSequence;
    Config.EvtSpbIoRead = LsI2cSingle;
    Config.EvtSpbIoWrite = LsI2cSingle;
    return SpbDeviceInitialize(Device, &Config);
}

NTSTATUS NTAPI
DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG Config;

    WDF_DRIVER_CONFIG_INIT(&Config, LsI2cAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &Config, WDF_NO_HANDLE);
}
