/*
 * PROJECT:     LiberNT Storport NVMe miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Adapter discovery, resources and Storport entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "stornvme.h"

/*
 * Firmware or the bus driver can leave MSI/MSI-X armed before any interrupt
 * is connected; the controller then fires messages into an unregistered
 * vector during the polled bring-up. Mask message generation at the device
 * until the service routines are live.
 */
VOID
NvmeMaskDeviceInterrupts(_In_ PNVME_DEVICE_EXTENSION Device, _In_ BOOLEAN Mask)
{
    UCHAR Config[256];
    ULONG CapOffset;
    ULONG Guard;

    if (Device->Transport)
        return;
    if (StorPortGetBusData(Device, PCIConfiguration, Device->SystemIoBusNumber,
                           Device->SlotNumber, Config, sizeof(Config)) < 64)
        return;
    if ((Config[0x06] & 0x10) == 0)
        return;

    CapOffset = Config[0x34] & 0xFC;
    for (Guard = 0; CapOffset >= 0x40 && CapOffset <= 0xFC - 4 && Guard < 48; Guard++)
    {
        UCHAR CapId = Config[CapOffset];
        USHORT MessageControl = (USHORT)(Config[CapOffset + 2] | (Config[CapOffset + 3] << 8));

        if (CapId == 0x05 && (MessageControl & 0x0100))
        {
            ULONG MaskBits = Mask ? 0xFFFFFFFF : 0;
            ULONG MaskOffset = CapOffset + ((MessageControl & 0x0080) ? 0x10 : 0x0C);

            if (MaskOffset <= sizeof(Config) - sizeof(MaskBits))
                StorPortSetBusDataByOffset(Device, PCIConfiguration, Device->SystemIoBusNumber, Device->SlotNumber, &MaskBits, MaskOffset, sizeof(MaskBits));
        }
        else if (CapId == 0x11)
        {
            USHORT NewControl = Mask ? (MessageControl | 0x4000) : (MessageControl & ~0x4000);

            if (NewControl != MessageControl)
            {
                StorPortSetBusDataByOffset(Device, PCIConfiguration, Device->SystemIoBusNumber,
                                           Device->SlotNumber, &NewControl, CapOffset + 2, sizeof(NewControl));
            }
        }
        CapOffset = Config[CapOffset + 1] & 0xFC;
    }
}

static
VOID
NvmeReportPcieLink(_In_ PNVME_DEVICE_EXTENSION Device)
{
    UCHAR Config[256];
    ULONG CapOffset;
    ULONG Guard;

    if (StorPortGetBusData(Device, PCIConfiguration, Device->SystemIoBusNumber,
                           Device->SlotNumber, Config, sizeof(Config)) < 64 ||
        (Config[0x06] & 0x10) == 0)
    {
        return;
    }
    CapOffset = Config[0x34] & 0xFC;
    for (Guard = 0; CapOffset >= 0x40 && CapOffset <= 0xFC - 4 && Guard < 48; Guard++)
    {
        if (Config[CapOffset] == 0x10 && CapOffset <= sizeof(Config) - 0x14)
        {
            USHORT LinkStatus = (USHORT)(Config[CapOffset + 0x12] | (Config[CapOffset + 0x13] << 8));

            DPRINT1("stornvme: PCIe link x%u Gen%u\n", (LinkStatus >> 4) & 0x3F, LinkStatus & 0xF);
            return;
        }
        CapOffset = Config[CapOffset + 1] & 0xFC;
    }
}

typedef struct _NVME_PCI_QUIRK
{
    USHORT VendorId;
    USHORT DeviceId;
    ULONG Quirks;
} NVME_PCI_QUIRK;

static const NVME_PCI_QUIRK NvmePciQuirks[] =
{
    /* Apple T2 storage controller: its function class is 01/80/02, not NVMe's 01/08/02. */
    { 0x106B, 0x2005, NVME_QUIRK_SINGLE_VECTOR | NVME_QUIRK_128_BYTE_IO_SQES |
                      NVME_QUIRK_SHARED_COMMAND_IDS | NVME_QUIRK_IDENTIFY_CNS_LIMITED },
};

static
ULONG
NvmeQueryPciQuirks(_In_ PNVME_DEVICE_EXTENSION Device)
{
    USHORT Ids[2];
    ULONG Index;

    if (StorPortGetBusData(Device, PCIConfiguration, Device->SystemIoBusNumber,
                           Device->SlotNumber, Ids, sizeof(Ids)) < sizeof(Ids))
    {
        return 0;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(NvmePciQuirks); Index++)
    {
        if (NvmePciQuirks[Index].VendorId == Ids[0] && NvmePciQuirks[Index].DeviceId == Ids[1])
        {
            DPRINT1("stornvme: controller %04x:%04x needs quirks 0x%lx\n", Ids[0], Ids[1], NvmePciQuirks[Index].Quirks);
            return NvmePciQuirks[Index].Quirks;
        }
    }
    return 0;
}

static
ULONG
NTAPI
NvmeFindAdapter(_In_ PVOID DeviceExtension,
                _In_ PVOID HwContext,
                _In_ PVOID BusInformation,
                _In_ PCHAR ArgumentString,
                _Inout_ PPORT_CONFIGURATION_INFORMATION ConfigInfo,
                _Out_ PBOOLEAN Again)
{
    PNVME_DEVICE_EXTENSION Device = (PNVME_DEVICE_EXTENSION)DeviceExtension;
    PACCESS_RANGE AccessRange;
    STOR_PHYSICAL_ADDRESS Physical;
    PUCHAR Uncached;
    ULONG UncachedSize;
    ULONG CapLow;
    ULONG CapHigh;
    ULONG QueueCapacity;
    ULONG IoEntries;
    ULONG IoSqEntryShift;
    ULONG IoCommandIdBase;
    ULONG SqBytes;
    ULONG CqBytes;
    ULONG Processors;
    ULONG Length;
    ULONG Offset;
    ULONG Index;

    UNREFERENCED_PARAMETER(HwContext);
    UNREFERENCED_PARAMETER(BusInformation);
    UNREFERENCED_PARAMETER(ArgumentString);

    *Again = FALSE;

    AccessRange = &(*ConfigInfo->AccessRanges)[0];
    if (AccessRange->RangeLength == 0 || !AccessRange->RangeInMemory)
        return SP_RETURN_NOT_FOUND;

    Device->SystemIoBusNumber = ConfigInfo->SystemIoBusNumber;
    Device->SlotNumber = ConfigInfo->SlotNumber;
    NvmeMaskDeviceInterrupts(Device, TRUE);
    NvmeReportPcieLink(Device);
    Device->Quirks = NvmeQueryPciQuirks(Device);
    Device->IdentifyCnsLimited = (Device->Quirks & NVME_QUIRK_IDENTIFY_CNS_LIMITED) != 0;

    Device->Bar0 = (PUCHAR)StorPortGetDeviceBase(Device,
                                                 ConfigInfo->AdapterInterfaceType,
                                                 ConfigInfo->SystemIoBusNumber,
                                                 AccessRange->RangeStart,
                                                 AccessRange->RangeLength,
                                                 FALSE);
    if (Device->Bar0 == NULL)
        return SP_RETURN_ERROR;

    CapLow = NvmeReadRegister(Device, NVME_REG_CAP);
    CapHigh = NvmeReadRegister(Device, NVME_REG_CAP + 4);
    Device->Version = NvmeReadRegister(Device, NVME_REG_VS);
    Device->DoorbellStride = 4 << NVME_CAP_HIGH_DSTRD(CapHigh);
    if ((NVME_CAP_HIGH_CSS(CapHigh) & 1) == 0 ||
        NVME_CAP_HIGH_MPSMIN(CapHigh) > PAGE_SHIFT - 12 ||
        NVME_CAP_HIGH_MPSMAX(CapHigh) < PAGE_SHIFT - 12)
    {
        DPRINT1("stornvme: controller does not support the NVM command set with %lu-byte pages\n", PAGE_SIZE);
        return SP_RETURN_ERROR;
    }

    /* CAP.TO is in 500 ms units; keep a floor for controllers reporting 0. */
    Device->TimeoutMilliseconds = NVME_CAP_LOW_TO(CapLow) * 500;
    if (Device->TimeoutMilliseconds < 1000)
        Device->TimeoutMilliseconds = 1000;
    if (Device->TimeoutMilliseconds > 30000)
        Device->TimeoutMilliseconds = 30000;

    QueueCapacity = NVME_CAP_LOW_MQES(CapLow) + 1;
    if (QueueCapacity < 2)
    {
        DPRINT1("stornvme: controller queue capacity is too small\n");
        return SP_RETURN_ERROR;
    }
    IoEntries = min(NVME_IO_QUEUE_ENTRIES, QueueCapacity);
    IoSqEntryShift = (Device->Quirks & NVME_QUIRK_128_BYTE_IO_SQES) ? NVME_SQES_128_BYTES : NVME_SQES_STANDARD;
    IoCommandIdBase = 0;
    if (Device->Quirks & NVME_QUIRK_SHARED_COMMAND_IDS)
    {
        /* Identifiers stay unique across the admin queue and the one I/O queue, below the I/O queue size. */
        IoCommandIdBase = NVME_ADMIN_QUEUE_ENTRIES;
        IoEntries = max(IoEntries, IoCommandIdBase + 2);
    }
    ASSERT(IoEntries <= NVME_IO_QUEUE_ENTRIES);
    ASSERT(IoCommandIdBase + 1 < IoEntries);
    Device->MaxQueueEntries = IoEntries;

    /* One I/O queue pair per processor, bounded by the doorbell window. */
    Processors = KeQueryActiveProcessorCount(NULL);
    if (Processors == 0)
        Processors = 1;
    Device->IoQueueCount = min(Processors, NVME_MAX_IO_QUEUES);
    if (Device->Quirks & NVME_QUIRK_SHARED_COMMAND_IDS)
        Device->IoQueueCount = 1;
    while (Device->IoQueueCount > 1 &&
           AccessRange->RangeLength < NVME_CQ_DOORBELL(Device->DoorbellStride, Device->IoQueueCount) + sizeof(ULONG))
    {
        Device->IoQueueCount--;
    }
    if (AccessRange->RangeLength < NVME_CQ_DOORBELL(Device->DoorbellStride, 1) + sizeof(ULONG))
    {
        DPRINT1("stornvme: BAR0 is too small for queue doorbells\n");
        return SP_RETURN_ERROR;
    }

    SqBytes = (ULONG)ROUND_TO_PAGES(IoEntries << IoSqEntryShift);
    CqBytes = (ULONG)ROUND_TO_PAGES(IoEntries * sizeof(NVME_COMPLETION));
    UncachedSize = PAGE_SIZE +                                  /* admin SQ */
                   PAGE_SIZE +                                  /* admin CQ */
                   Device->IoQueueCount * (SqBytes + CqBytes) +
                   PAGE_SIZE +                                  /* identify/scratch */
                   PAGE_SIZE;                                   /* SMART log */
    ConfigInfo->ScatterGather = TRUE;
    ConfigInfo->Master = TRUE;
    if (ConfigInfo->Dma64BitAddresses & SCSI_DMA64_SYSTEM_SUPPORTED)
        ConfigInfo->Dma64BitAddresses = SCSI_DMA64_MINIPORT_FULL64BIT_NO_BOUNDARY_REQ_SUPPORTED;
    Uncached = (PUCHAR)StorPortGetUncachedExtension(Device, ConfigInfo, UncachedSize);
    if (Uncached == NULL)
        return SP_RETURN_ERROR;
    RtlZeroMemory(Uncached, UncachedSize);
    Device->UncachedBase = Uncached;
    Device->UncachedSize = UncachedSize;
    Physical = StorPortGetPhysicalAddress(Device, NULL, Uncached, &Length);
    Device->UncachedPhysical = (ULONGLONG)Physical.QuadPart;
    if (Device->UncachedPhysical == 0 || (Device->UncachedPhysical & (PAGE_SIZE - 1)) != 0)
        return SP_RETURN_ERROR;

    Offset = 0;
    Device->AdminQueue.Sq = (PNVME_COMMAND)(Uncached + Offset);
    Device->AdminQueue.SqPhysical = Device->UncachedPhysical + Offset;
    Offset += PAGE_SIZE;
    Device->AdminQueue.Cq = (PNVME_COMPLETION)(Uncached + Offset);
    Device->AdminQueue.CqPhysical = Device->UncachedPhysical + Offset;
    Offset += PAGE_SIZE;
    for (Index = 0; Index < Device->IoQueueCount; Index++)
    {
        PNVME_QUEUE Queue = &Device->IoQueues[Index];

        Queue->Sq = (PNVME_COMMAND)(Uncached + Offset);
        Queue->SqPhysical = Device->UncachedPhysical + Offset;
        Offset += SqBytes;
        Queue->Cq = (PNVME_COMPLETION)(Uncached + Offset);
        Queue->CqPhysical = Device->UncachedPhysical + Offset;
        Offset += CqBytes;
        Queue->Entries = IoEntries;
        Queue->SqEntryShift = IoSqEntryShift;
        Queue->CommandIdBase = IoCommandIdBase;
    }
    Device->IdentifyBuffer = Uncached + Offset;
    Device->IdentifyPhysical = Device->UncachedPhysical + Offset;
    Offset += PAGE_SIZE;
    Device->SmartLog = (PNVME_SMART_LOG)(Uncached + Offset);
    Device->SmartLogPhysical = Device->UncachedPhysical + Offset;

    Device->AdminQueue.QueueId = 0;
    Device->AdminQueue.Vector = 0;
    Device->AdminQueue.Entries = min(NVME_ADMIN_QUEUE_ENTRIES, QueueCapacity);
    Device->AdminQueue.SqEntryShift = NVME_SQES_STANDARD;
    Device->AdminQueue.CommandIdBase = 0;
    ASSERT(IoCommandIdBase == 0 || Device->AdminQueue.Entries <= IoCommandIdBase);
    Device->AdminQueue.Phase = 1;
    Device->AdminQueue.SqDoorbell = NVME_SQ_DOORBELL(Device->DoorbellStride, 0);
    Device->AdminQueue.CqDoorbell = NVME_CQ_DOORBELL(Device->DoorbellStride, 0);

    if (!NvmeStartController(Device, TRUE))
        return SP_RETURN_ERROR;

    ConfigInfo->MaximumTransferLength = Device->MaximumTransferLength;
    ConfigInfo->NumberOfPhysicalBreaks = ((Device->MaximumTransferLength + PAGE_SIZE - 1) / PAGE_SIZE) + 1;
    ConfigInfo->AlignmentMask = 0x3;
    ConfigInfo->CachesData = Device->VolatileWriteCache;
    ConfigInfo->MaximumNumberOfTargets = 1;
    ConfigInfo->MaximumNumberOfLogicalUnits = NVME_MAX_NAMESPACES;
    ConfigInfo->NumberOfBuses = 1;
    ConfigInfo->SynchronizationModel = StorSynchronizeFullDuplex;
    ConfigInfo->HwMSInterruptRoutine = NvmeHwMSInterrupt;
    ConfigInfo->InterruptSynchronizationMode = InterruptSynchronizePerMessage;

    return SP_RETURN_FOUND;
}

BOOLEAN
NTAPI
NvmeHwInitialize(_In_ PVOID DeviceExtension)
{
    PNVME_DEVICE_EXTENSION Device = (PNVME_DEVICE_EXTENSION)DeviceExtension;
    MESSAGE_INTERRUPT_INFORMATION InterruptInfo;
    NVME_LOCK Lock;
    ULONG MessageId;

    if (!Device->ControllerStarted)
        return FALSE;

    Device->InHwInitialize = TRUE;

    Device->MessageCount = 0;
    for (MessageId = 0; MessageId < NVME_MAX_IO_QUEUES + 1; MessageId++)
    {
        RtlZeroMemory(&InterruptInfo, sizeof(InterruptInfo));
        if (StorPortGetMSIInfo(Device, MessageId, &InterruptInfo) != STOR_STATUS_SUCCESS)
            break;
        Device->MessageCount++;
    }
    if ((Device->Quirks & NVME_QUIRK_SINGLE_VECTOR) && Device->MessageCount > 1)
        Device->MessageCount = 1;
    Device->MessageInterrupts = Device->MessageCount != 0;

    StorPortInitializeDpc(Device, &Device->AdminQueue.Dpc, NvmeAdminDpc);
    for (MessageId = 0; MessageId < Device->IoQueueCount; MessageId++)
        StorPortInitializeDpc(Device, &Device->IoQueues[MessageId].Dpc, NvmeIoQueueDpc);
    Device->InterruptsLive = TRUE;

    if (!NvmeCreateIoQueues(Device))
    {
        Device->InterruptsLive = FALSE;
        Device->InHwInitialize = FALSE;
        NvmeMaskDeviceInterrupts(Device, TRUE);
        return FALSE;
    }

    Device->MessageRanges = FALSE;
    if (Device->MessageInterrupts && Device->MessageCount > Device->IoQueueCount)
    {
        PERF_CONFIGURATION_DATA Perf;

        RtlZeroMemory(&Perf, sizeof(Perf));
        Perf.Version = STOR_PERF_VERSION_2;
        Perf.Size = sizeof(Perf);
        if (StorPortInitializePerfOpts(Device, TRUE, &Perf) == STOR_STATUS_SUCCESS &&
            (Perf.Flags & (STOR_PERF_DPC_REDIRECTION | STOR_PERF_INTERRUPT_MESSAGE_RANGES)) ==
            (STOR_PERF_DPC_REDIRECTION | STOR_PERF_INTERRUPT_MESSAGE_RANGES))
        {
            Perf.Flags = STOR_PERF_DPC_REDIRECTION | STOR_PERF_INTERRUPT_MESSAGE_RANGES;
            Perf.FirstRedirectionMessageNumber = 1;
            Perf.LastRedirectionMessageNumber = Device->IoQueueCount;
            Device->MessageRanges = StorPortInitializePerfOpts(Device, FALSE, &Perf) == STOR_STATUS_SUCCESS;
        }
    }

    Device->LineMasked = FALSE;
    NvmeWriteRegister(Device, NVME_REG_INTMC, 0xFFFFFFFF);
    NvmeMaskDeviceInterrupts(Device, FALSE);

    NvmeAcquireLock(Device, 0, &Lock);
    NvmeArmAerLocked(Device);
    NvmeKickSmartLocked(Device);
    NvmeReleaseLock(Device, &Lock);
    Device->InHwInitialize = FALSE;
    return TRUE;
}

BOOLEAN
NTAPI
NvmeHwResetBus(_In_ PVOID DeviceExtension, _In_ ULONG PathId)
{
    PNVME_DEVICE_EXTENSION Device = (PNVME_DEVICE_EXTENSION)DeviceExtension;

    UNREFERENCED_PARAMETER(PathId);
    return NvmeResetController(Device);
}

static
VOID
NvmeLimitMessageRequirements(_Inout_ PIO_RESOURCE_REQUIREMENTS_LIST Requirements,
                             _In_ ULONG Limit)
{
    PIO_RESOURCE_LIST Source = &Requirements->List[0];
    PIO_RESOURCE_LIST Target = Source;
    ULONG Alternative;

    for (Alternative = 0; Alternative < Requirements->AlternativeLists; Alternative++)
    {
        USHORT Version = Source->Version;
        USHORT Revision = Source->Revision;
        ULONG Count = Source->Count;
        PIO_RESOURCE_LIST Next = (PIO_RESOURCE_LIST)&Source->Descriptors[Count];
        ULONG Index, Kept = 0, Messages = 0;

        for (Index = 0; Index < Count; Index++)
        {
            PIO_RESOURCE_DESCRIPTOR Descriptor = &Source->Descriptors[Index];

            if (Descriptor->Type == CmResourceTypeInterrupt &&
                (Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE) &&
                Descriptor->u.Interrupt.MinimumVector == CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN &&
                Descriptor->u.Interrupt.MaximumVector == CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN &&
                ++Messages > Limit)
            {
                continue;
            }
            RtlMoveMemory(&Target->Descriptors[Kept++], Descriptor, sizeof(*Descriptor));
        }
        Target->Version = Version;
        Target->Revision = Revision;
        Target->Count = Kept;
        Target = (PIO_RESOURCE_LIST)&Target->Descriptors[Kept];
        Source = Next;
    }
    Requirements->ListSize = (ULONG)((PUCHAR)Target - (PUCHAR)Requirements);
}

SCSI_ADAPTER_CONTROL_STATUS
NTAPI
NvmeHwAdapterControl(_In_ PVOID DeviceExtension,
                     _In_ SCSI_ADAPTER_CONTROL_TYPE ControlType,
                     _In_ PVOID Parameters)
{
    PNVME_DEVICE_EXTENSION Device = (PNVME_DEVICE_EXTENSION)DeviceExtension;

    switch (ControlType)
    {
        case ScsiQuerySupportedControlTypes:
        {
            PSCSI_SUPPORTED_CONTROL_TYPE_LIST List = (PSCSI_SUPPORTED_CONTROL_TYPE_LIST)Parameters;
            PBOOLEAN SupportedTypes = (PBOOLEAN)((PUCHAR)List + FIELD_OFFSET(SCSI_SUPPORTED_CONTROL_TYPE_LIST, SupportedTypeList));

            if (ScsiQuerySupportedControlTypes < List->MaxControlType)
                SupportedTypes[ScsiQuerySupportedControlTypes] = TRUE;
            if (ScsiStopAdapter < List->MaxControlType)
                SupportedTypes[ScsiStopAdapter] = TRUE;
            if (ScsiRestartAdapter < List->MaxControlType)
                SupportedTypes[ScsiRestartAdapter] = TRUE;
            if (ScsiAdapterFilterResourceRequirements < List->MaxControlType)
                SupportedTypes[ScsiAdapterFilterResourceRequirements] = TRUE;
            return ScsiAdapterControlSuccess;
        }

        case ScsiAdapterFilterResourceRequirements:
        {
            PSTOR_FILTER_RESOURCE_REQUIREMENTS Filter = (PSTOR_FILTER_RESOURCE_REQUIREMENTS)Parameters;
            ULONG Processors = KeQueryActiveProcessorCount(NULL);

            if (Filter->IoResourceRequirementsList != NULL)
                NvmeLimitMessageRequirements(Filter->IoResourceRequirementsList,
                                             min(max(Processors, 1), NVME_MAX_IO_QUEUES) + 1);
            return ScsiAdapterControlSuccess;
        }

        case ScsiStopAdapter:
            /* An orderly shutdown flushes the volatile cache with it. */
            NvmeShutdownController(Device);
            return ScsiAdapterControlSuccess;

        case ScsiRestartAdapter:
        {
            NVME_LOCK Lock;

            if (!NvmeStartController(Device, FALSE) || !NvmeCreateIoQueues(Device))
                return ScsiAdapterControlUnsuccessful;
            Device->LineMasked = FALSE;
            NvmeWriteRegister(Device, NVME_REG_INTMC, 0xFFFFFFFF);
            NvmeAcquireLock(Device, 0, &Lock);
            NvmeArmAerLocked(Device);
            NvmeKickSmartLocked(Device);
            NvmeReleaseLock(Device, &Lock);
            return ScsiAdapterControlSuccess;
        }

        default:
            return ScsiAdapterControlUnsuccessful;
    }
}

SCSI_UNIT_CONTROL_STATUS
NTAPI
NvmeHwUnitControl(_In_ PVOID DeviceExtension,
                  _In_ SCSI_UNIT_CONTROL_TYPE ControlType,
                  _In_ PVOID Parameters)
{
    PNVME_DEVICE_EXTENSION Device = (PNVME_DEVICE_EXTENSION)DeviceExtension;

    switch (ControlType)
    {
        case ScsiQuerySupportedUnitControlTypes:
        {
            PSCSI_SUPPORTED_CONTROL_TYPE_LIST List = (PSCSI_SUPPORTED_CONTROL_TYPE_LIST)Parameters;
            PBOOLEAN SupportedTypes = (PBOOLEAN)((PUCHAR)List + FIELD_OFFSET(SCSI_SUPPORTED_CONTROL_TYPE_LIST, SupportedTypeList));

            if (ScsiQuerySupportedUnitControlTypes < List->MaxControlType)
                SupportedTypes[ScsiQuerySupportedUnitControlTypes] = TRUE;
            if (ScsiUnitRichDescription < List->MaxControlType)
                SupportedTypes[ScsiUnitRichDescription] = TRUE;
            return ScsiUnitControlSuccess;
        }

        case ScsiUnitRichDescription:
        {
            PSTOR_RICH_DEVICE_DESCRIPTION_V2 Description = (PSTOR_RICH_DEVICE_DESCRIPTION_V2)Parameters;
            PSTOR_ADDR_BTL8 Address;

            if (Description->Version < STOR_RICH_DEVICE_DESCRIPTION_STRUCTURE_VERSION_V2 ||
                Description->Size < sizeof(*Description) ||
                Description->Address == NULL ||
                Description->Address->Type != STOR_ADDRESS_TYPE_BTL8)
            {
                return ScsiUnitControlUnsuccessful;
            }

            Address = (PSTOR_ADDR_BTL8)Description->Address;
            if (Address->Path != 0 || Address->Target != 0 || Address->Lun >= Device->NamespaceCount ||
                Device->Model[0] == 0)
            {
                return ScsiUnitControlUnsuccessful;
            }

            RtlZeroMemory(Description->VendorId, sizeof(Description->VendorId));
            RtlZeroMemory(Description->ModelNumber, sizeof(Description->ModelNumber));
            RtlZeroMemory(Description->FirmwareRevision, sizeof(Description->FirmwareRevision));
            RtlCopyMemory(Description->VendorId, "NVMe", sizeof("NVMe") - 1);
            RtlCopyMemory(Description->ModelNumber, Device->Model, sizeof(Device->Model) - 1);
            RtlCopyMemory(Description->FirmwareRevision, Device->Firmware, sizeof(Device->Firmware) - 1);
            return ScsiUnitControlSuccess;
        }

        default:
            return ScsiUnitControlUnsuccessful;
    }
}

ULONG
NTAPI
DriverEntry(_In_ PVOID DriverObject, _In_ PVOID RegistryPath)
{
    HW_INITIALIZATION_DATA InitData;
    ULONG Status;

    RtlZeroMemory(&InitData, sizeof(InitData));
    InitData.HwInitializationDataSize = sizeof(InitData);
    InitData.AdapterInterfaceType = PCIBus;
    InitData.HwInitialize = NvmeHwInitialize;
    InitData.HwStartIo = NvmeHwStartIo;
    InitData.HwInterrupt = NvmeHwInterrupt;
    InitData.HwFindAdapter = NvmeFindAdapter;
    InitData.HwResetBus = NvmeHwResetBus;
    InitData.HwAdapterControl = NvmeHwAdapterControl;
    InitData.HwUnitControl = NvmeHwUnitControl;
    InitData.DeviceExtensionSize = sizeof(NVME_DEVICE_EXTENSION);
    InitData.SrbExtensionSize = sizeof(NVME_SRB_EXTENSION);
    InitData.NumberOfAccessRanges = 1;
    InitData.MapBuffers = STOR_MAP_NON_READ_WRITE_BUFFERS;
    InitData.NeedPhysicalAddresses = TRUE;
    InitData.TaggedQueuing = TRUE;
    InitData.AutoRequestSense = TRUE;
    InitData.MultipleRequestPerLu = TRUE;
    InitData.FeatureSupport = STOR_FEATURE_SUPPORTS_NVME_ADAPTER | STOR_FEATURE_ADAPTER_CONTROL_PRE_FINDADAPTER;

    Status = StorPortInitialize(DriverObject, RegistryPath, &InitData, NULL);
    if (NvmeRegisterPlatformAdapters(DriverObject, RegistryPath, &InitData) == STATUS_SUCCESS)
        Status = STATUS_SUCCESS;
    return Status;
}
