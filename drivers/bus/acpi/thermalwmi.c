/*
 * PROJECT:     LiberNT ACPI bus driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACPI thermal-zone WMI data blocks
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#include "precomp.h"

#include <poclass.h>
#include <initguid.h>
#include <wmistr.h>
#include <wmidata.h>
#include <libernt/drivers/acpi/acpithermal.h>

#define NDEBUG
#include <debug.h>


static WMIGUIDREGINFO AcpiThermalWmiGuidList[] =
{
    { &MSAcpi_ThermalZoneTemperature_GUID, 1, 0 }
};

static NTSTATUS NTAPI AcpiThermalQueryWmiRegInfo(
    PDEVICE_OBJECT DeviceObject,
    PULONG RegFlags,
    PUNICODE_STRING InstanceName,
    PUNICODE_STRING *RegistryPath,
    PUNICODE_STRING MofResourceName,
    PDEVICE_OBJECT *Pdo)
{
    PPDO_DEVICE_DATA DeviceData = DeviceObject->DeviceExtension;

    UNREFERENCED_PARAMETER(InstanceName);
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(MofResourceName);

    *RegFlags = WMIREG_FLAG_INSTANCE_PDO;
    *Pdo = DeviceData->Common.Self;

    return STATUS_SUCCESS;
}

static ULONG AcpiThermalWmiTemperatureValue(ULONG Value)
{
    return Value == MAXULONG ? 0 : Value;
}

static NTSTATUS NTAPI AcpiThermalQueryWmiDataBlock(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp,
    ULONG GuidIndex,
    ULONG InstanceIndex,
    ULONG InstanceCount,
    PULONG InstanceLengthArray,
    ULONG BufferAvail,
    PUCHAR Buffer)
{
    PPDO_DEVICE_DATA DeviceData = DeviceObject->DeviceExtension;
    ACPI_THERMAL_INFORMATION_EX Information;
    PMSAcpi_ThermalZoneTemperature Temperature;
    NTSTATUS Status;
    ULONG Index;
    ULONG Size = sizeof(MSAcpi_ThermalZoneTemperature);

    if (GuidIndex != 0)
    {
        Status = STATUS_WMI_GUID_NOT_FOUND;
        goto Complete;
    }

    if (InstanceIndex != 0 || InstanceCount != 1)
    {
        Status = STATUS_WMI_INSTANCE_NOT_FOUND;
        goto Complete;
    }

    if (InstanceLengthArray == NULL || BufferAvail < Size || Buffer == NULL)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
        goto Complete;
    }

    Status = AcpiThermalBuildInformation(DeviceData, &Information);
    if (!NT_SUCCESS(Status))
        goto Complete;

    Temperature = (PMSAcpi_ThermalZoneTemperature)Buffer;
    Temperature->ThermalStamp = Information.ThermalStamp;
    Temperature->ThermalConstant1 = Information.ThermalConstant1;
    Temperature->ThermalConstant2 = Information.ThermalConstant2;
    Temperature->Reserved = 0;
    Temperature->SamplingPeriod = Information.SamplingPeriod;
    Temperature->CurrentTemperature = Information.CurrentTemperature;
    Temperature->PassiveTripPoint = AcpiThermalWmiTemperatureValue(Information.PassiveTripPoint);
    Temperature->CriticalTripPoint = AcpiThermalWmiTemperatureValue(Information.CriticalTripPoint);
    Temperature->ActiveTripPointCount = Information.ActiveTripPointCount;

    for (Index = 0; Index < RTL_NUMBER_OF(Temperature->ActiveTripPoint); Index++)
    {
        Temperature->ActiveTripPoint[Index] = Index < MAX_ACTIVE_COOLING_LEVELS ?
            AcpiThermalWmiTemperatureValue(Information.ActiveTripPoint[Index]) : 0;
    }

    InstanceLengthArray[0] = Size;

Complete:
    return WmiCompleteRequest(DeviceObject, Irp, Status, Size, IO_NO_INCREMENT);
}

NTSTATUS AcpiThermalWmiRegister(PPDO_DEVICE_DATA DeviceData)
{
    NTSTATUS Status;

    if (!DeviceData->AcpiHandle ||
        !AcpiHardwareIdContains(DeviceData, L"ThermalZone") ||
        DeviceData->ThermalWmiRegistered)
    {
        return STATUS_SUCCESS;
    }

    DeviceData->ThermalWmiLibInfo.GuidCount = RTL_NUMBER_OF(AcpiThermalWmiGuidList);
    DeviceData->ThermalWmiLibInfo.GuidList = AcpiThermalWmiGuidList;
    DeviceData->ThermalWmiLibInfo.QueryWmiRegInfo = AcpiThermalQueryWmiRegInfo;
    DeviceData->ThermalWmiLibInfo.QueryWmiDataBlock = AcpiThermalQueryWmiDataBlock;
    DeviceData->ThermalWmiLibInfo.SetWmiDataBlock = NULL;
    DeviceData->ThermalWmiLibInfo.SetWmiDataItem = NULL;
    DeviceData->ThermalWmiLibInfo.ExecuteWmiMethod = NULL;
    DeviceData->ThermalWmiLibInfo.WmiFunctionControl = NULL;

    Status = IoWMIRegistrationControl(DeviceData->Common.Self, WMIREG_ACTION_REGISTER);
    if (NT_SUCCESS(Status))
        DeviceData->ThermalWmiRegistered = TRUE;

    return Status;
}

VOID AcpiThermalWmiUnregister(PPDO_DEVICE_DATA DeviceData)
{
    NTSTATUS Status;

    if (!DeviceData->ThermalWmiRegistered)
        return;

    Status = IoWMIRegistrationControl(DeviceData->Common.Self, WMIREG_ACTION_DEREGISTER);
    if (NT_SUCCESS(Status))
        DeviceData->ThermalWmiRegistered = FALSE;
    else
        DPRINT1("ACPI: Failed to deregister thermal WMI: 0x%lx\n", Status);
}

NTSTATUS AcpiThermalWmi(PPDO_DEVICE_DATA DeviceData, PIRP Irp)
{
    SYSCTL_IRP_DISPOSITION Disposition;
    NTSTATUS Status;

    Status = WmiSystemControl(&DeviceData->ThermalWmiLibInfo,
                              DeviceData->Common.Self,
                              Irp,
                              &Disposition);
    switch (Disposition)
    {
        case IrpProcessed:
            break;

        case IrpNotCompleted:
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            break;

        case IrpForward:
        case IrpNotWmi:
        default:
            Status = STATUS_NOT_SUPPORTED;
            Irp->IoStatus.Status = Status;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            break;
    }

    return Status;
}
