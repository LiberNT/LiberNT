/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The number of CD-ROM drives of the system changes only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostatomic.h>
#include "drivers/storage/class/cdrom/init.c"
#include "drivers/storage/class/cdrom/cdrom.c"
#include <hostwdf.h>
#include <hostrt.h>

/* The drive: a read-only CD-ROM without a medium, which answers INQUIRY and knows no MMC command */
static CONFIGURATION_INFORMATION Configuration;
static CDROM_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT DeviceObject;
static ULONG Characteristics, Releases, RequestsLive;
static IRP Irp;
CDROM_SCAN_FOR_SPECIAL_INFO CdRomBadItems[1], CdromHackItems[1];

void StorDebugPrint(int DebugPrintLevel, DEBUG_FLAGS DebugPrintFlags, PCCHAR DebugMessage, ...)
{
}

PCONFIGURATION_INFORMATION NTAPI IoGetConfigurationInformation(VOID)
{
    return &Configuration;
}

NTSTATUS NTAPI IoGetDevicePropertyData(PDEVICE_OBJECT Pdo, CONST DEVPROPKEY *PropertyKey, LCID Lcid, ULONG Flags, ULONG Size,
                                       PVOID Data, PULONG RequiredSize, PDEVPROPTYPE Type)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS DeviceSendSrbSynchronously(WDFDEVICE Device, PSCSI_REQUEST_BLOCK Srb, PVOID BufferAddress, ULONG BufferLength,
                                    BOOLEAN WriteToDevice, WDFREQUEST OriginalRequest)
{
    PINQUIRYDATA Inquiry = BufferAddress;

    if (Srb->Cdb[0] != SCSIOP_INQUIRY)
        return STATUS_INVALID_DEVICE_REQUEST;
    HOST_CHECK(BufferLength >= MINIMUM_CDROM_INQUIRY_SIZE);
    RtlZeroMemory(Inquiry, BufferLength);
    Inquiry->DeviceType = READ_ONLY_DIRECT_ACCESS_DEVICE;
    Inquiry->RemovableMedia = 1;
    Inquiry->AdditionalLength = (UCHAR)(BufferLength - RTL_SIZEOF_THROUGH_FIELD(INQUIRYDATA, AdditionalLength));
    Srb->DataTransferLength = BufferLength;
    return STATUS_SUCCESS;
}

/* The other parts of the driver: media change detection, MMC resources and the rest have nothing to do for this drive */
NTSTATUS DeviceInitializeMediaChangeDetection(PCDROM_DEVICE_EXTENSION DeviceExtension) { return STATUS_SUCCESS; }
NTSTATUS DeviceInitializeZPODD(PCDROM_DEVICE_EXTENSION DeviceExtension) { return STATUS_SUCCESS; }
NTSTATUS DeviceEnableMainTimer(PCDROM_DEVICE_EXTENSION DeviceExtension) { return STATUS_SUCCESS; }
NTSTATUS MediaReadCapacity(WDFDEVICE Device) { return STATUS_NO_MEDIA_IN_DEVICE; }
VOID DeviceReleaseMcnResources(PCDROM_DEVICE_EXTENSION DeviceExtension) { }
VOID DeviceReleaseZPODDResources(PCDROM_DEVICE_EXTENSION DeviceExtension) { }
BOOLEAN ScratchBuffer_Allocate(PCDROM_DEVICE_EXTENSION DeviceExtension) { return TRUE; }
VOID ScratchBuffer_Deallocate(PCDROM_DEVICE_EXTENSION DeviceExtension) { }
VOID DeviceDeallocateMmcResources(WDFDEVICE Device) { }
/* GET CONFIGURATION is no command of this drive, which init.c then notes in the registry */
NTSTATUS DeviceGetConfiguration(WDFDEVICE Device, PGET_CONFIGURATION_HEADER Buffer, ULONG BufferSize, PULONG ValidBytes,
                                FEATURE_NUMBER StartingFeature, ULONG RequestedType)
{
    return STATUS_INVALID_DEVICE_REQUEST;
}
NTSTATUS DeviceSetParameter(PCDROM_DEVICE_EXTENSION DeviceExtension, PWSTR SubKeyName, PWSTR ParameterName, ULONG Value)
{
    return STATUS_SUCCESS;
}
VOID DeviceGetParameter(PCDROM_DEVICE_EXTENSION DeviceExtension, PWSTR SubkeyName, PWSTR ParameterName, PULONG ParameterValue) { }

static PVOID GetExtension(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Handle, PCWDF_OBJECT_CONTEXT_TYPE_INFO TypeInfo)
{
    return &Extension;
}

static VOID PurgeQueue(PWDF_DRIVER_GLOBALS Globals, WDFQUEUE Queue, PFN_WDF_IO_QUEUE_STATE Complete, WDFCONTEXT Context)
{
}

static NTSTATUS CreateRequest(PWDF_DRIVER_GLOBALS Globals, PWDF_OBJECT_ATTRIBUTES Attributes, WDFIOTARGET Target, WDFREQUEST *Request)
{
    RequestsLive++;
    *Request = (WDFREQUEST)&Irp;
    return STATUS_SUCCESS;
}

static PIRP RequestIrp(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request)
{
    return (PIRP)Request;
}

static VOID DeleteObject(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Object)
{
    RequestsLive--;
}

static NTSTATUS SendInternalIoctl(PWDF_DRIVER_GLOBALS Globals, WDFIOTARGET Target, WDFREQUEST Request, ULONG Code,
                                  PWDF_MEMORY_DESCRIPTOR OtherArg1, PWDF_MEMORY_DESCRIPTOR OtherArg2,
                                  PWDF_MEMORY_DESCRIPTOR OtherArg4, PWDF_REQUEST_SEND_OPTIONS Options, PULONG_PTR Returned)
{
    PSCSI_REQUEST_BLOCK Srb = OtherArg1->u.BufferType.Buffer;

    HOST_CHECK(Code == IOCTL_SCSI_EXECUTE_NONE && Srb->Function == SRB_FUNCTION_RELEASE_DEVICE);
    Releases++;
    return STATUS_SUCCESS;
}

/* The port driver below answers its SCSI address and the two descriptors every port has */
static NTSTATUS SendIoctl(PWDF_DRIVER_GLOBALS Globals, WDFIOTARGET Target, WDFREQUEST Request, ULONG Code,
                          PWDF_MEMORY_DESCRIPTOR Input, PWDF_MEMORY_DESCRIPTOR Output, PWDF_REQUEST_SEND_OPTIONS Options,
                          PULONG_PTR Returned)
{
    PVOID Buffer = Output->u.BufferType.Buffer;
    ULONG Length = Output->u.BufferType.Length;

    if (Code == IOCTL_STORAGE_QUERY_PROPERTY)
    {
        PSTORAGE_PROPERTY_QUERY Query = Input->u.BufferType.Buffer;
        STORAGE_PROPERTY_ID Property = Query->PropertyId;

        if (Property != StorageAdapterProperty && Property != StorageDeviceProperty)
            return STATUS_NOT_SUPPORTED;
        RtlZeroMemory(Buffer, Length);
        ((PSTORAGE_DESCRIPTOR_HEADER)Buffer)->Size = Property == StorageAdapterProperty ? sizeof(STORAGE_ADAPTER_DESCRIPTOR)
                                                                                        : sizeof(STORAGE_DEVICE_DESCRIPTOR);
    }
    else
    {
        HOST_CHECK(Code == IOCTL_SCSI_GET_ADDRESS && Length == sizeof(SCSI_ADDRESS));
        RtlZeroMemory(Buffer, Length);
    }
    if (Returned != NULL)
        *Returned = Length;
    return STATUS_SUCCESS;
}

static NTSTATUS OpenRegistryKey(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device, ULONG KeyType, ACCESS_MASK Access,
                                PWDF_OBJECT_ATTRIBUTES Attributes, WDFKEY *Key)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS QueryProperty(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device, DEVICE_REGISTRY_PROPERTY Property, ULONG Length,
                              PVOID Buffer, PULONG ResultLength)
{
    HOST_CHECK(Property == DevicePropertyRemovalPolicy && Length == sizeof(DEVICE_REMOVAL_POLICY));
    *(PDEVICE_REMOVAL_POLICY)Buffer = RemovalPolicyExpectNoRemoval;
    *ResultLength = Length;
    return STATUS_SUCCESS;
}

static ULONG GetCharacteristics(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device)
{
    return Characteristics;
}

static VOID SetCharacteristics(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device, ULONG Value)
{
    Characteristics = Value;
}

static VOID Check(PCSTR Change, ULONG Expected)
{
    HOST_CHECK_MSG(Configuration.CdRomCount == Expected, "%s left the count at %u, not %u", Change,
                   (unsigned)Configuration.CdRomCount, (unsigned)Expected);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole count, over the change of another driver", Change);
    HostAtomicWatch(&Configuration.CdRomCount);
}

int main(void)
{
    WDFDEVICE Device = (WDFDEVICE)&DeviceObject;

    HostWdfSet(WdfObjectGetTypedContextWorker, GetExtension);
    HostWdfSet(WdfIoQueuePurge, PurgeQueue);
    HostWdfSet(WdfRequestCreate, CreateRequest);
    HostWdfSet(WdfRequestWdmGetIrp, RequestIrp);
    HostWdfSet(WdfObjectDelete, DeleteObject);
    HostWdfSet(WdfIoTargetSendInternalIoctlOthersSynchronously, SendInternalIoctl);
    HostWdfSet(WdfIoTargetSendIoctlSynchronously, SendIoctl);
    HostWdfSet(WdfDeviceOpenRegistryKey, OpenRegistryKey);
    HostWdfSet(WdfDeviceQueryProperty, QueryProperty);
    HostWdfSet(WdfDeviceGetCharacteristics, GetCharacteristics);
    HostWdfSet(WdfDeviceSetCharacteristics, SetCharacteristics);
    Extension.Device = Device;
    Extension.DeviceObject = &DeviceObject;
    Extension.PrivateFdoData = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Extension.PrivateFdoData), 'tseT');
    Configuration.CdRomCount = 3;
    HostAtomicWatch(&Configuration.CdRomCount);

    DeviceEvtSelfManagedIoInit(Device);
    HOST_CHECK(Extension.IsInitialized);
    HOST_CHECK(Characteristics & FILE_READ_ONLY_DEVICE);
    Check("starting a drive", 4);
    DeviceEvtSelfManagedIoCleanup(Device);
    Check("removing a drive", 3);
    HOST_CHECK(Releases == 1 && RequestsLive == 0);
    return HOST_CHECK_DONE();
}
