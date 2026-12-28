/*
 * PROJECT:     LiberNT ACPI Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACPI operation region handlers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <oprghdlr.h>

#define NDEBUG
#include <debug.h>

#define ACPI_OPRG_TAG 'rOcA'

typedef struct _ACPI_OPREGION_REGISTRATION
{
    ULONG Signature;
    PDEVICE_OBJECT DeviceObject;
    ULONG SpaceId;
    ULONG AccessType;
    ULONG Flags;
    PACPI_OP_REGION_HANDLER Handler;
    PVOID Context;
} ACPI_OPREGION_REGISTRATION, *PACPI_OPREGION_REGISTRATION;

static
ACPI_STATUS
NTAPI
AcpiOpRegionNtStatusToAcpiStatus(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return AE_OK;

    switch (Status)
    {
        case STATUS_INSUFFICIENT_RESOURCES:
            return AE_NO_MEMORY;

        case STATUS_OBJECT_NAME_NOT_FOUND:
            return AE_NOT_FOUND;

        case STATUS_INVALID_PARAMETER:
            return AE_BAD_PARAMETER;

        default:
            return AE_ERROR;
    }
}

NTSTATUS
NTAPI
AcpiOpRegionAcpiStatusToNtStatus(
    _In_ ACPI_STATUS Status)
{
    if (ACPI_SUCCESS(Status))
    {
        return STATUS_SUCCESS;
    }

    switch (Status)
    {
        case AE_ALREADY_EXISTS:
            return STATUS_OBJECT_NAME_EXISTS;

        case AE_NO_MEMORY:
            return STATUS_INSUFFICIENT_RESOURCES;

        case AE_NOT_FOUND:
        case AE_NOT_EXIST:
            return STATUS_OBJECT_NAME_NOT_FOUND;

        case AE_BAD_PARAMETER:
            return STATUS_INVALID_PARAMETER;

        default:
            return STATUS_UNSUCCESSFUL;
    }
}

static
PACPI_OPREGION_REGISTRATION
NTAPI
AcpiOpRegionValidateRegistration(
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID OperationRegionObject)
{
    PACPI_OPREGION_REGISTRATION Registration;

    Registration = (PACPI_OPREGION_REGISTRATION)OperationRegionObject;
    if (!Registration || Registration->Signature != ACPI_OPRG_TAG)
        return NULL;

    if (DeviceObject && Registration->DeviceObject != DeviceObject)
        return NULL;

    return Registration;
}

static
ACPI_STATUS
ACPI_SYSTEM_XFACE
AcpiOpRegionSetupThunk(
    _In_ ACPI_HANDLE RegionHandle,
    _In_ UINT32 Function,
    _In_ PVOID HandlerContext,
    _Outptr_result_maybenull_ PVOID *RegionContext)
{
    PACPI_OPREGION_REGISTRATION Registration;

    Registration = (PACPI_OPREGION_REGISTRATION)HandlerContext;
    if (!AcpiOpRegionValidateRegistration(NULL, Registration) || !RegionContext)
        return AE_BAD_PARAMETER;

    *RegionContext = (Function == ACPI_REGION_ACTIVATE) ? RegionHandle : NULL;
    return AE_OK;
}

static
ACPI_STATUS
ACPI_SYSTEM_XFACE
AcpiOpRegionHandlerThunk(
    _In_ UINT32 Function,
    _In_ ACPI_PHYSICAL_ADDRESS Address,
    _In_ UINT32 BitWidth,
    _Inout_ UINT64 *Value,
    _In_ PVOID HandlerContext,
    _In_opt_ PVOID RegionContext)
{
    PACPI_OPREGION_REGISTRATION Registration;
    ULONG AccessMode;
    ULONG TransferSize;
    ULONGLONG TransferValue;
    NTSTATUS Status;

    Registration = (PACPI_OPREGION_REGISTRATION)HandlerContext;
    if (!AcpiOpRegionValidateRegistration(NULL, Registration) || !Value)
        return AE_BAD_PARAMETER;

    if (Address > MAXULONG || BitWidth == 0 || BitWidth > sizeof(ULONGLONG) * 8)
        return AE_BAD_PARAMETER;

    TransferSize = (BitWidth + 7) / 8;
    TransferValue = *Value;
    AccessMode = (Function == ACPI_WRITE) ? ACPI_OPREGION_WRITE : ACPI_OPREGION_READ;

    Status = Registration->Handler(AccessMode,
                                   RegionContext,
                                   (ULONG)Address,
                                   TransferSize,
                                   (PULONG)&TransferValue,
                                   (ULONG_PTR)Registration->Context,
                                   NULL,
                                   NULL);
    *Value = TransferValue;
    return AcpiOpRegionNtStatusToAcpiStatus(Status);
}

static
NTSTATUS
NTAPI
AcpiOpRegionGetDeviceData(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PPDO_DEVICE_DATA *DeviceData)
{
    PCOMMON_DEVICE_DATA CommonData;

    if (!DeviceObject || !DeviceObject->DeviceExtension || !DeviceData)
        return STATUS_INVALID_PARAMETER;

    CommonData = (PCOMMON_DEVICE_DATA)DeviceObject->DeviceExtension;
    if (CommonData->IsFDO)
        return STATUS_INVALID_DEVICE_REQUEST;

    *DeviceData = (PPDO_DEVICE_DATA)CommonData;
    if (!(*DeviceData)->AcpiHandle)
        return STATUS_INVALID_DEVICE_STATE;

    return STATUS_SUCCESS;
}

NTSTATUS
RegisterOpRegionHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG AccessType,
    _In_ ULONG RegionSpace,
    _In_ PACPI_OP_REGION_HANDLER Handler,
    _In_ PVOID Context,
    _In_ ULONG Flags,
    _Inout_ PVOID *OperationRegionObject)
{
    PPDO_DEVICE_DATA DeviceData;
    PACPI_OPREGION_REGISTRATION Registration = NULL;
    ACPI_STATUS AcpiStatus;
    NTSTATUS Status;
    UINT8 SpaceId;

    if (!Handler)
        return STATUS_INVALID_PARAMETER;

    Status = AcpiOpRegionGetDeviceData(DeviceObject, &DeviceData);
    if (!NT_SUCCESS(Status))
        return Status;

    switch (RegionSpace)
    {
        case ACPI_OPREGION_REGION_SPACE_MEMORY:
            SpaceId = ACPI_ADR_SPACE_SYSTEM_MEMORY;
            break;

        case ACPI_OPREGION_REGION_SPACE_IO:
            SpaceId = ACPI_ADR_SPACE_SYSTEM_IO;
            break;

        case ACPI_OPREGION_REGION_SPACE_PCI_CONFIG:
            SpaceId = ACPI_ADR_SPACE_PCI_CONFIG;
            break;

        case ACPI_OPREGION_REGION_SPACE_EC:
            SpaceId = ACPI_ADR_SPACE_EC;
            break;

        case ACPI_OPREGION_REGION_SPACE_SMB:
            SpaceId = ACPI_ADR_SPACE_SMBUS;
            break;

        default:
            return STATUS_INVALID_PARAMETER;
    }

    if (AccessType != ACPI_OPREGION_ACCESS_AS_RAW &&
        AccessType != ACPI_OPREGION_ACCESS_AS_COOKED)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Registration = ExAllocatePoolWithTag(NonPagedPool,
                                         sizeof(*Registration),
                                         ACPI_OPRG_TAG);
    if (!Registration)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Registration, sizeof(*Registration));
    Registration->Signature = ACPI_OPRG_TAG;
    Registration->DeviceObject = DeviceObject;
    Registration->SpaceId = SpaceId;
    Registration->AccessType = AccessType;
    Registration->Flags = Flags;
    Registration->Handler = Handler;
    Registration->Context = Context;

    AcpiStatus = AcpiInstallAddressSpaceHandler(DeviceData->AcpiHandle,
                                                SpaceId,
                                                AcpiOpRegionHandlerThunk,
                                                AcpiOpRegionSetupThunk,
                                                Registration);
    Status = AcpiOpRegionAcpiStatusToNtStatus(AcpiStatus);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Registration, ACPI_OPRG_TAG);
        return Status;
    }

    if (OperationRegionObject)
        *OperationRegionObject = Registration;

    return STATUS_SUCCESS;
}

NTSTATUS
DeRegisterOpRegionHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID OperationRegionObject)
{
    PPDO_DEVICE_DATA DeviceData;
    PACPI_OPREGION_REGISTRATION Registration;
    ACPI_STATUS AcpiStatus;
    NTSTATUS Status;

    Status = AcpiOpRegionGetDeviceData(DeviceObject, &DeviceData);
    if (!NT_SUCCESS(Status))
        return Status;

    Registration = AcpiOpRegionValidateRegistration(DeviceObject, OperationRegionObject);
    if (!Registration)
        return STATUS_INVALID_PARAMETER;

    AcpiStatus = AcpiRemoveAddressSpaceHandler(DeviceData->AcpiHandle,
                                               (UINT8)Registration->SpaceId,
                                               AcpiOpRegionHandlerThunk);
    Status = AcpiOpRegionAcpiStatusToNtStatus(AcpiStatus);
    if (NT_SUCCESS(Status))
    {
        Registration->Signature = 0;
        ExFreePoolWithTag(Registration, ACPI_OPRG_TAG);
    }

    return Status;
}

#define ACPI_GPIO_REGION_TAG 'pGcA'

/* ACPICA writes the Connection of the accessed field into the handler context, so it comes first */
typedef struct _ACPI_GPIO_REGION
{
    ACPI_CONNECTION_INFO Connection;
    ULONG Signature;
    PACPI_GPIO_REGION_ACCESS Access;
    PVOID AccessContext;
    EX_RUNDOWN_REF Rundown;
} ACPI_GPIO_REGION, *PACPI_GPIO_REGION;

static
ACPI_STATUS
ACPI_SYSTEM_XFACE
AcpiGpioRegionSetup(
    _In_ ACPI_HANDLE RegionHandle,
    _In_ UINT32 Function,
    _In_ PVOID HandlerContext,
    _Outptr_result_maybenull_ PVOID *RegionContext)
{
    PACPI_GPIO_REGION Region = HandlerContext;

    ASSERT(Region != NULL);
    ASSERT(Region->Signature == ACPI_GPIO_REGION_TAG);
    ASSERT(RegionContext != NULL);

    *RegionContext = (Function == ACPI_REGION_ACTIVATE) ? RegionHandle : NULL;
    return AE_OK;
}

static
ACPI_STATUS
ACPI_SYSTEM_XFACE
AcpiGpioRegionHandler(
    _In_ UINT32 Function,
    _In_ ACPI_PHYSICAL_ADDRESS Address,
    _In_ UINT32 BitWidth,
    _Inout_ UINT64 *Value,
    _In_ PVOID HandlerContext,
    _In_opt_ PVOID RegionContext)
{
    PACPI_GPIO_REGION Region = HandlerContext;
    ULONG64 Data;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(RegionContext);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Region != NULL);
    ASSERT(Region->Signature == ACPI_GPIO_REGION_TAG);
    ASSERT((Function == ACPI_READ) || (Function == ACPI_WRITE));

    /* Address is the index of the field's first pin in its Connection, BitWidth the number of pins */
    if ((Value == NULL) || (Region->Connection.Connection == NULL) || (Region->Connection.Length == 0) ||
        (BitWidth == 0) || (BitWidth > sizeof(ULONG64) * 8) || (Address > MAXULONG))
    {
        return AE_BAD_PARAMETER;
    }

    if (!ExAcquireRundownProtection(&Region->Rundown))
        return AE_NOT_EXIST;

    Data = (Function == ACPI_WRITE) ? *Value : 0;
    Status = Region->Access(Region->AccessContext,
                            (BOOLEAN)(Function == ACPI_WRITE),
                            Region->Connection.Connection,
                            Region->Connection.Length,
                            (ULONG)Address,
                            BitWidth,
                            &Data);
    ExReleaseRundownProtection(&Region->Rundown);

    if (NT_SUCCESS(Status) && (Function == ACPI_READ))
        *Value = Data;

    return AcpiOpRegionNtStatusToAcpiStatus(Status);
}

NTSTATUS
NTAPI
AcpiGpioRegionConnect(
    _In_ PVOID InterfaceContext,
    _In_ PACPI_GPIO_REGION_ACCESS Access,
    _In_ PVOID AccessContext)
{
    PPDO_DEVICE_DATA DeviceData;
    PACPI_GPIO_REGION Region;
    PVOID Previous;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Access == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = AcpiOpRegionGetDeviceData(InterfaceContext, &DeviceData);
    if (!NT_SUCCESS(Status))
        return Status;

    Region = ExAllocatePoolZero(NonPagedPool, sizeof(*Region), ACPI_GPIO_REGION_TAG);
    if (Region == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Region->Signature = ACPI_GPIO_REGION_TAG;
    Region->Access = Access;
    Region->AccessContext = AccessContext;
    ExInitializeRundownProtection(&Region->Rundown);

    Previous = InterlockedCompareExchangePointer(&DeviceData->GpioRegion, Region, NULL);
    if (Previous != NULL)
    {
        ExFreePoolWithTag(Region, ACPI_GPIO_REGION_TAG);
        return STATUS_INVALID_DEVICE_STATE;
    }

    /* Installing the handler runs _REG(GeneralPurposeIo, 1) for the controller's regions */
    Status = AcpiOpRegionAcpiStatusToNtStatus(AcpiInstallAddressSpaceHandler(DeviceData->AcpiHandle,
                                                                             ACPI_ADR_SPACE_GPIO,
                                                                             AcpiGpioRegionHandler,
                                                                             AcpiGpioRegionSetup,
                                                                             Region));
    if (!NT_SUCCESS(Status))
    {
        Previous = InterlockedExchangePointer(&DeviceData->GpioRegion, NULL);
        ASSERT(Previous == Region);
        ExFreePoolWithTag(Region, ACPI_GPIO_REGION_TAG);
        return Status;
    }

    AcpiGpioEventsConnect(DeviceData);

    /* Devices whose _DEP waited for this controller can be reported now */
    if (DeviceData->ParentFdo != NULL)
        Bus_InvalidateUnreportedRelations(DeviceData->ParentFdo->DeviceExtension);

    return STATUS_SUCCESS;
}

VOID
NTAPI
AcpiGpioRegionDisconnect(
    _In_ PVOID InterfaceContext)
{
    PPDO_DEVICE_DATA DeviceData;
    PACPI_GPIO_REGION Region;
    ACPI_STATUS AcpiStatus;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!NT_SUCCESS(AcpiOpRegionGetDeviceData(InterfaceContext, &DeviceData)))
        return;

    Region = InterlockedExchangePointer(&DeviceData->GpioRegion, NULL);
    if (Region == NULL)
        return;

    ASSERT(Region->Signature == ACPI_GPIO_REGION_TAG);

    AcpiGpioEventsDisconnect(DeviceData);

    /* Removing the handler runs _REG(GeneralPurposeIo, 0); an access already in the handler finishes first */
    AcpiStatus = AcpiRemoveAddressSpaceHandler(DeviceData->AcpiHandle, ACPI_ADR_SPACE_GPIO, AcpiGpioRegionHandler);
    ASSERT(ACPI_SUCCESS(AcpiStatus));
    ExWaitForRundownProtectionRelease(&Region->Rundown);

    Region->Signature = 0;
    ExFreePoolWithTag(Region, ACPI_GPIO_REGION_TAG);
}
