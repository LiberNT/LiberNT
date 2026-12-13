/*
 * PROJECT:     ReactOS Storport Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Miniport interface code
 * COPYRIGHT:   Copyright 2017 Eric Kohl (eric.kohl@reactos.org)
 */

/* INCLUDES *******************************************************************/

#include "precomp.h"

#define NDEBUG
#include <debug.h>


/* FUNCTIONS ******************************************************************/

static
NTSTATUS
InitializeConfiguration(
    _In_ PPORT_CONFIGURATION_INFORMATION PortConfig,
    _In_ PHW_INITIALIZATION_DATA InitData,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber)
{
    PCONFIGURATION_INFORMATION ConfigInfo;
    ULONG i;

    DPRINT("InitializeConfiguration(%p %p %lu %lu)\n",
            PortConfig, InitData, BusNumber, SlotNumber);

    /* Get the configurration information */
    ConfigInfo = IoGetConfigurationInformation();

    /* Initialize the port configuration */
    RtlZeroMemory(PortConfig,
                  sizeof(PORT_CONFIGURATION_INFORMATION));

    PortConfig->Length = sizeof(PORT_CONFIGURATION_INFORMATION);
    PortConfig->SystemIoBusNumber = BusNumber;
    PortConfig->SlotNumber = SlotNumber;
    PortConfig->AdapterInterfaceType = InitData->AdapterInterfaceType;

    PortConfig->MaximumTransferLength = SP_UNINITIALIZED_VALUE;
    PortConfig->DmaChannel = SP_UNINITIALIZED_VALUE;
    PortConfig->DmaPort = SP_UNINITIALIZED_VALUE;

    PortConfig->InterruptMode = LevelSensitive;

    PortConfig->Master = TRUE;
    PortConfig->AtdiskPrimaryClaimed = ConfigInfo->AtDiskPrimaryAddressClaimed;
    PortConfig->AtdiskSecondaryClaimed = ConfigInfo->AtDiskSecondaryAddressClaimed;
    PortConfig->Dma32BitAddresses = TRUE;
    PortConfig->DemandMode = FALSE;
    PortConfig->MapBuffers = InitData->MapBuffers;

    PortConfig->NeedPhysicalAddresses = TRUE;
    PortConfig->TaggedQueuing = TRUE;
    PortConfig->AutoRequestSense = TRUE;
    PortConfig->MultipleRequestPerLu = TRUE;
    PortConfig->ReceiveEvent = InitData->ReceiveEvent;
    PortConfig->RealModeInitialized = FALSE;
    PortConfig->BufferAccessScsiPortControlled = TRUE;
    PortConfig->MaximumNumberOfTargets = SCSI_MAXIMUM_TARGETS_PER_BUS;
    PortConfig->SrbType = (InitData->SrbTypeFlags & SRB_TYPE_FLAG_STORAGE_REQUEST_BLOCK) ? SRB_TYPE_STORAGE_REQUEST_BLOCK : SRB_TYPE_SCSI_REQUEST_BLOCK;
    PortConfig->AddressType = (InitData->AddressTypeFlags & ADDRESS_TYPE_FLAG_BTL8) ? STOR_ADDRESS_TYPE_BTL8 : STOR_ADDRESS_TYPE_UNKNOWN;

    PortConfig->SpecificLuExtensionSize = InitData->SpecificLuExtensionSize;
    PortConfig->SrbExtensionSize = InitData->SrbExtensionSize;
    PortConfig->MaximumNumberOfLogicalUnits = SCSI_MAXIMUM_LOGICAL_UNITS;
    PortConfig->WmiDataProvider = TRUE;

    /*
     * Win8+ miniports read these before deciding whether the adapter is
     * usable. Advertise 64-bit DMA and per-message interrupt synchronization
     * so message-signaled miniports such as stornvme can start.
     */
    PortConfig->Dma64BitAddresses = SCSI_DMA64_SYSTEM_SUPPORTED;
    PortConfig->DmaAddressWidth = 64;
    PortConfig->InterruptSynchronizationMode = InterruptSynchronizeAll;
    PortConfig->SynchronizationModel = StorSynchronizeFullDuplex;
    PortConfig->MaxNumberOfIO = SP_UNINITIALIZED_VALUE;

    PortConfig->NumberOfAccessRanges = InitData->NumberOfAccessRanges;
    DPRINT("NumberOfAccessRanges: %lu\n", PortConfig->NumberOfAccessRanges);
    if (PortConfig->NumberOfAccessRanges != 0)
    {
        PortConfig->AccessRanges = ExAllocatePoolWithTag(NonPagedPool,
                                                         PortConfig->NumberOfAccessRanges * sizeof(ACCESS_RANGE),
                                                         TAG_ACCRESS_RANGE);
        if (PortConfig->AccessRanges == NULL)
            return STATUS_NO_MEMORY;

        RtlZeroMemory(PortConfig->AccessRanges,
                      PortConfig->NumberOfAccessRanges * sizeof(ACCESS_RANGE));
    }

    for (i = 0; i < RTL_NUMBER_OF(PortConfig->InitiatorBusId); i++)
    {
        PortConfig->InitiatorBusId[i] = (CCHAR)SP_UNINITIALIZED_VALUE;
    }

    return STATUS_SUCCESS;
}


static
VOID
AssignResourcesToConfiguration(
    _In_ PPORT_CONFIGURATION_INFORMATION PortConfiguration,
    _In_ PCM_RESOURCE_LIST ResourceList,
    _In_ ULONG NumberOfAccessRanges)
{
    PCM_FULL_RESOURCE_DESCRIPTOR FullDescriptor;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptor;
    PCM_PARTIAL_RESOURCE_LIST PartialResourceList;
    PACCESS_RANGE AccessRange;
    INT i, j;
    ULONG RangeNumber = 0, Interrupt = 0, Dma = 0;

    DPRINT("AssignResourceToConfiguration(%p %p %lu)\n",
            PortConfiguration, ResourceList, NumberOfAccessRanges);

    FullDescriptor = &ResourceList->List[0];
    for (i = 0; i < ResourceList->Count; i++)
    {
        PartialResourceList = &FullDescriptor->PartialResourceList;

        for (j = 0; j < PartialResourceList->Count; j++)
        {
            PartialDescriptor = &PartialResourceList->PartialDescriptors[j];

            switch (PartialDescriptor->Type)
            {
                case CmResourceTypePort:
                    DPRINT("Port: 0x%I64x (0x%lx)\n",
                            PartialDescriptor->u.Port.Start.QuadPart,
                            PartialDescriptor->u.Port.Length);
                    if (RangeNumber < NumberOfAccessRanges)
                    {
                        AccessRange = &((*(PortConfiguration->AccessRanges))[RangeNumber]);
                        AccessRange->RangeStart = PartialDescriptor->u.Port.Start;
                        AccessRange->RangeLength = PartialDescriptor->u.Port.Length;
                        AccessRange->RangeInMemory = FALSE;
                        RangeNumber++;
                    }
                    break;

                case CmResourceTypeMemory:
                    DPRINT("Memory: 0x%I64x (0x%lx)\n",
                            PartialDescriptor->u.Memory.Start.QuadPart,
                            PartialDescriptor->u.Memory.Length);
                    if (RangeNumber < NumberOfAccessRanges)
                    {
                        AccessRange = &((*(PortConfiguration->AccessRanges))[RangeNumber]);
                        AccessRange->RangeStart = PartialDescriptor->u.Memory.Start;
                        AccessRange->RangeLength = PartialDescriptor->u.Memory.Length;
                        AccessRange->RangeInMemory = TRUE;
                        RangeNumber++;
                    }
                    break;

                case CmResourceTypeInterrupt:
                    DPRINT("Interrupt: Level %lu  Vector %lu\n",
                            PartialDescriptor->u.Interrupt.Level,
                            PartialDescriptor->u.Interrupt.Vector);
                    if (Interrupt == 0)
                    {
                        /* Copy interrupt data */
                        PortConfiguration->BusInterruptLevel = PartialDescriptor->u.Interrupt.Level;
                        PortConfiguration->BusInterruptVector = PartialDescriptor->u.Interrupt.Vector;

                        /* Set interrupt mode accordingly to the resource */
                        if (PartialDescriptor->Flags == CM_RESOURCE_INTERRUPT_LATCHED)
                        {
                            PortConfiguration->InterruptMode = Latched;
                        }
                        else if (PartialDescriptor->Flags == CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE)
                        {
                            PortConfiguration->InterruptMode = LevelSensitive;
                        }
                    }
                    else if (Interrupt == 1)
                    {
                        /* Copy interrupt data */
                        PortConfiguration->BusInterruptLevel2 = PartialDescriptor->u.Interrupt.Level;
                        PortConfiguration->BusInterruptVector2 = PartialDescriptor->u.Interrupt.Vector;

                        /* Set interrupt mode accordingly to the resource */
                        if (PartialDescriptor->Flags == CM_RESOURCE_INTERRUPT_LATCHED)
                        {
                            PortConfiguration->InterruptMode2 = Latched;
                        }
                        else if (PartialDescriptor->Flags == CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE)
                        {
                            PortConfiguration->InterruptMode2 = LevelSensitive;
                        }
                    }
                    Interrupt++;
                    break;

                case CmResourceTypeDma:
                    DPRINT1("Dma: Channel: %lu  Port: %lu\n",
                            PartialDescriptor->u.Dma.Channel,
                            PartialDescriptor->u.Dma.Port);
                    if (Dma == 0)
                    {
                        PortConfiguration->DmaChannel = PartialDescriptor->u.Dma.Channel;
                        PortConfiguration->DmaPort = PartialDescriptor->u.Dma.Port;

                        if (PartialDescriptor->Flags & CM_RESOURCE_DMA_8)
                            PortConfiguration->DmaWidth = Width8Bits;
                        else if ((PartialDescriptor->Flags & CM_RESOURCE_DMA_16) ||
                                 (PartialDescriptor->Flags & CM_RESOURCE_DMA_8_AND_16))
                            PortConfiguration->DmaWidth = Width16Bits;
                        else if (PartialDescriptor->Flags & CM_RESOURCE_DMA_32)
                            PortConfiguration->DmaWidth = Width32Bits;
                    }
                    else if (Dma == 1)
                    {
                        PortConfiguration->DmaChannel2 = PartialDescriptor->u.Dma.Channel;
                        PortConfiguration->DmaPort2 = PartialDescriptor->u.Dma.Port;

                        if (PartialDescriptor->Flags & CM_RESOURCE_DMA_8)
                            PortConfiguration->DmaWidth2 = Width8Bits;
                        else if ((PartialDescriptor->Flags & CM_RESOURCE_DMA_16) ||
                                 (PartialDescriptor->Flags & CM_RESOURCE_DMA_8_AND_16))
                            PortConfiguration->DmaWidth2 = Width16Bits;
                        else if (PartialDescriptor->Flags & CM_RESOURCE_DMA_32)
                            PortConfiguration->DmaWidth2 = Width32Bits;
                    }
                    Dma++;
                    break;

                default:
                    DPRINT("Other: %u\n", PartialDescriptor->Type);
                    break;
            }
        }

        /* Advance to next CM_FULL_RESOURCE_DESCRIPTOR block in memory. */
        FullDescriptor = (PCM_FULL_RESOURCE_DESCRIPTOR)(FullDescriptor->PartialResourceList.PartialDescriptors +
                                                        FullDescriptor->PartialResourceList.Count);
    }
}


NTSTATUS
MiniportInitialize(
    _In_ PMINIPORT Miniport,
    _In_ PFDO_DEVICE_EXTENSION DeviceExtension,
    _In_ PHW_INITIALIZATION_DATA InitData)
{
    PMINIPORT_DEVICE_EXTENSION MiniportExtension;
    ULONG Size;
    NTSTATUS Status;

    DPRINT("MiniportInitialize(%p %p %p)\n",
            Miniport, DeviceExtension, InitData);

    if (!Miniport->MiniportExtension)
    {
        Miniport->DeviceExtension = DeviceExtension;
        Miniport->InitData = InitData;

        /* Calculate the miniport device extension size */
        Size = sizeof(MINIPORT_DEVICE_EXTENSION) + Miniport->InitData->DeviceExtensionSize;

        /* Allocate and initialize the persistent miniport device extension */
        MiniportExtension = ExAllocatePoolWithTag(NonPagedPool, Size, TAG_MINIPORT_DATA);
        if (MiniportExtension == NULL)
            return STATUS_NO_MEMORY;

        RtlZeroMemory(MiniportExtension, Size);

        MiniportExtension->Miniport = Miniport;
        Miniport->MiniportExtension = MiniportExtension;

        /* Initialize the port configuration before resource filtering. */
        Status = InitializeConfiguration(&Miniport->PortConfig, InitData, DeviceExtension->BusNumber, DeviceExtension->SlotNumber);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    /* Assign the resources to the port configuration */
    if (DeviceExtension->AllocatedResources)
        AssignResourcesToConfiguration(&Miniport->PortConfig, DeviceExtension->AllocatedResources, InitData->NumberOfAccessRanges);

    return STATUS_SUCCESS;
}


NTSTATUS
MiniportAdapterControlPreFind(
    _In_ PMINIPORT Miniport,
    _Inout_ PIO_RESOURCE_REQUIREMENTS_LIST RequirementsList)
{
    PSCSI_SUPPORTED_CONTROL_TYPE_LIST SupportedTypes;
    STOR_FILTER_RESOURCE_REQUIREMENTS FilterRequirements;
    SCSI_ADAPTER_CONTROL_STATUS ControlStatus;
    ULONG SupportedTypesSize;
    PBOOLEAN SupportedList;

    if (!(Miniport->InitData->FeatureSupport & STOR_FEATURE_ADAPTER_CONTROL_PRE_FINDADAPTER) || !Miniport->InitData->HwAdapterControl)
        return STATUS_SUCCESS;

    SupportedTypesSize = FIELD_OFFSET(SCSI_SUPPORTED_CONTROL_TYPE_LIST, SupportedTypeList) + ScsiAdapterControlMax * sizeof(BOOLEAN);
    SupportedTypes = ExAllocatePoolWithTag(NonPagedPool, SupportedTypesSize, TAG_MINIPORT_DATA);
    if (!SupportedTypes)
        return STATUS_NO_MEMORY;

    RtlZeroMemory(SupportedTypes, SupportedTypesSize);
    SupportedTypes->MaxControlType = ScsiAdapterControlMax;
    SupportedList = SupportedTypes->SupportedTypeList;
    ControlStatus = Miniport->InitData->HwAdapterControl(&Miniport->MiniportExtension->HwDeviceExtension, ScsiQuerySupportedControlTypes, SupportedTypes);
    if (ControlStatus == ScsiAdapterControlSuccess && SupportedList[ScsiAdapterFilterResourceRequirements])
    {
        FilterRequirements.Version = STOR_FILTER_RESOURCE_REQUIREMENTS_V1;
        FilterRequirements.Size = sizeof(FilterRequirements);
        FilterRequirements.IoResourceRequirementsList = RequirementsList;
        ControlStatus = Miniport->InitData->HwAdapterControl(&Miniport->MiniportExtension->HwDeviceExtension, ScsiAdapterFilterResourceRequirements, &FilterRequirements);
    }
    ExFreePoolWithTag(SupportedTypes, TAG_MINIPORT_DATA);

    return (ControlStatus == ScsiAdapterControlSuccess) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}


NTSTATUS
MiniportFindAdapter(
    _In_ PMINIPORT Miniport)
{
    BOOLEAN Reserved = FALSE;
    ULONG Result;
    NTSTATUS Status;

    DPRINT("MiniportFindAdapter(%p)\n", Miniport);

    /* Call the miniport HwFindAdapter routine */
    Miniport->DeviceExtension->AdapterBusType = BusTypeUnknown;
    Miniport->DeviceExtension->InFindAdapter = TRUE;
    Result = ((PHW_FIND_ADAPTER)Miniport->InitData->HwFindAdapter)(&Miniport->MiniportExtension->HwDeviceExtension,
                                               NULL,
                                               NULL,
                                               NULL,
                                               &Miniport->PortConfig,
                                               &Reserved);
    Miniport->DeviceExtension->InFindAdapter = FALSE;
    DPRINT("HwFindAdapter() returned %lu\n", Result);

    /* Convert the result to a status code */
    switch (Result)
    {
        case SP_RETURN_NOT_FOUND:
            DPRINT1("SP_RETURN_NOT_FOUND\n");
            Status = STATUS_NOT_FOUND;
            break;

        case SP_RETURN_FOUND:
            DPRINT("SP_RETURN_FOUND\n");
            Status = STATUS_SUCCESS;
            break;

        case SP_RETURN_ERROR:
            DPRINT1("SP_RETURN_ERROR\n");
            Status = STATUS_ADAPTER_HARDWARE_ERROR;
            break;

        case SP_RETURN_BAD_CONFIG:
            DPRINT1("SP_RETURN_BAD_CONFIG\n");
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;

        default:
            DPRINT1("Unknown result: %lu\n", Result);
            Status = STATUS_INTERNAL_ERROR;
            break;
    }

    return Status;
}


NTSTATUS
MiniportHwInitialize(
    _In_ PMINIPORT Miniport)
{
    BOOLEAN Result;

    DPRINT("MiniportHwInitialize(%p)\n", Miniport);

    /* Call the miniport HwInitialize routine */
    Result = Miniport->InitData->HwInitialize(&Miniport->MiniportExtension->HwDeviceExtension);
    DPRINT("HwInitialize() returned %u\n", Result);

    return Result ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}


VOID
MiniportQuerySupportedControlTypes(
    _In_ PMINIPORT Miniport)
{
    ULONG Buffer[(FIELD_OFFSET(SCSI_SUPPORTED_CONTROL_TYPE_LIST, SupportedTypeList) +
                  ScsiAdapterQueryFruId * sizeof(BOOLEAN) + sizeof(ULONG) - 1) / sizeof(ULONG)];
    PSCSI_SUPPORTED_CONTROL_TYPE_LIST List = (PSCSI_SUPPORTED_CONTROL_TYPE_LIST)Buffer;
    ULONG Type;

    Miniport->SupportedControlTypes = 0;
    if (Miniport->InitData->HwAdapterControl == NULL)
        return;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    List->MaxControlType = ScsiAdapterQueryFruId;
    if (Miniport->InitData->HwAdapterControl(&Miniport->MiniportExtension->HwDeviceExtension,
                                             ScsiQuerySupportedControlTypes,
                                             List) != ScsiAdapterControlSuccess)
        return;

    for (Type = 0; Type < ScsiAdapterQueryFruId; Type++)
    {
        if (List->SupportedTypeList[Type])
            Miniport->SupportedControlTypes |= 1UL << Type;
    }
}

SCSI_ADAPTER_CONTROL_STATUS
MiniportAdapterControl(
    _In_ PMINIPORT Miniport,
    _In_ SCSI_ADAPTER_CONTROL_TYPE ControlType,
    _In_opt_ PVOID Parameters)
{
    if ((Miniport->MiniportExtension == NULL) ||
        (Miniport->InitData == NULL) ||
        (Miniport->InitData->HwAdapterControl == NULL) ||
        (ControlType >= ScsiAdapterQueryFruId) ||
        !(Miniport->SupportedControlTypes & (1UL << ControlType)))
        return ScsiAdapterControlUnsuccessful;

    return Miniport->InitData->HwAdapterControl(&Miniport->MiniportExtension->HwDeviceExtension,
                                                ControlType,
                                                Parameters);
}

VOID
MiniportQuerySupportedUnitControlTypes(
    _In_ PMINIPORT Miniport)
{
    ULONG Buffer[(FIELD_OFFSET(SCSI_SUPPORTED_CONTROL_TYPE_LIST, SupportedTypeList) +
                  ScsiUnitControlMax * sizeof(BOOLEAN) + sizeof(ULONG) - 1) / sizeof(ULONG)];
    PSCSI_SUPPORTED_CONTROL_TYPE_LIST List = (PSCSI_SUPPORTED_CONTROL_TYPE_LIST)Buffer;
    ULONG Type;

    Miniport->SupportedUnitControlTypes = 0;
    if (Miniport->InitData->HwUnitControl == NULL)
        return;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    List->MaxControlType = ScsiUnitControlMax;
    if (Miniport->InitData->HwUnitControl(&Miniport->MiniportExtension->HwDeviceExtension,
                                          ScsiQuerySupportedUnitControlTypes,
                                          List) != ScsiUnitControlSuccess)
        return;

    for (Type = 0; Type < ScsiUnitControlMax; Type++)
    {
        if (List->SupportedTypeList[Type])
            Miniport->SupportedUnitControlTypes |= 1UL << Type;
    }
}

SCSI_UNIT_CONTROL_STATUS
MiniportUnitControl(
    _In_ PMINIPORT Miniport,
    _In_ SCSI_UNIT_CONTROL_TYPE ControlType,
    _In_opt_ PVOID Parameters)
{
    if ((Miniport->MiniportExtension == NULL) ||
        (Miniport->InitData == NULL) ||
        (Miniport->InitData->HwUnitControl == NULL) ||
        (ControlType >= ScsiUnitControlMax) ||
        !(Miniport->SupportedUnitControlTypes & (1UL << ControlType)))
        return ScsiUnitControlUnsuccessful;

    return Miniport->InitData->HwUnitControl(&Miniport->MiniportExtension->HwDeviceExtension,
                                             ControlType,
                                             Parameters);
}

BOOLEAN
MiniportHwMSInterrupt(
    _In_ PMINIPORT Miniport,
    _In_ ULONG MessageId)
{
    return Miniport->PortConfig.HwMSInterruptRoutine(&Miniport->MiniportExtension->HwDeviceExtension, MessageId);
}

BOOLEAN
MiniportHwInterrupt(
    _In_ PMINIPORT Miniport)
{
    BOOLEAN Result;

    DPRINT("MiniportHwInterrupt(%p)\n", Miniport);

    Result = Miniport->InitData->HwInterrupt(&Miniport->MiniportExtension->HwDeviceExtension);
    DPRINT("HwInterrupt() returned %u\n", Result);

    return Result;
}


BOOLEAN
MiniportBuildIo(
    _In_ PMINIPORT Miniport,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    BOOLEAN Result;

    if (Miniport->InitData->HwBuildIo == NULL)
        return TRUE;

    DPRINT("StorPort: HwBuildIo request %p function 0x%02x length %u status 0x%02x\n", Srb, Srb->Function, Srb->Length, Srb->SrbStatus);
    Result = Miniport->InitData->HwBuildIo(&Miniport->MiniportExtension->HwDeviceExtension, Srb);
    DPRINT("StorPort: HwBuildIo returned %u\n", Result);
    return Result;
}


BOOLEAN
MiniportStartIo(
    _In_ PMINIPORT Miniport,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    STOR_LOCK_HANDLE LockHandle;
    STOR_LOCK_HANDLE InterruptLockHandle;
    BOOLEAN Serialize;
    BOOLEAN HalfDuplex;
    BOOLEAN Result;

    DPRINT("StorPort: HwStartIo request %p function 0x%02x length %u status 0x%02x\n", Srb, Srb->Function, Srb->Length, Srb->SrbStatus);

    if (Miniport->DeviceExtension->DumpMode)
        return Miniport->InitData->HwStartIo(&Miniport->MiniportExtension->HwDeviceExtension, Srb);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    Serialize = PortStartIoSerialized(Miniport->DeviceExtension);
    if (Serialize)
        PortAcquireSpinLock(Miniport->DeviceExtension, StartIoLock, NULL, &LockHandle);
    else
        ExAcquireSpinLockSharedAtDpcLevel(&Miniport->DeviceExtension->ChannelLock);
    PortFdoStartRequestIo(Miniport->DeviceExtension, Srb);
    HalfDuplex = Serialize && PortHalfDuplex(Miniport->DeviceExtension);
    if (HalfDuplex)
        PortAcquireSpinLock(Miniport->DeviceExtension, InterruptLock, NULL, &InterruptLockHandle);
    Result = Miniport->InitData->HwStartIo(&Miniport->MiniportExtension->HwDeviceExtension, Srb);
    if (HalfDuplex)
        PortReleaseSpinLock(Miniport->DeviceExtension, &InterruptLockHandle);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (Serialize)
        PortReleaseSpinLock(Miniport->DeviceExtension, &LockHandle);
    else
        ExReleaseSpinLockSharedFromDpcLevel(&Miniport->DeviceExtension->ChannelLock);
    DPRINT("StorPort: HwStartIo returned %u, status 0x%02x\n", Result, Srb->SrbStatus);

    return Result;
}

/* EOF */
