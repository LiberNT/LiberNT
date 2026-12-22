/*
 * PROJECT:         ReactOS PCI bus driver
 * FILE:            pdo.c
 * PURPOSE:         Child device object dispatch routines
 * PROGRAMMERS:     Casper S. Hornstrup (chorns@users.sourceforge.net)
 *                  Ahmed ARIF (arif.ing@outlook.com)
 * UPDATE HISTORY:
 *      10-09-2001  CSH  Created
 */

#include "pci.h"
#include "msi_window.h"
#include <libernt/hal/msi.h>

#include <initguid.h>
#include <devpkey.h>
#include <wdmguid.h>

DEFINE_GUID(GUID_REACTOS_PCI_ROOT_BUS_INTERFACE,
            0xd7b6f1ba, 0x9f5a, 0x4d9d, 0x9d, 0xfe, 0x5d, 0x4a, 0x17, 0xb8, 0xc5, 0xa1);

/* GUIDs not yet in the ReactOS SDK headers, or defined before initguid.h */
DEFINE_GUID(GUID_PCI_PME_INTERFACE,
            0xaac7e6ac, 0xbb0b, 0x11d2, 0xb4, 0x84, 0x00, 0xc0, 0x4f, 0x72, 0xde, 0x8b);
DEFINE_GUID(GUID_PCI_EXPRESS_LINK_QUIESCENT_INTERFACE,
            0x146cd41c, 0xdae3, 0x4437, 0x8a, 0xff, 0x2a, 0xf3, 0xf0, 0x38, 0x09, 0x9b);
DEFINE_GUID(GUID_PCI_EXPRESS_ROOT_PORT_INTERFACE,
            0x83a7734a, 0x84c7, 0x4161, 0x9a, 0x98, 0x60, 0x00, 0xed, 0x0c, 0x4a, 0x33);
DEFINE_GUID(GUID_PCI_VIRTUALIZATION_INTERFACE,
            0x64897b47, 0x3a4a, 0x4d75, 0xbc, 0x74, 0x89, 0xdd, 0x6c, 0x07, 0x82, 0x93);

#define NDEBUG
#include <debug.h>

#if 0
#define DBGPRINT(...) DbgPrint(__VA_ARGS__)
#else
#define DBGPRINT(...)
#endif

#if defined(_M_AMD64)
NTHALAPI
NTSTATUS
NTAPI
HalpGetMessageRoutingInfo(
    _Inout_ PHAL_MESSAGE_ROUTING_INFO RoutingInfo);
#endif

static
BOOLEAN
PciPdoIoBarReachable(
    _In_ ULONG BusNumber,
    _In_ ULONGLONG Base)
{
    PHYSICAL_ADDRESS BusAddress;
    PHYSICAL_ADDRESS Translated;
    ULONG AddressSpace = 1;

    BusAddress.QuadPart = (LONGLONG)Base;
    return HalTranslateBusAddress(PCIBus, BusNumber, BusAddress, &AddressSpace, &Translated) && AddressSpace == 1;
}

#if defined(_M_ARM64)
static
USHORT
PciPdoGetRequesterId(
    _In_ PPCI_DEVICE Device)
{
    return (USHORT)(((Device->BusNumber & 0xFF) << 8) |
                    ((Device->SlotNumber.u.bits.DeviceNumber & 0x1F) << 3) |
                    (Device->SlotNumber.u.bits.FunctionNumber & 0x07));
}

static
NTSTATUS
PciPdoGetArm64MsiMessage(
    _In_ PPCI_DEVICE Device,
    _In_ ULONG Vector,
    _In_ KAFFINITY Affinity,
    _In_ ULONG MessageIndex,
    _In_ ULONG MessageCount,
    _Out_ PULONG AddressLow,
    _Out_ PULONG AddressHigh,
    _Out_ PUSHORT Data)
{
    USHORT RequesterId;

    RequesterId = PciPdoGetRequesterId(Device);
    if (!HalGetMsiMessageAddressEx(RequesterId,
                                   Vector,
                                   Affinity,
                                   MessageIndex,
                                   MessageCount,
                                   AddressLow,
                                   AddressHigh,
                                   Data))
    {
        DPRINT1("PCI PDO: ARM64 MSI route failed for RID 0x%04x vector %lu affinity 0x%Ix\n",
                RequesterId,
                Vector,
                Affinity);
        return STATUS_NOT_SUPPORTED;
    }

    DPRINT1("PCI PDO: ARM64 MSI route RID 0x%04x vector %lu affinity 0x%Ix address 0x%08lx%08lx data 0x%04x\n",
            RequesterId,
            Vector,
            Affinity,
            *AddressHigh,
            *AddressLow,
            *Data);

    return STATUS_SUCCESS;
}

static
VOID
PciPdoReleaseMessageRoutes(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    if (DeviceExtension->PciDevice)
        HalFreeMsiMessageAddressEx(PciPdoGetRequesterId(DeviceExtension->PciDevice));
}
#else
static
VOID
PciPdoReleaseMessageRoutes(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
}
#endif

static
USHORT
PciPdoGetSegment(
    _In_opt_ PPDO_DEVICE_EXTENSION DeviceExtension);

static
BOOLEAN
PciPdoIsBusInRange(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    USHORT Segment = 0;
    PFDO_DEVICE_EXTENSION FdoExtension;
    ULONG BusNumber;

    if (!DeviceExtension || !DeviceExtension->Fdo)
        return TRUE;

    FdoExtension = (PFDO_DEVICE_EXTENSION)DeviceExtension->Fdo->DeviceExtension;
    if (!FdoExtension)
        return TRUE;

    Segment = FdoExtension->BusSegment;
    BusNumber = DeviceExtension->PciDevice->BusNumber;
    if (FdoExtension->BusRangeStart <= FdoExtension->BusRangeEnd)
    {
        if (BusNumber < FdoExtension->BusRangeStart ||
            BusNumber > FdoExtension->BusRangeEnd)
        {
            DPRINT1("PCI: Skipping config access for seg %u bus %lu outside firmware range [%lu-%lu].\n",
                    Segment,
                    BusNumber,
                    FdoExtension->BusRangeStart,
                    FdoExtension->BusRangeEnd);
            return FALSE;
        }
    }

    return TRUE;
}

static
ULONG
PciPdoGetBusData(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    if (!PciPdoIsBusInRange(DeviceExtension))
        return 0;

    return PciHalReadConfig(PciPdoGetSegment(DeviceExtension),
                            DeviceExtension->PciDevice->BusNumber,
                            DeviceExtension->PciDevice->SlotNumber.u.AsULONG,
                            Buffer,
                            0,
                            Length);
}

static
ULONG
PciPdoGetBusDataByOffset(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    if (!PciPdoIsBusInRange(DeviceExtension))
        return 0;

    return PciHalReadConfig(PciPdoGetSegment(DeviceExtension),
                            DeviceExtension->PciDevice->BusNumber,
                            DeviceExtension->PciDevice->SlotNumber.u.AsULONG,
                            Buffer,
                            Offset,
                            Length);
}

static
ULONG
PciPdoSetBusDataByOffset(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    if (!PciPdoIsBusInRange(DeviceExtension))
        return 0;

    return PciHalWriteConfig(PciPdoGetSegment(DeviceExtension),
                             DeviceExtension->PciDevice->BusNumber,
                             DeviceExtension->PciDevice->SlotNumber.u.AsULONG,
                             Buffer,
                             Offset,
                             Length);
}

static
VOID
PciPdoClearConfigBit(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ ULONG Offset,
    _In_ USHORT Bit)
{
    USHORT Value;

    if (PciPdoGetBusDataByOffset(DeviceExtension, &Value, Offset, sizeof(Value)) != sizeof(Value) || !(Value & Bit))
        return;

    Value &= ~Bit;
    PciPdoSetBusDataByOffset(DeviceExtension, &Value, Offset, sizeof(Value));
}

#define PCI_FLR_POLL_MS                     10
#define PCI_FLR_PENDING_WAIT_MS             100
#define PCI_FLR_SETTLE_MS                   100
#define PCI_FLR_READY_WAIT_MS               1000
#define PCI_EXPRESS_DEVICE_CONTROL2_OFFSET  0x28
#define PCI_EXPRESS_LINK_CONTROL2_OFFSET    0x30

#define PCI_CAP_PTR_FIRST      0x40
#define PCI_CAP_MAX_ITERATIONS 48
#define PCI_PROGIF_USB_XHCI    0x30

static
USHORT
PciPdoGetSegment(
    _In_opt_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PFDO_DEVICE_EXTENSION FdoExtension;

    if (!DeviceExtension || !DeviceExtension->Fdo)
        return 0;

    FdoExtension = (PFDO_DEVICE_EXTENSION)DeviceExtension->Fdo->DeviceExtension;
    if (!FdoExtension)
        return 0;

    return FdoExtension->BusSegment;
}

static
BOOLEAN
PciPdoShouldExposeInterruptResources(
    _In_ PPCI_COMMON_CONFIG PciConfig)
{
    if (PCI_CONFIGURATION_TYPE(PciConfig) != PCI_DEVICE_TYPE)
        return FALSE;

    return TRUE;
}

static
BOOLEAN
PciPdoFindCapability(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ UCHAR CapabilityId,
    _Out_opt_ PUCHAR CapabilityOffset)
{
    UCHAR HeaderType;
    UCHAR CapPointer;
    USHORT Status;
    ULONG CapFieldOffset;
    ULONG BytesRead;
    UCHAR Iter;

    if (!DeviceExtension || !DeviceExtension->PciDevice)
        return FALSE;

    BytesRead = PciPdoGetBusDataByOffset(DeviceExtension,
                                         &Status,
                                         FIELD_OFFSET(PCI_COMMON_CONFIG, Status),
                                         sizeof(Status));
    if (BytesRead != sizeof(Status) ||
        !(Status & PCI_STATUS_CAP_LIST))
    {
        return FALSE;
    }

    BytesRead = PciPdoGetBusDataByOffset(DeviceExtension,
                                         &HeaderType,
                                         FIELD_OFFSET(PCI_COMMON_CONFIG, HeaderType),
                                         sizeof(HeaderType));
    if (BytesRead != sizeof(HeaderType))
        return FALSE;

    HeaderType &= PCI_HEADER_TYPE_MASK;
    CapFieldOffset = (HeaderType == PCI_CARDBUS_BRIDGE_TYPE) ?
                     PCI_CB_CAPABILITY_LIST : PCI_CAPABILITY_LIST;

    BytesRead = PciPdoGetBusDataByOffset(DeviceExtension,
                                         &CapPointer,
                                         CapFieldOffset,
                                         sizeof(CapPointer));
    if (BytesRead != sizeof(CapPointer) || CapPointer < PCI_CAP_PTR_FIRST)
        return FALSE;

    for (Iter = 0; Iter < PCI_CAP_MAX_ITERATIONS; ++Iter)
    {
        UCHAR Header[2];

        BytesRead = PciPdoGetBusDataByOffset(DeviceExtension,
                                             Header,
                                             CapPointer,
                                             sizeof(Header));
        if (BytesRead != sizeof(Header))
            break;

        if (Header[0] == CapabilityId)
        {
            if (CapabilityOffset)
                *CapabilityOffset = CapPointer;
            return TRUE;
        }

        if (Header[1] < PCI_CAP_PTR_FIRST || Header[1] == CapPointer)
            break;

        CapPointer = Header[1];
    }

    return FALSE;
}

static
VOID
PciPdoCacheMsiInfo(
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPCI_DEVICE Device;
    UCHAR Offset;
    USHORT Control;
    ULONG TableInfo;
    ULONG BytesRead;

    Device = DeviceExtension ? DeviceExtension->PciDevice : NULL;
    if (!Device)
        return;

    /* Find Power Management capability */
    if (Device->PmCapability == 0)
    {
        if (PciPdoFindCapability(DeviceExtension, PCI_CAP_ID_PM, &Offset))
            Device->PmCapability = Offset;
    }

    if (Device->MsiCapability == 0)
    {
        if (PciPdoFindCapability(DeviceExtension, PCI_CAP_ID_MSI, &Offset))
            Device->MsiCapability = Offset;
    }

    if (Device->MsiCapability)
    {
        BytesRead = PciPdoGetBusDataByOffset(DeviceExtension,
                                             &Control,
                                             Device->MsiCapability + PCI_MSI_FLAGS,
                                             sizeof(Control));
        if (BytesRead == sizeof(Control))
        {
            Device->MsiControl = Control;
            Device->MsiMaxCount = (UCHAR)(1 << ((Control & PCI_MSI_FLAGS_QMASK) >> 1));
            if (Device->MsiMaxCount == 0)
                Device->MsiMaxCount = 1;
            if (Device->MsiMaxCount > 32)
                Device->MsiMaxCount = 32;
        }
    }

    if (Device->MsixCapability == 0)
    {
        if (PciPdoFindCapability(DeviceExtension, PCI_CAP_ID_MSIX, &Offset))
            Device->MsixCapability = Offset;
    }

    if (Device->MsixCapability)
    {
        BytesRead = PciPdoGetBusDataByOffset(DeviceExtension,
                                             &Control,
                                             Device->MsixCapability + PCI_MSIX_FLAGS,
                                             sizeof(Control));
        if (BytesRead == sizeof(Control))
        {
            Device->MsixControl = Control;
            Device->MsixTableSize = (USHORT)((Control & PCI_MSIX_FLAGS_TABLE_SIZE) + 1);
        }

        BytesRead = PciPdoGetBusDataByOffset(DeviceExtension,
                                             &TableInfo,
                                             Device->MsixCapability + PCI_MSIX_TABLE,
                                             sizeof(TableInfo));
        if (BytesRead == sizeof(TableInfo))
        {
            Device->MsixTableBir = (UCHAR)(TableInfo & PCI_MSIX_TABLE_BIR_MASK);
            Device->MsixTableOffset = TableInfo & PCI_MSIX_TABLE_OFFSET_MASK;
        }

        BytesRead = PciPdoGetBusDataByOffset(DeviceExtension,
                                             &TableInfo,
                                             Device->MsixCapability + PCI_MSIX_PBA,
                                             sizeof(TableInfo));
        if (BytesRead == sizeof(TableInfo))
        {
            Device->MsixPbaBir = (UCHAR)(TableInfo & PCI_MSIX_TABLE_BIR_MASK);
            Device->MsixPbaOffset = TableInfo & PCI_MSIX_TABLE_OFFSET_MASK;
        }
    }
}

static
BOOLEAN
PciPdoShouldUseDefaultMessageInterrupts(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPCI_COMMON_CONFIG PciConfig;

    if (!DeviceExtension || !DeviceExtension->PciDevice)
        return FALSE;

    PciConfig = &DeviceExtension->PciDevice->PciConfig;

    /*
     * xHCI, AHCI, and NVMe can be boot-critical before an INF policy is
     * installed, and these controller classes use message interrupts.
     */
    if ((PciConfig->BaseClass == PCI_CLASS_SERIAL_BUS_CTLR) &&
        (PciConfig->SubClass == PCI_SUBCLASS_SB_USB) &&
        (PciConfig->ProgIf == PCI_PROGIF_USB_XHCI))
    {
        return TRUE;
    }

    if ((PciConfig->BaseClass == PCI_CLASS_MASS_STORAGE_CTLR) &&
        (((PciConfig->SubClass == PCI_SUBCLASS_MSC_AHCI_CTLR) &&
          (PciConfig->ProgIf == 0x01)) ||
         ((PciConfig->SubClass == PCI_SUBCLASS_MSC_NVM_CTLR) &&
          (PciConfig->ProgIf == PCI_PROGRAMMING_INTERFACE_MSC_NVM_EXPRESS))))
    {
        return TRUE;
    }

    /*
     * WDDM display controllers (e.g. the virtio-gpu bound via the
     * CriticalDeviceDatabase, whose INF [DDInstall.HW] MSISupported policy
     * therefore never runs) are message-signalled devices: their miniports
     * service VirtIO/GPU command-queue completions from an MSI/MSI-X ISR.
     * Default them to message interrupts when the controller exposes MSI-X or
     * MSI,
     * otherwise the PDO hands out a line-based (INTx) interrupt that is never
     * delivered here and the GPU command queue stalls.
     */
    if (PciConfig->BaseClass == PCI_CLASS_DISPLAY_CTLR &&
        (DeviceExtension->PciDevice->MsixCapability != 0 ||
         DeviceExtension->PciDevice->MsiCapability != 0))
    {
        return TRUE;
    }

    return FALSE;
}

#define PCI_ADDRESS_MEMORY_ADDRESS_MASK_64     0xfffffffffffffff0ull
#define PCI_ADDRESS_IO_ADDRESS_MASK_64         0xfffffffffffffffcull

typedef struct _PCI_MSIX_TABLE_ENTRY
{
    ULONG MessageAddressLow;
    ULONG MessageAddressHigh;
    ULONG MessageData;
    ULONG VectorControl;
} PCI_MSIX_TABLE_ENTRY, *PPCI_MSIX_TABLE_ENTRY;

#define PCI_MSIX_VECTOR_CONTROL_MASK 0x00000001

typedef struct _PCI_MSIX_MESSAGE_INFO
{
    ULONG Vector;
    KAFFINITY Affinity;
} PCI_MSIX_MESSAGE_INFO, *PPCI_MSIX_MESSAGE_INFO;

/*
 * Message interrupt resource overlay for pre-Vista NTDDI builds.
 * The MessageInterrupt member of CM_PARTIAL_RESOURCE_DESCRIPTOR.u
 * is guarded by NTDDI_VERSION >= NTDDI_LONGHORN, but ReactOS builds
 * at WS03 level. The struct overlays Interrupt at the same offset.
 *
 * Raw layout: { USHORT Reserved, USHORT MessageCount, ULONG Vector, KAFFINITY Affinity }
 * Translated layout: identical to Interrupt { ULONG Level, ULONG Vector, KAFFINITY Affinity }
 */
typedef struct _PCI_MSG_INTERRUPT_RAW
{
    USHORT Reserved;
    USHORT MessageCount;
    ULONG Vector;
    KAFFINITY Affinity;
} PCI_MSG_INTERRUPT_RAW, *PPCI_MSG_INTERRUPT_RAW;

#define PCI_MSG_RAW(desc) \
    ((PPCI_MSG_INTERRUPT_RAW)&(desc)->u.Interrupt)

static
BOOLEAN
PciPdoApplyLegacyInterruptPolicyFromKey(
    _In_ HANDLE KeyHandle,
    _Inout_ PBOOLEAN AllowMsi,
    _Inout_ PBOOLEAN AllowMsix)
{
    UNICODE_STRING ValueName;
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION ValueInfo = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    ULONG ResultLength;
    NTSTATUS Status;
    BOOLEAN Found = FALSE;

    if (!KeyHandle)
        return FALSE;

    RtlInitUnicodeString(&ValueName, L"AllowMSI");
    Status = ZwQueryValueKey(KeyHandle,
                             &ValueName,
                             KeyValuePartialInformation,
                             ValueInfo,
                             sizeof(Buffer),
                             &ResultLength);
    if (NT_SUCCESS(Status) &&
        ValueInfo->Type == REG_DWORD &&
        ValueInfo->DataLength == sizeof(ULONG))
    {
        *AllowMsi = (*(PULONG)ValueInfo->Data) != 0;
        Found = TRUE;
    }

    RtlInitUnicodeString(&ValueName, L"AllowMSIX");
    Status = ZwQueryValueKey(KeyHandle,
                             &ValueName,
                             KeyValuePartialInformation,
                             ValueInfo,
                             sizeof(Buffer),
                             &ResultLength);
    if (NT_SUCCESS(Status) &&
        ValueInfo->Type == REG_DWORD &&
        ValueInfo->DataLength == sizeof(ULONG))
    {
        *AllowMsix = (*(PULONG)ValueInfo->Data) != 0;
        Found = TRUE;
    }

    return Found;
}

static
BOOLEAN
PciPdoApplyStandardMessageInterruptPolicy(
    _In_ HANDLE DeviceKeyHandle,
    _Inout_ PBOOLEAN AllowMsi,
    _Inout_ PBOOLEAN AllowMsix,
    _Out_opt_ PULONG MessageNumberLimit)
{
    static const WCHAR SubKeyNameBuffer[] =
        L"Interrupt Management\\MessageSignaledInterruptProperties";
    UNICODE_STRING SubKeyName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE SubKeyHandle;
    UNICODE_STRING ValueName;
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION ValueInfo = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    ULONG ResultLength;
    NTSTATUS Status;
    BOOLEAN Found = FALSE;

    if (!DeviceKeyHandle)
        return FALSE;

    RtlInitUnicodeString(&SubKeyName, SubKeyNameBuffer);
    InitializeObjectAttributes(&ObjectAttributes,
                               &SubKeyName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               DeviceKeyHandle,
                               NULL);
    Status = ZwOpenKey(&SubKeyHandle, KEY_READ, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return FALSE;

    RtlInitUnicodeString(&ValueName, L"MSISupported");
    Status = ZwQueryValueKey(SubKeyHandle,
                             &ValueName,
                             KeyValuePartialInformation,
                             ValueInfo,
                             sizeof(Buffer),
                             &ResultLength);
    if (NT_SUCCESS(Status) &&
        ValueInfo->Type == REG_DWORD &&
        ValueInfo->DataLength == sizeof(ULONG))
    {
        BOOLEAN Enabled = (*(PULONG)ValueInfo->Data) != 0;
        *AllowMsi = Enabled;
        *AllowMsix = Enabled;
        Found = TRUE;
    }

    if (MessageNumberLimit)
    {
        RtlInitUnicodeString(&ValueName, L"MessageNumberLimit");
        Status = ZwQueryValueKey(SubKeyHandle,
                                 &ValueName,
                                 KeyValuePartialInformation,
                                 ValueInfo,
                                 sizeof(Buffer),
                                 &ResultLength);
        if (NT_SUCCESS(Status) &&
            ValueInfo->Type == REG_DWORD &&
            ValueInfo->DataLength == sizeof(ULONG))
        {
            *MessageNumberLimit = *(PULONG)ValueInfo->Data;
        }
    }

    ZwClose(SubKeyHandle);
    return Found;
}

static
NTSTATUS
PciPdoGetDeviceNode(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _Out_ PDEVICE_NODE *DeviceNode)
{
    PEXTENDED_DEVOBJ_EXTENSION DeviceObjectExtension;

    if (!DeviceNode)
        return STATUS_INVALID_PARAMETER;

    *DeviceNode = NULL;

    if (!DeviceExtension ||
        !DeviceExtension->PciDevice ||
        !DeviceExtension->PciDevice->Pdo ||
        !DeviceExtension->PciDevice->Pdo->DeviceObjectExtension)
    {
        return STATUS_INVALID_PARAMETER;
    }

    DeviceObjectExtension =
        (PEXTENDED_DEVOBJ_EXTENSION)DeviceExtension->PciDevice->Pdo->DeviceObjectExtension;
    if (!DeviceObjectExtension->DeviceNode)
        return STATUS_INVALID_DEVICE_REQUEST;

    *DeviceNode = DeviceObjectExtension->DeviceNode;
    return STATUS_SUCCESS;
}

static
NTSTATUS
PciPdoOpenEnumInstanceKey(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE KeyHandle)
{
    static const WCHAR RootKeyName[] =
        L"\\Registry\\Machine\\System\\CurrentControlSet\\Enum\\";
    PDEVICE_NODE DeviceNode;
    UNICODE_STRING KeyName;
    ULONG KeyNameLength;
    NTSTATUS Status;
    OBJECT_ATTRIBUTES ObjectAttributes;

    Status = PciPdoGetDeviceNode(DeviceExtension, &DeviceNode);
    if (!NT_SUCCESS(Status))
        return Status;
    if (DeviceNode->InstancePath.Length == 0)
        return STATUS_INVALID_DEVICE_REQUEST;

    KeyNameLength = sizeof(RootKeyName) - sizeof(UNICODE_NULL) +
                    DeviceNode->InstancePath.Length +
                    sizeof(UNICODE_NULL);
    KeyName.Buffer = ExAllocatePoolWithTag(PagedPool, KeyNameLength, TAG_PCI);
    if (!KeyName.Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeyName.Length = 0;
    KeyName.MaximumLength = (USHORT)KeyNameLength;
    RtlAppendUnicodeToString(&KeyName, RootKeyName);
    Status = RtlAppendUnicodeStringToString(&KeyName, &DeviceNode->InstancePath);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&ObjectAttributes,
                                   &KeyName,
                                   OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                                   NULL,
                                   NULL);
        Status = ZwOpenKey(KeyHandle, DesiredAccess, &ObjectAttributes);
    }

    ExFreePoolWithTag(KeyName.Buffer, TAG_PCI);
    return Status;
}

static
NTSTATUS
PciPdoOpenServiceKey(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE KeyHandle)
{
    static const WCHAR ServicesRootKeyName[] =
        L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\";
    PDEVICE_NODE DeviceNode;
    UNICODE_STRING KeyName;
    ULONG KeyNameLength;
    NTSTATUS Status;
    OBJECT_ATTRIBUTES ObjectAttributes;

    *KeyHandle = NULL;

    Status = PciPdoGetDeviceNode(DeviceExtension, &DeviceNode);
    if (!NT_SUCCESS(Status))
        return Status;

    if (DeviceNode->ServiceName.Length == 0)
        return STATUS_INVALID_DEVICE_REQUEST;

    if (DeviceNode->ServiceName.Length >
        MAXUSHORT -
        (sizeof(ServicesRootKeyName) - sizeof(UNICODE_NULL)) -
        sizeof(UNICODE_NULL))
    {
        return STATUS_NAME_TOO_LONG;
    }

    KeyNameLength = sizeof(ServicesRootKeyName) - sizeof(UNICODE_NULL) +
                    DeviceNode->ServiceName.Length +
                    sizeof(UNICODE_NULL);

    KeyName.Buffer = ExAllocatePoolWithTag(PagedPool, KeyNameLength, TAG_PCI);
    if (!KeyName.Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeyName.Length = 0;
    KeyName.MaximumLength = (USHORT)KeyNameLength;
    Status = RtlAppendUnicodeToString(&KeyName, ServicesRootKeyName);
    if (NT_SUCCESS(Status))
        Status = RtlAppendUnicodeStringToString(&KeyName, &DeviceNode->ServiceName);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&ObjectAttributes,
                                   &KeyName,
                                   OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                                   NULL,
                                   NULL);
        Status = ZwOpenKey(KeyHandle, DesiredAccess, &ObjectAttributes);
    }

    ExFreePoolWithTag(KeyName.Buffer, TAG_PCI);
    return Status;
}

static
NTSTATUS
PciPdoQueryStringProperty(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ CONST DEVPROPKEY *PropertyKey,
    _In_ DEVICE_REGISTRY_PROPERTY LegacyProperty,
    _Out_ PUNICODE_STRING Value)
{
    DEVPROPTYPE PropertyType = DEVPROP_TYPE_EMPTY;
    ULONG RequiredLength = 0;
    PWSTR Buffer = NULL;
    NTSTATUS Status;

    if (!Value)
        return STATUS_INVALID_PARAMETER;

    Value->Buffer = NULL;
    Value->Length = 0;
    Value->MaximumLength = 0;

    if (!DeviceExtension ||
        !DeviceExtension->PciDevice ||
        !DeviceExtension->PciDevice->Pdo)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = IoGetDevicePropertyData(DeviceExtension->PciDevice->Pdo,
                                     PropertyKey,
                                     0,
                                     0,
                                     0,
                                     NULL,
                                     &RequiredLength,
                                     &PropertyType);
    if (Status == STATUS_BUFFER_TOO_SMALL &&
        RequiredLength >= sizeof(WCHAR) &&
        PropertyType == DEVPROP_TYPE_STRING)
    {
        Buffer = ExAllocatePoolWithTag(PagedPool, RequiredLength, TAG_PCI);
        if (!Buffer)
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = IoGetDevicePropertyData(DeviceExtension->PciDevice->Pdo,
                                         PropertyKey,
                                         0,
                                         0,
                                         RequiredLength,
                                         Buffer,
                                         &RequiredLength,
                                         &PropertyType);
    }
    else
    {
        Status = IoGetDeviceProperty(DeviceExtension->PciDevice->Pdo,
                                     LegacyProperty,
                                     0,
                                     NULL,
                                     &RequiredLength);
        if (Status != STATUS_BUFFER_TOO_SMALL ||
            RequiredLength < sizeof(WCHAR))
        {
            return Status;
        }

        Buffer = ExAllocatePoolWithTag(PagedPool, RequiredLength, TAG_PCI);
        if (!Buffer)
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = IoGetDeviceProperty(DeviceExtension->PciDevice->Pdo,
                                     LegacyProperty,
                                     RequiredLength,
                                     Buffer,
                                     &RequiredLength);
    }

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_PCI);
        return Status;
    }

    if (RequiredLength < sizeof(WCHAR) || RequiredLength > MAXUSHORT)
    {
        ExFreePoolWithTag(Buffer, TAG_PCI);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    Value->Buffer = Buffer;
    Value->Length = (USHORT)(RequiredLength - sizeof(WCHAR));
    Value->MaximumLength = (USHORT)RequiredLength;
    return STATUS_SUCCESS;
}

static
NTSTATUS
PciPdoOpenDriverPropertyKey(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE KeyHandle)
{
    UNICODE_STRING DriverKeyName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;

    Status = PciPdoQueryStringProperty(DeviceExtension,
                                       &DEVPKEY_Device_Driver,
                                       DevicePropertyDriverKeyName,
                                       &DriverKeyName);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&ObjectAttributes,
                               &DriverKeyName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwOpenKey(KeyHandle, DesiredAccess, &ObjectAttributes);
    ExFreePoolWithTag(DriverKeyName.Buffer, TAG_PCI);
    return Status;
}

static
VOID
PciPdoSetUint32DeviceProperty(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ CONST DEVPROPKEY *PropertyKey,
    _In_ ULONG Value)
{
    NTSTATUS Status;

    if (!DeviceExtension ||
        !DeviceExtension->PciDevice ||
        !DeviceExtension->PciDevice->Pdo)
    {
        return;
    }

    Status = IoSetDevicePropertyData(DeviceExtension->PciDevice->Pdo,
                                     PropertyKey,
                                     0,
                                     0,
                                     DEVPROP_TYPE_UINT32,
                                     sizeof(Value),
                                     &Value);
    if (!NT_SUCCESS(Status))
    {
        DPRINT("PCI: IoSetDevicePropertyData(pid %lu) failed for %lu:%02lx:%02lx.%lu: 0x%08lx\n",
               PropertyKey->pid,
               PciPdoGetSegment(DeviceExtension),
               DeviceExtension->PciDevice->BusNumber,
               DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
               DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
               Status);
    }
}

static
VOID
PciPdoPublishDeviceProperties(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    ULONG DeviceNumber, FunctionNumber, Address;

    if (!DeviceExtension || !DeviceExtension->PciDevice)
        return;

    DeviceNumber = DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber;
    FunctionNumber = DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber;
    Address = ((DeviceNumber << 16) & 0xFFFF0000) | (FunctionNumber & 0xFFFF);

    PciPdoSetUint32DeviceProperty(DeviceExtension,
                                  &DEVPKEY_Device_BusNumber,
                                  DeviceExtension->PciDevice->BusNumber);
    PciPdoSetUint32DeviceProperty(DeviceExtension,
                                  &DEVPKEY_Device_Address,
                                  Address);
}

static
ULONG
PciPdoNormalizeMsiMessageCount(
    _In_ ULONG MessageCount)
{
    if (MessageCount >= 16)
        return 16;
    if (MessageCount >= 8)
        return 8;
    if (MessageCount >= 4)
        return 4;
    if (MessageCount >= 2)
        return 2;

    return 1;
}

static
BOOLEAN
PciPdoResourceListHasMessageInterrupt(
    _In_opt_ PCM_RESOURCE_LIST ResourceList)
{
    ULONG i, ii;
    PCM_FULL_RESOURCE_DESCRIPTOR FullDesc;

    if (!ResourceList)
        return FALSE;

    FullDesc = &ResourceList->List[0];
    for (i = 0; i < ResourceList->Count; i++, FullDesc = CmiGetNextResourceDescriptor(FullDesc))
    {
        PCM_PARTIAL_RESOURCE_LIST Partial = &FullDesc->PartialResourceList;

        for (ii = 0; ii < Partial->Count; ii++)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc = &Partial->PartialDescriptors[ii];

            if (Desc->Type == CmResourceTypeInterrupt &&
                (Desc->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            {
                return TRUE;
            }
        }
    }

    return FALSE;
}

static
BOOLEAN
PciPdoResourceListHasLegacyInterrupt(
    _In_opt_ PCM_RESOURCE_LIST ResourceList)
{
    ULONG i, ii;
    PCM_FULL_RESOURCE_DESCRIPTOR FullDesc;

    if (!ResourceList)
        return FALSE;

    FullDesc = &ResourceList->List[0];
    for (i = 0; i < ResourceList->Count; i++, FullDesc = CmiGetNextResourceDescriptor(FullDesc))
    {
        PCM_PARTIAL_RESOURCE_LIST Partial = &FullDesc->PartialResourceList;

        for (ii = 0; ii < Partial->Count; ii++)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc = &Partial->PartialDescriptors[ii];

            if (Desc->Type == CmResourceTypeInterrupt &&
                !(Desc->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            {
                return TRUE;
            }
        }
    }

    return FALSE;
}

static
BOOLEAN
PciPdoRequirementsListHasMessageInterrupt(
    _In_opt_ PIO_RESOURCE_REQUIREMENTS_LIST RequirementsList)
{
    ULONG i, ii;
    PIO_RESOURCE_LIST ResourceList;

    if (!RequirementsList || RequirementsList->AlternativeLists == 0)
        return FALSE;

    ResourceList = &RequirementsList->List[0];
    for (i = 0; i < RequirementsList->AlternativeLists; i++)
    {
        for (ii = 0; ii < ResourceList->Count; ii++)
        {
            PIO_RESOURCE_DESCRIPTOR Desc = &ResourceList->Descriptors[ii];

            if (Desc->Type == CmResourceTypeInterrupt &&
                (Desc->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            {
                return TRUE;
            }
        }

        ResourceList = (PIO_RESOURCE_LIST)(ResourceList->Descriptors + ResourceList->Count);
    }

    return FALSE;
}

static
BOOLEAN
PciPdoQueryMsiDoorbellAddress(
    _Out_ PULONGLONG DoorbellAddress)
{
    *DoorbellAddress = 0;

#if (NTDDI_VERSION >= NTDDI_WIN7)
    {
        HAL_MESSAGE_ROUTING_INFO RoutingInfo;
        NTSTATUS Status;
        ULONG AllocatedVector;
        ULONGLONG Address;

        RtlZeroMemory(&RoutingInfo, sizeof(RoutingInfo));
        RoutingInfo.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
        RoutingInfo.Flags = HAL_MSI_ROUTING_ALLOCATE_VECTOR;
        RoutingInfo.TargetProcessors = KeQueryActiveProcessors();
        RoutingInfo.MessageCount = 1;

        Status = HalGetMessageRoutingInfo(&RoutingInfo);
        if (!NT_SUCCESS(Status))
            return FALSE;

        AllocatedVector = RoutingInfo.Vector;
        Address = (ULONGLONG)RoutingInfo.MessageAddress.QuadPart;

        RtlZeroMemory(&RoutingInfo, sizeof(RoutingInfo));
        RoutingInfo.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
        RoutingInfo.Flags = HAL_MSI_ROUTING_RELEASE_VECTOR;
        RoutingInfo.MessageCount = 1;
        RoutingInfo.Vector = AllocatedVector;
        (VOID)HalGetMessageRoutingInfo(&RoutingInfo);

        if (Address == 0)
            return FALSE;

        *DoorbellAddress = Address;
        return TRUE;
    }
#else
    return FALSE;
#endif
}

static
BOOLEAN
PciPdoMsiDoorbellBlockedByMemoryWindow(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_reads_opt_(BaseDescriptorCount) const IO_RESOURCE_DESCRIPTOR *BaseDescriptors,
    _In_ ULONG BaseDescriptorCount,
    _Out_ PULONGLONG DoorbellAddress,
    _Out_ PBOOLEAN BlockedByBridge)
{
    ULONGLONG Address = 0;
    PPDO_DEVICE_EXTENSION CurrentExtension;
    ULONG Depth = 0;

    *DoorbellAddress = 0;
    *BlockedByBridge = FALSE;

    if (!DeviceExtension || !PciPdoQueryMsiDoorbellAddress(&Address))
        return FALSE;

    *DoorbellAddress = Address;

    if (PciIoResourceDescriptorsOverlapAddress(BaseDescriptors, BaseDescriptorCount, Address))
        return TRUE;

    CurrentExtension = DeviceExtension;
    while (CurrentExtension && CurrentExtension->Fdo && Depth < 256)
    {
        PFDO_DEVICE_EXTENSION CurrentFdoExtension =
            (PFDO_DEVICE_EXTENSION)CurrentExtension->Fdo->DeviceExtension;
        PPDO_DEVICE_EXTENSION BridgePdo;
        PCI_COMMON_CONFIG BridgeConfig;

        if (!CurrentFdoExtension || !CurrentFdoExtension->ParentPdo)
            break;

        BridgePdo = CurrentFdoExtension->ParentPdo;
        if (PciPdoGetBusData(BridgePdo, &BridgeConfig, PCI_COMMON_HDR_LENGTH) >= PCI_COMMON_HDR_LENGTH &&
            PciType1BridgeMemoryWindowContainsAddress(&BridgeConfig, Address))
        {
            *BlockedByBridge = TRUE;
            return TRUE;
        }

        CurrentExtension = BridgePdo;
        Depth++;
    }

    return FALSE;
}

static
VOID
PciPdoDetermineInterruptPolicy(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _Out_ PBOOLEAN AllowMsi,
    _Out_ PBOOLEAN AllowMsix,
    _Out_opt_ PULONG MessageNumberLimit)
{
    PFDO_DEVICE_EXTENSION FdoExtension = NULL;
    BOOLEAN UseMsi = FALSE;
    BOOLEAN UseMsix = FALSE;
    ULONG MessageLimit = 0;
    HANDLE KeyHandle;
    BOOLEAN PolicyFound = FALSE;

    if (!DeviceExtension || !DeviceExtension->PciDevice)
    {
        *AllowMsi = FALSE;
        *AllowMsix = FALSE;
        if (MessageNumberLimit)
            *MessageNumberLimit = 0;
        return;
    }

    if (DeviceExtension->Fdo)
        FdoExtension = (PFDO_DEVICE_EXTENSION)DeviceExtension->Fdo->DeviceExtension;

    if (NT_SUCCESS(PciPdoOpenEnumInstanceKey(DeviceExtension,
                                             KEY_READ,
                                             &KeyHandle)))
    {
        /* Windows enables MSI through the device hardware key under
         * Interrupt Management\MessageSignaledInterruptProperties,
         * typically populated by a DDInstall.HW section on the PDO's
         * enum instance key. Keep the legacy AllowMSI/AllowMSIX
         * values as explicit overrides. */
        PolicyFound |= PciPdoApplyStandardMessageInterruptPolicy(KeyHandle, &UseMsi, &UseMsix, &MessageLimit);
        PolicyFound |= PciPdoApplyLegacyInterruptPolicyFromKey(KeyHandle, &UseMsi, &UseMsix);
        ZwClose(KeyHandle);
    }

    if (NT_SUCCESS(IoOpenDeviceRegistryKey(DeviceExtension->PciDevice->Pdo,
                                           PLUGPLAY_REGKEY_DEVICE,
                                           KEY_READ,
                                           &KeyHandle)))
    {
        PolicyFound |= PciPdoApplyStandardMessageInterruptPolicy(KeyHandle, &UseMsi, &UseMsix, &MessageLimit);
        PolicyFound |= PciPdoApplyLegacyInterruptPolicyFromKey(KeyHandle, &UseMsi, &UseMsix);
        ZwClose(KeyHandle);
    }

    if (NT_SUCCESS(PciPdoOpenDriverPropertyKey(DeviceExtension,
                                               KEY_READ,
                                               &KeyHandle)))
    {
        /* ReactOS network and audio INFs commonly place hardware policy
         * under HKR in the main DDInstall section. Query the same class
         * driver key through the Win7 property path first, then keep the
         * direct registry-key fallback below for older callers. */
        PolicyFound |= PciPdoApplyStandardMessageInterruptPolicy(KeyHandle, &UseMsi, &UseMsix, &MessageLimit);
        PolicyFound |= PciPdoApplyLegacyInterruptPolicyFromKey(KeyHandle, &UseMsi, &UseMsix);
        ZwClose(KeyHandle);
    }
    else if (NT_SUCCESS(IoOpenDeviceRegistryKey(DeviceExtension->PciDevice->Pdo,
                                                PLUGPLAY_REGKEY_DRIVER,
                                                KEY_READ,
                                                &KeyHandle)))
    {
        PolicyFound |= PciPdoApplyStandardMessageInterruptPolicy(KeyHandle, &UseMsi, &UseMsix, &MessageLimit);
        PolicyFound |= PciPdoApplyLegacyInterruptPolicyFromKey(KeyHandle, &UseMsi, &UseMsix);
        ZwClose(KeyHandle);
    }

    if (!PolicyFound &&
        NT_SUCCESS(PciPdoOpenServiceKey(DeviceExtension,
                                        KEY_READ,
                                        &KeyHandle)))
    {
        /*
         * Boot-critical devices can bind from the critical-device database
         * before their INF hardware section is installed on the enum key.
         * Allow boot hives to carry the same MSI policy on the service key.
         */
        PolicyFound |= PciPdoApplyStandardMessageInterruptPolicy(KeyHandle, &UseMsi, &UseMsix, &MessageLimit);
        PolicyFound |= PciPdoApplyLegacyInterruptPolicyFromKey(KeyHandle, &UseMsi, &UseMsix);
        ZwClose(KeyHandle);
    }

    if (!PolicyFound)
    {
        PciPdoCacheMsiInfo(DeviceExtension);
        if (PciPdoShouldUseDefaultMessageInterrupts(DeviceExtension))
        {
            /* Display controllers (e.g. virtio-gpu) use several MSI-X vectors —
             * config change + one per VirtIO queue (control, cursor).  Allocating
             * only one leaves the miniport unable to assign its command queue a
             * vector, so present completions never raise an MSI and the queue
             * stalls.  Request the device's full table for them. */
            if (DeviceExtension->PciDevice->MsixCapability)
            {
                UseMsix = TRUE;
                UseMsi = FALSE;
                MessageLimit = 0;
            }
            else if (DeviceExtension->PciDevice->MsiCapability)
            {
                UseMsi = TRUE;
                UseMsix = FALSE;
                MessageLimit = 1;
            }
        }
    }

    if (!PciMsiEnabledByPolicy)
        UseMsi = FALSE;
    if (!PciMsixEnabledByPolicy)
        UseMsix = FALSE;

    if (FdoExtension && !FdoExtension->MsiSupported)
    {
        if (!FdoExtension->MsiDiagLogged)
        {
            DPRINT1("PCI: Disabling MSI/MSI-X on seg %u bus %lu due to _OSC status 0x%lx grant 0x%lx\n",
                    FdoExtension->BusSegment,
                    FdoExtension->BusNumber,
                    FdoExtension->OscStatusFlags,
                    FdoExtension->OscControlGranted);
            if (FdoExtension->OscMasked && !FdoExtension->MsiMaskLogged)
            {
                DPRINT1("PCI: _OSC masked controls 0x%lx on seg %u bus %lu\n",
                        FdoExtension->OscMasked,
                        FdoExtension->BusSegment,
                        FdoExtension->BusNumber);
                FdoExtension->MsiMaskLogged = TRUE;
            }
            FdoExtension->MsiDiagLogged = TRUE;
        }
        UseMsi = FALSE;
        UseMsix = FALSE;
    }
    else if (FdoExtension && FdoExtension->OscMasked && !FdoExtension->MsiMaskLogged)
    {
        DPRINT1("PCI: _OSC masked controls 0x%lx on seg %u bus %lu (status 0x%lx grant 0x%lx) but MSI remains allowed\n",
                FdoExtension->OscMasked,
                FdoExtension->BusSegment,
                FdoExtension->BusNumber,
                FdoExtension->OscStatusFlags,
                FdoExtension->OscControlGranted);
        FdoExtension->MsiMaskLogged = TRUE;
    }

    *AllowMsi = UseMsi;
    *AllowMsix = UseMsix;
    if (MessageNumberLimit)
        *MessageNumberLimit = MessageLimit;
}

#if !defined(_M_AMD64) && !defined(_M_ARM64) && (NTDDI_VERSION < NTDDI_WIN7)
static
ULONG
PciPdoSelectDestinationId(
    _In_ KAFFINITY Affinity)
{
    ULONG Index = 0;
    KAFFINITY Mask = Affinity;

    if (Mask == 0)
        Mask = KeQueryActiveProcessors();

    while ((Mask & 1) == 0)
    {
        Mask >>= 1;
        Index++;
    }

    return Index;
}
#endif

static
BOOLEAN
PciPdoNeedsMessageInterruptRequirementsRefresh(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    BOOLEAN AllowMsi;
    BOOLEAN AllowMsix;
    BOOLEAN SupportsMsi;
    BOOLEAN SupportsMsix;
    BOOLEAN HasMessageResource;
    BOOLEAN HasLegacyResource;
    PDEVICE_NODE DeviceNode;
    PCM_RESOURCE_LIST EffectiveResources;
    NTSTATUS Status;

    if (!DeviceExtension || !DeviceExtension->PciDevice)
        return FALSE;

    if (!PciPdoShouldExposeInterruptResources(&DeviceExtension->PciDevice->PciConfig))
        return FALSE;

    PciPdoDetermineInterruptPolicy(DeviceExtension, &AllowMsi, &AllowMsix, NULL);
    if (!AllowMsi && !AllowMsix)
        return FALSE;

    PciPdoCacheMsiInfo(DeviceExtension);
    SupportsMsi = AllowMsi && (DeviceExtension->PciDevice->MsiCapability != 0);
    SupportsMsix = AllowMsix && (DeviceExtension->PciDevice->MsixCapability != 0);
    if (!SupportsMsi && !SupportsMsix)
        return FALSE;

    Status = PciPdoGetDeviceNode(DeviceExtension, &DeviceNode);
    if (!NT_SUCCESS(Status))
        return FALSE;

    EffectiveResources = DeviceNode->ResourceList ?
                         DeviceNode->ResourceList :
                         DeviceNode->BootResources;
    HasMessageResource = PciPdoResourceListHasMessageInterrupt(EffectiveResources);
    HasLegacyResource = PciPdoResourceListHasLegacyInterrupt(EffectiveResources);

    /* DDInstall.HW policy arrives after the first requirements query in
     * this tree. If the device is still running on legacy INTx and the
     * cached requirements list never advertised message interrupts, ask
     * PnP for a fresh requirements pass instead of rewriting the assigned
     * descriptor pair inside START_DEVICE. For first-start devices there is
     * no live ResourceList yet; fall back to BootResources so MSI-only
     * stacks like xHCI can refresh before their first START_DEVICE fails. */
    if (HasMessageResource)
        return FALSE;
    if (PciPdoRequirementsListHasMessageInterrupt(DeviceNode->ResourceRequirements))
        return FALSE;

    if (HasLegacyResource)
    {
        ULONGLONG MsiDoorbell = 0;
        BOOLEAN BlockedByBridge = FALSE;

        if (PciPdoMsiDoorbellBlockedByMemoryWindow(DeviceExtension,
                                                   NULL,
                                                   0,
                                                   &MsiDoorbell,
                                                   &BlockedByBridge) ||
            (MsiDoorbell != 0 &&
             PciCmResourceListOverlapsAddress(EffectiveResources, MsiDoorbell)))
        {
            return FALSE;
        }
    }

    /*
     * The MSI policy can arrive from DDInstall.HW after the initial resource
     * query. An MSI-only device can already have a non-NULL resource list at
     * this point containing its BARs but no interrupt descriptor. Treat that
     * state exactly like a legacy-INTx allocation: both need a fresh query so
     * PdoQueryResourceRequirements can advertise the newly enabled message
     * interrupt.
     *
     * Returning FALSE merely because EffectiveResources is non-NULL strands
     * devices such as modern HDA controllers with Vector == 0. KMDF then has
     * an interrupt object but no resource to connect to it.
     */
    DPRINT1("PCI PDO: MSI policy requires a resource refresh (%s current interrupt)\n",
            HasLegacyResource ? "legacy" : "no");
    return TRUE;
}

static
BOOLEAN
PciPdoGetMsixTableAddress(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _Out_ PPHYSICAL_ADDRESS TableAddress)
{
    PPCI_DEVICE Device;
    ULONGLONG BarValue;

    if (!DeviceExtension || !TableAddress)
        return FALSE;

    Device = DeviceExtension->PciDevice;
    if (!Device ||
        Device->MsixCapability == 0 ||
        Device->MsixTableBir >= PCI_TYPE0_ADDRESSES)
    {
        return FALSE;
    }

    /*
     * Read the base address out of config space *now*, not out of
     * Device->PciConfig.
     *
     * That structure is the config as it was at enumeration.  The PnP manager
     * assigns BARs afterwards, and on a machine where it moves one, the cached
     * value is the address the device used to live at.  Programming the MSI-X
     * table through it writes the message address and data into whatever
     * occupies that physical range now, and returns success: the device's own
     * table is left masked, so it never raises an interrupt and nothing reports
     * an error.  usbport carries its own MSI-X programming precisely because of
     * this, computing the table address from the resource it was actually
     * given.
     */
    {
        ULONG BarOffset =
            FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[Device->MsixTableBir]);
        ULONG LowPart = 0;

        if (PciReadDeviceConfig(DeviceExtension->PciDevice,
                                &LowPart,
                                BarOffset,
                                sizeof(LowPart)) != sizeof(LowPart))
        {
            return FALSE;
        }
        BarValue = LowPart;
    }
    if (BarValue == 0 || (BarValue & PCI_ADDRESS_IO_SPACE))
        return FALSE;

    if ((BarValue & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT)
    {
        ULONG HighOffset =
            FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[Device->MsixTableBir + 1]);
        ULONG HighPart = 0;

        if (Device->MsixTableBir + 1 >= PCI_TYPE0_ADDRESSES)
            return FALSE;
        if (PciReadDeviceConfig(DeviceExtension->PciDevice,
                                &HighPart,
                                HighOffset,
                                sizeof(HighPart)) != sizeof(HighPart))
        {
            return FALSE;
        }
        BarValue = ((ULONGLONG)HighPart << 32) | (BarValue & PCI_ADDRESS_MEMORY_ADDRESS_MASK_64);
    }
    else
    {
        BarValue &= PCI_ADDRESS_MEMORY_ADDRESS_MASK_64;
    }

    TableAddress->QuadPart = BarValue + Device->MsixTableOffset;
    return TRUE;
}

static
NTSTATUS
PciPdoEnableMsi(
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR RawDescriptor,
    _In_opt_ PCM_PARTIAL_RESOURCE_DESCRIPTOR TranslatedDescriptor)
{
    PPCI_DEVICE Device;
    ULONG MessageAddressLow;
    ULONG MessageAddressHigh;
    USHORT MessageData;
    USHORT Control;
    USHORT ReadControl = 0;
    ULONG ReadAddressLow = 0;
    USHORT ReadData = 0;
    ULONG DataOffset;
    BOOLEAN Is64Bit;
    ULONG MessageCount;
    KAFFINITY Affinity;
    ULONG Vector;

    Device = DeviceExtension->PciDevice;
    if (!Device || Device->MsiCapability == 0 || !RawDescriptor)
        return STATUS_NOT_SUPPORTED;

    MessageCount = 1;
    if (PCI_MSG_RAW(RawDescriptor)->MessageCount)
        MessageCount = PCI_MSG_RAW(RawDescriptor)->MessageCount;

    if (Device->MsiMaxCount != 0 && MessageCount > Device->MsiMaxCount)
        MessageCount = Device->MsiMaxCount;

    Affinity = TranslatedDescriptor ?
               TranslatedDescriptor->u.Interrupt.Affinity :
               KeQueryActiveProcessors();
    Vector = TranslatedDescriptor ?
             TranslatedDescriptor->u.Interrupt.Vector :
             PCI_MSG_RAW(RawDescriptor)->Vector;

#if defined(_M_AMD64)
    {
        HAL_MESSAGE_ROUTING_INFO RoutingInfo;
        NTSTATUS Status;

        RtlZeroMemory(&RoutingInfo, sizeof(RoutingInfo));
        RoutingInfo.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
        RoutingInfo.TargetProcessors = Affinity;
        RoutingInfo.Vector = Vector;
        RoutingInfo.Irql = TranslatedDescriptor ?
                           (KIRQL)TranslatedDescriptor->u.Interrupt.Level :
                           0;
        RoutingInfo.MessageCount = MessageCount;
        Status = HalpGetMessageRoutingInfo(&RoutingInfo);
        if (!NT_SUCCESS(Status))
            return Status;

        MessageAddressLow = RoutingInfo.MessageAddress.LowPart;
        MessageAddressHigh = RoutingInfo.MessageAddress.HighPart;
        MessageData = RoutingInfo.MessageData;
    }
#elif defined(_M_ARM64)
    {
        NTSTATUS Status;

        Status = PciPdoGetArm64MsiMessage(Device,
                                          Vector,
                                          Affinity,
                                          0,
                                          Device->MsiMaxCount,
                                          &MessageAddressLow,
                                          &MessageAddressHigh,
                                          &MessageData);
        if (!NT_SUCCESS(Status))
            return Status;
    }
#elif (NTDDI_VERSION >= NTDDI_WIN7)
    {
        HAL_MESSAGE_ROUTING_INFO RoutingInfo;
        NTSTATUS Status;

        RtlZeroMemory(&RoutingInfo, sizeof(RoutingInfo));
        RoutingInfo.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
        RoutingInfo.TargetProcessors = Affinity;
        RoutingInfo.Vector = Vector;
        RoutingInfo.Irql = TranslatedDescriptor ?
                           (KIRQL)TranslatedDescriptor->u.Interrupt.Level :
                           0;
        RoutingInfo.MessageCount = MessageCount;
        Status = HalGetMessageRoutingInfo(&RoutingInfo);
        if (!NT_SUCCESS(Status))
            return Status;

        MessageAddressLow = RoutingInfo.MessageAddress.LowPart;
        MessageAddressHigh = RoutingInfo.MessageAddress.HighPart;
        MessageData = RoutingInfo.MessageData;
    }
#else
    MessageAddressLow = 0xFEE00000 | (PciPdoSelectDestinationId(Affinity) << 12);
    MessageAddressHigh = 0;
    MessageData = (USHORT)(Vector & 0xFF);
#endif

    Control = Device->MsiControl;
    Control &= ~(PCI_MSI_FLAGS_QSIZE | PCI_MSI_FLAGS_ENABLE);
    {
        UCHAR EnableCount = 0;
        while ((1U << EnableCount) < MessageCount && EnableCount < 5)
            ++EnableCount;
        Control |= (EnableCount << 4);
    }
    Control |= PCI_MSI_FLAGS_ENABLE;

    Is64Bit = (Device->MsiControl & PCI_MSI_FLAGS_64BIT) != 0;

    DataOffset = Is64Bit ? PCI_MSI_DATA_64 : PCI_MSI_DATA_32;

    if (PciPdoSetBusDataByOffset(DeviceExtension,
                                 &MessageAddressLow,
                                 Device->MsiCapability + PCI_MSI_ADDRESS_LO,
                                 sizeof(MessageAddressLow)) != sizeof(MessageAddressLow))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    if (Is64Bit &&
        PciPdoSetBusDataByOffset(DeviceExtension,
                                 &MessageAddressHigh,
                                 Device->MsiCapability + PCI_MSI_ADDRESS_HI,
                                 sizeof(MessageAddressHigh)) != sizeof(MessageAddressHigh))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    if (PciPdoSetBusDataByOffset(DeviceExtension,
                                 &MessageData,
                                 Device->MsiCapability + DataOffset,
                                 sizeof(MessageData)) != sizeof(MessageData))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    if (PciPdoSetBusDataByOffset(DeviceExtension,
                                 &Control,
                                 Device->MsiCapability + PCI_MSI_FLAGS,
                                 sizeof(Control)) != sizeof(Control))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    /*
     * Read the capability back before reporting success.  The caller disables
     * the legacy interrupt line once this returns, so a device that silently
     * dropped the programming would be left with no way to signal at all.
     */
    if (PciPdoGetBusDataByOffset(DeviceExtension,
                                 &ReadControl,
                                 Device->MsiCapability + PCI_MSI_FLAGS,
                                 sizeof(ReadControl)) != sizeof(ReadControl) ||
        PciPdoGetBusDataByOffset(DeviceExtension,
                                 &ReadAddressLow,
                                 Device->MsiCapability + PCI_MSI_ADDRESS_LO,
                                 sizeof(ReadAddressLow)) != sizeof(ReadAddressLow) ||
        PciPdoGetBusDataByOffset(DeviceExtension,
                                 &ReadData,
                                 Device->MsiCapability + DataOffset,
                                 sizeof(ReadData)) != sizeof(ReadData) ||
        !(ReadControl & PCI_MSI_FLAGS_ENABLE) ||
        ReadAddressLow != MessageAddressLow ||
        ReadData != MessageData)
    {
        DPRINT1("PCI PDO: MSI programming did not stick for %04X:%04X "
                "(control=0x%04X addr-lo=0x%08lX/0x%08lX data=0x%04X/0x%04X)\n",
                Device->PciConfig.VendorID, Device->PciConfig.DeviceID,
                ReadControl, ReadAddressLow, MessageAddressLow,
                ReadData, MessageData);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    Device->MsiControl = ReadControl;
    return STATUS_SUCCESS;
}

typedef struct _PCI_MSIX_ROUTE
{
    ULONG AddressLow;
    ULONG AddressHigh;
    ULONG Data;
} PCI_MSIX_ROUTE, *PPCI_MSIX_ROUTE;

static
VOID
PciPdoFreeMsixConfig(
    _Inout_ PPCI_DEVICE Device)
{
    PVOID Table = InterlockedExchangePointer(&Device->MsixConfigTable, NULL);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Table != NULL)
        MmUnmapIoSpace(Table, Device->MsixTableSize * sizeof(PCI_MSIX_TABLE_ENTRY));
    if (Device->MsixRoutes != NULL)
        ExFreePoolWithTag(Device->MsixRoutes, TAG_PCI);
    if (Device->MsixEntryMessages != NULL)
        ExFreePoolWithTag(Device->MsixEntryMessages, TAG_PCI);
    Device->MsixRoutes = NULL;
    Device->MsixEntryMessages = NULL;
    Device->MsixRouteCount = 0;
}

static
VOID
PciPdoRecordMsixRoutes(
    _Inout_ PPCI_DEVICE Device,
    _In_reads_(Count) PPCI_MSIX_TABLE_ENTRY Table,
    _In_ ULONG Count)
{
    PPCI_MSIX_ROUTE Routes;
    PULONG Messages;
    ULONG i;

    ASSERT(Device->MsixRoutes == NULL && Device->MsixEntryMessages == NULL && Device->MsixConfigTable == NULL);
    ASSERT(Count != 0);

    if (Device->MsixTableSize == 0 || Count > Device->MsixTableSize)
        return;

    Routes = ExAllocatePoolWithTag(NonPagedPool, Count * sizeof(*Routes), TAG_PCI);
    Messages = ExAllocatePoolWithTag(NonPagedPool, Device->MsixTableSize * sizeof(*Messages), TAG_PCI);
    if (Routes == NULL || Messages == NULL)
    {
        if (Routes != NULL)
            ExFreePoolWithTag(Routes, TAG_PCI);
        if (Messages != NULL)
            ExFreePoolWithTag(Messages, TAG_PCI);
        return;
    }

    RtlZeroMemory(Messages, Device->MsixTableSize * sizeof(*Messages));
    for (i = 0; i < Count; i++)
    {
        Routes[i].AddressLow = READ_REGISTER_ULONG(&Table[i].MessageAddressLow);
        Routes[i].AddressHigh = READ_REGISTER_ULONG(&Table[i].MessageAddressHigh);
        Routes[i].Data = READ_REGISTER_ULONG(&Table[i].MessageData);
        Messages[i] = i;
    }

    Device->MsixRoutes = Routes;
    Device->MsixEntryMessages = Messages;
    Device->MsixRouteCount = Count;
}

/* The table entries past the last message signal message 0; a function may report more entries than it holds */
static
VOID
PciPdoPointMsixTailAtFirst(
    _In_ PPCI_MSIX_TABLE_ENTRY Table,
    _In_ ULONG MessageCount,
    _In_ ULONG TableSize)
{
    ULONG AddressLow;
    ULONG AddressHigh;
    ULONG Data;
    ULONG i;

    ASSERT(MessageCount != 0 && MessageCount <= TableSize);

    AddressLow = READ_REGISTER_ULONG(&Table[0].MessageAddressLow);
    AddressHigh = READ_REGISTER_ULONG(&Table[0].MessageAddressHigh);
    Data = READ_REGISTER_ULONG(&Table[0].MessageData);

    for (i = MessageCount; i < TableSize; i++)
    {
        WRITE_REGISTER_ULONG(&Table[i].MessageAddressLow, AddressLow);
        WRITE_REGISTER_ULONG(&Table[i].MessageAddressHigh, AddressHigh);
        WRITE_REGISTER_ULONG(&Table[i].MessageData, Data);
        WRITE_REGISTER_ULONG(&Table[i].VectorControl, 0);
    }
}

static
NTSTATUS
PciPdoEnableMsix(
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_reads_(MessageCount) PPCI_MSIX_MESSAGE_INFO Messages,
    _In_ ULONG MessageCount)
{
    PPCI_DEVICE Device;
    PHYSICAL_ADDRESS TableAddress;
    PVOID TableMapping = NULL;
    ULONG ProgramCount;
    ULONG MapCount;
    ULONG i;
    USHORT Control;
    USHORT Command;
    USHORT EnabledCommand;
    USHORT ReadControl;
    BOOLEAN EnabledMemoryDecode = FALSE;
    NTSTATUS Status;

    Device = DeviceExtension->PciDevice;
    if (!Device || Device->MsixCapability == 0 || !Messages || MessageCount == 0)
        return STATUS_INVALID_PARAMETER;

    if (!PciPdoGetMsixTableAddress(DeviceExtension, &TableAddress))
        return STATUS_INVALID_DEVICE_STATE;

    PciPdoFreeMsixConfig(Device);

    ProgramCount = MessageCount;
    if (Device->MsixTableSize != 0 && ProgramCount > Device->MsixTableSize)
        ProgramCount = Device->MsixTableSize;
    MapCount = max(ProgramCount, Device->MsixTableSize);
    ASSERT(ProgramCount != 0 && ProgramCount <= MapCount);

    /*
     * The MSI-X table lives in a memory BAR.  A restarted PDO reaches this
     * helper with its decodes disabled by PciPdoDisableDecodes, so MMIO writes
     * to the table would otherwise be dropped even though MmMapIoSpace and the
     * following configuration-space writes report success.
     */
    if (PciPdoGetBusDataByOffset(DeviceExtension,
                                 &Command,
                                 FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                                 sizeof(Command)) != sizeof(Command))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    if (!(Command & PCI_ENABLE_MEMORY_SPACE))
    {
        EnabledCommand = Command | PCI_ENABLE_MEMORY_SPACE;
        if (PciPdoSetBusDataByOffset(DeviceExtension,
                                     &EnabledCommand,
                                     FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                                     sizeof(EnabledCommand)) != sizeof(EnabledCommand))
        {
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }
        EnabledMemoryDecode = TRUE;
    }

    Control = Device->MsixControl | PCI_MSIX_FLAGS_MASKALL;
    if (PciPdoSetBusDataByOffset(DeviceExtension,
                                 &Control,
                                 Device->MsixCapability + PCI_MSIX_FLAGS,
                                 sizeof(Control)) != sizeof(Control))
    {
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
        goto CleanupDecode;
    }

    TableMapping = MmMapIoSpace(TableAddress,
                                MapCount * sizeof(PCI_MSIX_TABLE_ENTRY),
                                MmNonCached);
    if (!TableMapping)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto CleanupDecode;
    }

    for (i = 0; i < ProgramCount; ++i)
    {
        ULONG AddressLow;
        ULONG AddressHigh = 0;
        USHORT Data;
        KAFFINITY MsgAffinity;
        ULONG MsgVector;
#if defined(_M_AMD64) || (!defined(_M_ARM64) && (NTDDI_VERSION >= NTDDI_WIN7))
        HAL_MESSAGE_ROUTING_INFO RoutingInfo;
#endif
        PPCI_MSIX_TABLE_ENTRY Entry;

        MsgAffinity = Messages[i].Affinity;
        if (MsgAffinity == 0)
            MsgAffinity = KeQueryActiveProcessors();

        MsgVector = Messages[i].Vector;
#if defined(_M_AMD64)
        RtlZeroMemory(&RoutingInfo, sizeof(RoutingInfo));
        RoutingInfo.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
        RoutingInfo.TargetProcessors = MsgAffinity;
        RoutingInfo.Vector = MsgVector;
        RoutingInfo.MessageCount = 1;
        Status = HalpGetMessageRoutingInfo(&RoutingInfo);
        if (!NT_SUCCESS(Status))
            goto CleanupMapping;

        AddressLow = RoutingInfo.MessageAddress.LowPart;
        AddressHigh = RoutingInfo.MessageAddress.HighPart;
        Data = RoutingInfo.MessageData;
#elif defined(_M_ARM64)
        {
            ULONG MsgIndex = i;
            ULONG j;

            for (j = 0; j < i; ++j)
            {
                if (Messages[j].Vector == MsgVector)
                {
                    MsgIndex = j;
                    break;
                }
            }

            Status = PciPdoGetArm64MsiMessage(Device,
                                              MsgVector,
                                              MsgAffinity,
                                              MsgIndex,
                                              Device->MsixTableSize ? Device->MsixTableSize : ProgramCount,
                                              &AddressLow,
                                              &AddressHigh,
                                              &Data);
        }
        if (!NT_SUCCESS(Status))
            goto CleanupMapping;
#elif (NTDDI_VERSION >= NTDDI_WIN7)
        RtlZeroMemory(&RoutingInfo, sizeof(RoutingInfo));
        RoutingInfo.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
        RoutingInfo.TargetProcessors = MsgAffinity;
        RoutingInfo.Vector = MsgVector;
        RoutingInfo.MessageCount = 1;
        Status = HalGetMessageRoutingInfo(&RoutingInfo);
        if (!NT_SUCCESS(Status))
            goto CleanupMapping;

        AddressLow = RoutingInfo.MessageAddress.LowPart;
        AddressHigh = RoutingInfo.MessageAddress.HighPart;
        Data = RoutingInfo.MessageData;
#else
        AddressLow = 0xFEE00000 | (PciPdoSelectDestinationId(MsgAffinity) << 12);
        Data = (USHORT)(MsgVector & 0xFF);
#endif

        Entry = (PPCI_MSIX_TABLE_ENTRY)((PUCHAR)TableMapping + (i * sizeof(PCI_MSIX_TABLE_ENTRY)));
        WRITE_REGISTER_ULONG(&Entry->MessageAddressLow, AddressLow);
        WRITE_REGISTER_ULONG(&Entry->MessageAddressHigh, AddressHigh);
        WRITE_REGISTER_ULONG(&Entry->MessageData, Data);
        WRITE_REGISTER_ULONG(&Entry->VectorControl, 0);

        /* Flush posted MMIO writes and reject a silently inaccessible BAR. */
        KeMemoryBarrier();
        if (READ_REGISTER_ULONG(&Entry->MessageAddressLow) != AddressLow ||
            READ_REGISTER_ULONG(&Entry->MessageAddressHigh) != AddressHigh ||
            READ_REGISTER_ULONG(&Entry->MessageData) != Data ||
            (READ_REGISTER_ULONG(&Entry->VectorControl) & PCI_MSIX_VECTOR_CONTROL_MASK))
        {
            DPRINT1("PCI PDO: MSI-X table entry %lu readback failed at 0x%I64x\n",
                    i,
                    TableAddress.QuadPart + i * sizeof(PCI_MSIX_TABLE_ENTRY));
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            goto CleanupMapping;
        }
    }

    PciPdoPointMsixTailAtFirst(TableMapping, ProgramCount, MapCount);

    Control |= PCI_MSIX_FLAGS_ENABLE;
    Control &= ~PCI_MSIX_FLAGS_MASKALL;
    if (PciPdoSetBusDataByOffset(DeviceExtension,
                                 &Control,
                                 Device->MsixCapability + PCI_MSIX_FLAGS,
                                 sizeof(Control)) != sizeof(Control) ||
        PciPdoGetBusDataByOffset(DeviceExtension,
                                 &ReadControl,
                                 Device->MsixCapability + PCI_MSIX_FLAGS,
                                 sizeof(ReadControl)) != sizeof(ReadControl) ||
        !(ReadControl & PCI_MSIX_FLAGS_ENABLE) ||
        (ReadControl & PCI_MSIX_FLAGS_MASKALL))
    {
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
        goto CleanupMapping;
    }

    Device->MsixControl = ReadControl;
    PciPdoRecordMsixRoutes(Device, TableMapping, ProgramCount);
    Status = STATUS_SUCCESS;

CleanupMapping:
    MmUnmapIoSpace(TableMapping, MapCount * sizeof(PCI_MSIX_TABLE_ENTRY));

CleanupDecode:
    if (!NT_SUCCESS(Status))
    {
        Control = Device->MsixControl | PCI_MSIX_FLAGS_MASKALL;
        PciPdoSetBusDataByOffset(DeviceExtension,
                                 &Control,
                                 Device->MsixCapability + PCI_MSIX_FLAGS,
                                 sizeof(Control));

        if (EnabledMemoryDecode)
        {
            PciPdoSetBusDataByOffset(DeviceExtension,
                                     &Command,
                                     FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                                     sizeof(Command));
        }
    }

    return Status;
}

static
PPCI_DEVICE
PciMsixConfigDevice(
    _In_ PVOID Context)
{
    PDEVICE_OBJECT DeviceObject = Context;
    PPDO_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;

    ASSERT(DeviceExtension->PciDevice != NULL);
    return DeviceExtension->PciDevice;
}

static
PPCI_MSIX_TABLE_ENTRY
PciMsixConfigEntry(
    _In_ PVOID Context,
    _In_ ULONG TableEntry)
{
    PPCI_DEVICE Device = PciMsixConfigDevice(Context);
    PPCI_MSIX_TABLE_ENTRY Table = Device->MsixConfigTable;

    if (Table == NULL || TableEntry >= Device->MsixTableSize)
        return NULL;

    return &Table[TableEntry];
}

static
NTSTATUS
NTAPI
PciMsixSetTableEntry(
    _In_ PVOID Context,
    _In_ ULONG TableEntry,
    _In_ ULONG MessageNumber)
{
    PPCI_DEVICE Device = PciMsixConfigDevice(Context);
    PPCI_MSIX_TABLE_ENTRY Entry = PciMsixConfigEntry(Context, TableEntry);
    PPCI_MSIX_ROUTE Route;
    ULONG Control;

    if (Entry == NULL || MessageNumber >= Device->MsixRouteCount)
        return STATUS_INVALID_PARAMETER;

    Route = (PPCI_MSIX_ROUTE)Device->MsixRoutes + MessageNumber;
    Control = READ_REGISTER_ULONG(&Entry->VectorControl);
    WRITE_REGISTER_ULONG(&Entry->VectorControl, Control | PCI_MSIX_VECTOR_CONTROL_MASK);
    WRITE_REGISTER_ULONG(&Entry->MessageAddressLow, Route->AddressLow);
    WRITE_REGISTER_ULONG(&Entry->MessageAddressHigh, Route->AddressHigh);
    WRITE_REGISTER_ULONG(&Entry->MessageData, Route->Data);
    WRITE_REGISTER_ULONG(&Entry->VectorControl, Control);
    Device->MsixEntryMessages[TableEntry] = MessageNumber;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PciMsixMaskTableEntry(
    _In_ PVOID Context,
    _In_ ULONG TableEntry)
{
    PPCI_MSIX_TABLE_ENTRY Entry = PciMsixConfigEntry(Context, TableEntry);

    if (Entry == NULL)
        return STATUS_INVALID_PARAMETER;

    WRITE_REGISTER_ULONG(&Entry->VectorControl,
                         READ_REGISTER_ULONG(&Entry->VectorControl) | PCI_MSIX_VECTOR_CONTROL_MASK);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PciMsixUnmaskTableEntry(
    _In_ PVOID Context,
    _In_ ULONG TableEntry)
{
    PPCI_MSIX_TABLE_ENTRY Entry = PciMsixConfigEntry(Context, TableEntry);

    if (Entry == NULL)
        return STATUS_INVALID_PARAMETER;

    WRITE_REGISTER_ULONG(&Entry->VectorControl,
                         READ_REGISTER_ULONG(&Entry->VectorControl) & ~PCI_MSIX_VECTOR_CONTROL_MASK);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PciMsixGetTableEntry(
    _In_ PVOID Context,
    _In_ ULONG TableEntry,
    _Out_ PULONG MessageNumber,
    _Out_ PBOOLEAN Masked)
{
    PPCI_DEVICE Device = PciMsixConfigDevice(Context);
    PPCI_MSIX_TABLE_ENTRY Entry = PciMsixConfigEntry(Context, TableEntry);

    if (Entry == NULL)
        return STATUS_INVALID_PARAMETER;

    *MessageNumber = Device->MsixEntryMessages[TableEntry];
    *Masked = (READ_REGISTER_ULONG(&Entry->VectorControl) & PCI_MSIX_VECTOR_CONTROL_MASK) != 0;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PciMsixGetTableSize(
    _In_ PVOID Context,
    _Out_ PULONG TableSize)
{
    PPCI_DEVICE Device = PciMsixConfigDevice(Context);

    if (Device->MsixConfigTable == NULL)
        return STATUS_INVALID_PARAMETER;

    *TableSize = Device->MsixTableSize;
    return STATUS_SUCCESS;
}

static
NTSTATUS
PciPdoGetMsixConfigInterface(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _Out_writes_bytes_(Size) PPCI_MSIX_TABLE_CONFIG_INTERFACE Interface,
    _In_ USHORT Size)
{
    PPCI_DEVICE Device = DeviceExtension->PciDevice;
    PHYSICAL_ADDRESS TableAddress;
    PVOID Table;

    PAGED_CODE();
    ASSERT(Size >= PCI_MSIX_TABLE_CONFIG_MINIMUM_SIZE);

    if (Device->MsixRoutes == NULL || Device->MsixRouteCount == 0)
        return STATUS_NOT_SUPPORTED;

    if (Device->MsixConfigTable == NULL)
    {
        if (!PciPdoGetMsixTableAddress(DeviceExtension, &TableAddress))
            return STATUS_INVALID_DEVICE_STATE;

        Table = MmMapIoSpace(TableAddress, Device->MsixTableSize * sizeof(PCI_MSIX_TABLE_ENTRY), MmNonCached);
        if (Table == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        if (InterlockedCompareExchangePointer(&Device->MsixConfigTable, Table, NULL) != NULL)
            MmUnmapIoSpace(Table, Device->MsixTableSize * sizeof(PCI_MSIX_TABLE_ENTRY));
    }

    Interface->Version = PCI_MSIX_TABLE_CONFIG_INTERFACE_VERSION;
    Interface->SetTableEntry = PciMsixSetTableEntry;
    Interface->MaskTableEntry = PciMsixMaskTableEntry;
    Interface->UnmaskTableEntry = PciMsixUnmaskTableEntry;
    if (Size >= sizeof(PCI_MSIX_TABLE_CONFIG_INTERFACE))
    {
        Interface->GetTableEntry = PciMsixGetTableEntry;
        Interface->GetTableSize = PciMsixGetTableSize;
        Interface->Size = sizeof(PCI_MSIX_TABLE_CONFIG_INTERFACE);
    }
    else
    {
        Interface->Size = PCI_MSIX_TABLE_CONFIG_MINIMUM_SIZE;
    }

    return STATUS_SUCCESS;
}

/*** PRIVATE *****************************************************************/

static NTSTATUS
PdoQueryDeviceText(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    UNICODE_STRING String;
    NTSTATUS Status;

    DPRINT("Called\n");

    DeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

    switch (IrpSp->Parameters.QueryDeviceText.DeviceTextType)
    {
        case DeviceTextDescription:
            Status = PciDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE,
                                               &DeviceExtension->DeviceDescription,
                                               &String);

            DPRINT("DeviceTextDescription\n");
            Irp->IoStatus.Information = (ULONG_PTR)String.Buffer;
            break;

        case DeviceTextLocationInformation:
            Status = PciDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE,
                                               &DeviceExtension->DeviceLocation,
                                               &String);

            DPRINT("DeviceTextLocationInformation\n");
            Irp->IoStatus.Information = (ULONG_PTR)String.Buffer;
            break;

        default:
            Irp->IoStatus.Information = 0;
            Status = STATUS_INVALID_PARAMETER;
            break;
    }

    return Status;
}


static NTSTATUS
PdoQueryId(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    UNICODE_STRING String;
    NTSTATUS Status;
    USHORT Segment = PciPdoGetSegment((PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension);

    DPRINT("Called (seg %u)\n", Segment);

    DeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

//    Irp->IoStatus.Information = 0;

    Status = STATUS_SUCCESS;

    RtlInitUnicodeString(&String, NULL);

    switch (IrpSp->Parameters.QueryId.IdType)
    {
        case BusQueryDeviceID:
            Status = PciDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE,
                                               &DeviceExtension->DeviceID,
                                               &String);

            DPRINT("DeviceID: %S\n", String.Buffer);

            Irp->IoStatus.Information = (ULONG_PTR)String.Buffer;
            break;

        case BusQueryHardwareIDs:
            Status = PciDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE,
                                               &DeviceExtension->HardwareIDs,
                                               &String);

            Irp->IoStatus.Information = (ULONG_PTR)String.Buffer;
            break;

        case BusQueryCompatibleIDs:
            Status = PciDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE,
                                               &DeviceExtension->CompatibleIDs,
                                               &String);

            Irp->IoStatus.Information = (ULONG_PTR)String.Buffer;
            break;

        case BusQueryInstanceID:
            Status = PciDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE,
                                               &DeviceExtension->InstanceID,
                                               &String);

            DPRINT("InstanceID: %S\n", String.Buffer);

            Irp->IoStatus.Information = (ULONG_PTR)String.Buffer;
            break;

        case BusQueryDeviceSerialNumber:
        default:
            Status = STATUS_NOT_IMPLEMENTED;
    }

    return Status;
}


static NTSTATUS
PdoQueryBusInformation(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    PPNP_BUS_INFORMATION BusInformation;

    UNREFERENCED_PARAMETER(IrpSp);
    DPRINT("Called\n");

    DeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    BusInformation = ExAllocatePoolWithTag(PagedPool, sizeof(PNP_BUS_INFORMATION), TAG_PCI);
    Irp->IoStatus.Information = (ULONG_PTR)BusInformation;
    if (BusInformation != NULL)
    {
        BusInformation->BusTypeGuid = GUID_BUS_TYPE_PCI;
        BusInformation->LegacyBusType = PCIBus;
        BusInformation->BusNumber = DeviceExtension->PciDevice->BusNumber;

        return STATUS_SUCCESS;
    }

    return STATUS_INSUFFICIENT_RESOURCES;
}


static
VOID
PdoCompleteWaitWake(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ NTSTATUS Status);

static
VOID
PdoMergePlatformWake(
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _Inout_ PDEVICE_CAPABILITIES DeviceCapabilities)
{
    ACPI_PCI_WAKE_INFORMATION Information;
    DEVICE_POWER_STATE DeviceWake;
    ULONG Index;

    DeviceExtension->SystemWake = DeviceCapabilities->SystemWake;

    if (!NT_SUCCESS(PciAcpiQueryWake(PciPdoGetSegment(DeviceExtension),
                                     DeviceExtension->PciDevice->BusNumber,
                                     DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                                     DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                                     &Information)))
    {
        return;
    }

    DeviceCapabilities->Removable = Information.Removable;
    DeviceCapabilities->EjectSupported = Information.EjectSupported;

    for (Index = PowerSystemSleeping1; Index < PowerSystemMaximum; Index++)
    {
        if (Information.DeviceState[Index] > PowerDeviceUnspecified && Information.DeviceState[Index] < PowerDeviceMaximum)
            DeviceCapabilities->DeviceState[Index] = (DEVICE_POWER_STATE)Information.DeviceState[Index];
    }

    if (Information.SystemWake <= PowerSystemWorking ||
        Information.DeviceWake <= PowerDeviceUnspecified ||
        Information.DeviceWake >= PowerDeviceMaximum)
    {
        return;
    }

    DeviceWake = (DEVICE_POWER_STATE)Information.DeviceWake;
    if (DeviceCapabilities->DeviceWake != PowerDeviceUnspecified && DeviceCapabilities->DeviceWake < DeviceWake)
        DeviceWake = DeviceCapabilities->DeviceWake;

    if (DeviceExtension->AcpiWakeIrp == NULL)
    {
        DeviceExtension->AcpiWakeWorkItem = IoAllocateWorkItem(DeviceExtension->Common.DeviceObject);
        DeviceExtension->AcpiWakeIrp = DeviceExtension->AcpiWakeWorkItem ? PciAcpiAllocateWakeIrp() : NULL;
        if (DeviceExtension->AcpiWakeIrp == NULL)
        {
            if (DeviceExtension->AcpiWakeWorkItem)
                IoFreeWorkItem(DeviceExtension->AcpiWakeWorkItem);
            DeviceExtension->AcpiWakeWorkItem = NULL;
            return;
        }
    }

    DeviceCapabilities->SystemWake = (SYSTEM_POWER_STATE)Information.SystemWake;
    DeviceCapabilities->DeviceWake = DeviceWake;
    DeviceCapabilities->WakeFromD0 = TRUE;
    DeviceCapabilities->WakeFromD1 = DeviceCapabilities->DeviceD1 && DeviceWake >= PowerDeviceD1;
    DeviceCapabilities->WakeFromD2 = DeviceCapabilities->DeviceD2 && DeviceWake >= PowerDeviceD2;
    DeviceCapabilities->WakeFromD3 = DeviceWake >= PowerDeviceD3;
    DeviceExtension->SystemWake = DeviceCapabilities->SystemWake;
}

static
NTSTATUS
PdoQueryCapabilities(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    PDEVICE_CAPABILITIES DeviceCapabilities;
    PPCI_DEVICE Device;
    DEVICE_POWER_STATE DeviceWake;
    USHORT PmCapabilities;
    ULONG DeviceNumber, FunctionNumber, Index;
    ULONG BytesRead;

    UNREFERENCED_PARAMETER(Irp);
    DPRINT("Called\n");

    DeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    DeviceCapabilities = IrpSp->Parameters.DeviceCapabilities.Capabilities;

    if (DeviceCapabilities == NULL ||
        DeviceCapabilities->Size < sizeof(DEVICE_CAPABILITIES))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (DeviceCapabilities->Version != 1)
        return STATUS_REVISION_MISMATCH;

    Device = DeviceExtension->PciDevice;
    if (Device == NULL)
        return STATUS_NO_SUCH_DEVICE;

    DeviceNumber = Device->SlotNumber.u.bits.DeviceNumber;
    FunctionNumber = Device->SlotNumber.u.bits.FunctionNumber;

    DeviceCapabilities->UniqueID = FALSE;
    DeviceCapabilities->Address = ((DeviceNumber << 16) & 0xFFFF0000) + (FunctionNumber & 0xFFFF);
    DeviceCapabilities->UINumber = MAXULONG; /* FIXME */

    /* Windows 11 records 0xC0 (raw device OK, surprise removal OK) for a host bridge and nothing for other functions */
    if (Device->PciConfig.BaseClass == PCI_CLASS_BRIDGE_DEV &&
        Device->PciConfig.SubClass == PCI_SUBCLASS_BR_HOST)
    {
        DeviceCapabilities->RawDeviceOK = TRUE;
        DeviceCapabilities->SurpriseRemovalOK = TRUE;
    }

    /*
     * A PCI PDO always maps S0 to D0. Keep the sleep-state mapping
     * conservative until the root bridge supplies platform-specific data.
     */
    DeviceCapabilities->DeviceState[PowerSystemUnspecified] = PowerDeviceUnspecified;
    DeviceCapabilities->DeviceState[PowerSystemWorking] = PowerDeviceD0;
    for (Index = PowerSystemSleeping1; Index < PowerSystemMaximum; Index++)
        DeviceCapabilities->DeviceState[Index] = PowerDeviceD3;

    DeviceCapabilities->DeviceD1 = FALSE;
    DeviceCapabilities->DeviceD2 = FALSE;
    DeviceCapabilities->WakeFromD0 = FALSE;
    DeviceCapabilities->WakeFromD1 = FALSE;
    DeviceCapabilities->WakeFromD2 = FALSE;
    DeviceCapabilities->WakeFromD3 = FALSE;
    DeviceCapabilities->SystemWake = PowerSystemUnspecified;
    DeviceCapabilities->DeviceWake = PowerDeviceUnspecified;
    DeviceCapabilities->D1Latency = 0;
    DeviceCapabilities->D2Latency = 0;
    DeviceCapabilities->D3Latency = 0;

    PciPdoCacheMsiInfo(DeviceExtension);
    if (Device->PmCapability == 0)
        goto Platform;

    BytesRead = PciPdoGetBusDataByOffset(DeviceExtension,
                                         &PmCapabilities,
                                         Device->PmCapability + PCI_PM_PMC,
                                         sizeof(PmCapabilities));
    if (BytesRead != sizeof(PmCapabilities))
        goto Platform;

    DeviceCapabilities->DeviceD1 = !!(PmCapabilities & PCI_PM_CAP_D1);
    DeviceCapabilities->DeviceD2 = !!(PmCapabilities & PCI_PM_CAP_D2);
    DeviceCapabilities->WakeFromD0 = !!(PmCapabilities & PCI_PM_CAP_PME_D0);
    DeviceCapabilities->WakeFromD1 =
        DeviceCapabilities->DeviceD1 && !!(PmCapabilities & PCI_PM_CAP_PME_D1);
    DeviceCapabilities->WakeFromD2 =
        DeviceCapabilities->DeviceD2 && !!(PmCapabilities & PCI_PM_CAP_PME_D2);
    DeviceCapabilities->WakeFromD3 = !!(PmCapabilities & PCI_PM_CAP_PME_D3);

    DeviceWake = PowerDeviceUnspecified;
    if (DeviceCapabilities->WakeFromD0)
        DeviceWake = PowerDeviceD0;
    if (DeviceCapabilities->WakeFromD1)
        DeviceWake = PowerDeviceD1;
    if (DeviceCapabilities->WakeFromD2)
        DeviceWake = PowerDeviceD2;
    if (DeviceCapabilities->WakeFromD3)
        DeviceWake = PowerDeviceD3;

    DeviceCapabilities->DeviceWake = DeviceWake;
    if (DeviceWake != PowerDeviceUnspecified)
        DeviceCapabilities->SystemWake = PowerSystemWorking;

    /* PCI Bus Power Management Interface Specification maximum latencies. */
    DeviceCapabilities->D1Latency = 0;
    DeviceCapabilities->D2Latency = 2;
    DeviceCapabilities->D3Latency = 100;

Platform:
    PdoMergePlatformWake(DeviceExtension, DeviceCapabilities);
    return STATUS_SUCCESS;
}

typedef struct _PCI_PDO_BAR_PROBE
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    ULONG Offset;
    PULONG OriginalValue;
    PULONG NewValue;
} PCI_PDO_BAR_PROBE, *PPCI_PDO_BAR_PROBE;

static
BOOLEAN
PdoIsOnDebugPath(
    _In_ PPCI_DEVICE PciDevice)
{
    ULONG i;

    if (PciDevice->IsDebuggingDevice)
        return TRUE;

    if (!HasDebuggingDevice || PCI_CONFIGURATION_TYPE(&PciDevice->PciConfig) != PCI_BRIDGE_TYPE)
        return FALSE;

    for (i = 0; i < RTL_NUMBER_OF(PciDebuggingDevice); i++)
    {
        if (PciDebuggingDevice[i].InUse &&
            PciDebuggingDevice[i].BusNumber >= PciDevice->PciConfig.u.type1.SecondaryBus &&
            PciDebuggingDevice[i].BusNumber <= PciDevice->PciConfig.u.type1.SubordinateBus)
        {
            return TRUE;
        }
    }

    return FALSE;
}

/* With decoding on, the function would claim the all-ones address until the original value is back */
static
NTSTATUS
NTAPI
PdoProbePciBar(
    _In_ PVOID Context,
    _In_opt_ PVOID Parameter2)
{
    PPCI_PDO_BAR_PROBE Probe = (PPCI_PDO_BAR_PROBE)Context;
    PPDO_DEVICE_EXTENSION DeviceExtension = Probe->DeviceExtension;
    PPCI_DEVICE PciDevice = DeviceExtension->PciDevice;
    ULONG AllOnes = MAXULONG;
    USHORT Command;
    USHORT QuietCommand;
    BOOLEAN Probed;
    BOOLEAN Restored;

    UNREFERENCED_PARAMETER(Parameter2);

    if (PciPdoGetBusDataByOffset(DeviceExtension,
                                 &Command,
                                 FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                                 sizeof(Command)) != sizeof(Command))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    QuietCommand = Command & ~(PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE);
    /* A host bridge carries the processor's own accesses and keeps decoding */
    if (PciDevice->PciConfig.BaseClass == PCI_CLASS_BRIDGE_DEV &&
        PciDevice->PciConfig.SubClass == PCI_SUBCLASS_BR_HOST)
    {
        QuietCommand = Command;
    }
    if (QuietCommand != Command &&
        PciPdoSetBusDataByOffset(DeviceExtension,
                                 &QuietCommand,
                                 FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                                 sizeof(QuietCommand)) != sizeof(QuietCommand))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    Probed = PciPdoSetBusDataByOffset(DeviceExtension, &AllOnes, Probe->Offset, sizeof(ULONG)) == sizeof(ULONG) &&
             PciPdoGetBusDataByOffset(DeviceExtension, Probe->NewValue, Probe->Offset, sizeof(ULONG)) == sizeof(ULONG);
    Restored = PciPdoSetBusDataByOffset(DeviceExtension, Probe->OriginalValue, Probe->Offset, sizeof(ULONG)) == sizeof(ULONG);

    if (QuietCommand != Command &&
        PciPdoSetBusDataByOffset(DeviceExtension,
                                 &Command,
                                 FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                                 sizeof(Command)) != sizeof(Command))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    return (Probed && Restored) ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

static BOOLEAN
PdoReadPciBar(PPDO_DEVICE_EXTENSION DeviceExtension,
              ULONG Offset,
              PULONG OriginalValue,
              PULONG NewValue)
{
    PPCI_DEVICE PciDevice = DeviceExtension->PciDevice;
    ULONG Index = (Offset - FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses)) / sizeof(ULONG);
    ULONG Size;
    PCI_PDO_BAR_PROBE Probe;
    NTSTATUS Status;
    USHORT Segment = PciPdoGetSegment(DeviceExtension);

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Offset >= FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses));
    ASSERT((Offset % sizeof(ULONG)) == 0);
    ASSERT(Index < PCI_TYPE0_ADDRESSES);

    /* Read the original value */
    Size = PciPdoGetBusDataByOffset(DeviceExtension,
                                    OriginalValue,
                                    Offset,
                                    sizeof(ULONG));
    if (Size != sizeof(ULONG))
    {
        DPRINT1("Wrong size %lu (seg %u)\n", Size, Segment);
        return FALSE;
    }

    /* A started function keeps decoding while it is queried again, so its registers are sized once */
    if (PciDevice->BarSizeValid & (1 << Index))
    {
        *NewValue = PciDevice->BarSize[Index];
        return TRUE;
    }

    Probe.DeviceExtension = DeviceExtension;
    Probe.Offset = Offset;
    Probe.OriginalValue = OriginalValue;
    Probe.NewValue = NewValue;

    /* The debugger reaches its device from any processor, so every processor waits while it stops decoding */
    if (PdoIsOnDebugPath(PciDevice))
        Status = PciExecuteIpiConfig(PdoProbePciBar, &Probe, NULL);
    else
        Status = PdoProbePciBar(&Probe, NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Cannot size the register at offset 0x%lx (seg %u): 0x%lx\n", Offset, Segment, Status);
        return FALSE;
    }

    PciDevice->BarSize[Index] = *NewValue;
    PciDevice->BarSizeValid |= (UCHAR)(1 << Index);
    return TRUE;
}

static BOOLEAN
PdoGetRangeLength(PPDO_DEVICE_EXTENSION DeviceExtension,
                  UCHAR Bar,
                  PULONGLONG Base,
                  PULONGLONG Length,
                  PULONG Flags,
                  PUCHAR NextBar,
                  PULONGLONG MaximumAddress)
{
    union {
        struct {
            ULONG Bar0;
            ULONG Bar1;
        } Bars;
        ULONGLONG Bar;
    } OriginalValue;
    union {
        struct {
            ULONG Bar0;
            ULONG Bar1;
        } Bars;
        ULONGLONG Bar;
    } NewValue;
    ULONG Offset;
    ULONGLONG Size;

    /* Compute the offset of this BAR in PCI config space */
    Offset = 0x10 + Bar * 4;

    /* Assume this is a 32-bit BAR until we find wrong */
    *NextBar = Bar + 1;

    /* Initialize BAR values to zero */
    OriginalValue.Bar = 0ULL;
    NewValue.Bar = 0ULL;

    /* Read the first BAR */
    if (!PdoReadPciBar(DeviceExtension, Offset,
                       &OriginalValue.Bars.Bar0,
                       &NewValue.Bars.Bar0))
    {
        return FALSE;
    }

    /* Check if this is a memory BAR */
    if (!(OriginalValue.Bars.Bar0 & PCI_ADDRESS_IO_SPACE))
    {
        /* Write the maximum address if the caller asked for it */
        if (MaximumAddress != NULL)
        {
            if ((OriginalValue.Bars.Bar0 & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_32BIT)
            {
                *MaximumAddress = 0x00000000FFFFFFFFULL;
            }
            else if ((OriginalValue.Bars.Bar0 & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_20BIT)
            {
                *MaximumAddress = 0x00000000000FFFFFULL;
            }
            else if ((OriginalValue.Bars.Bar0 & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT)
            {
                *MaximumAddress = 0xFFFFFFFFFFFFFFFFULL;
            }
        }

        /* Check if this is a 64-bit BAR */
        if ((OriginalValue.Bars.Bar0 & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT)
        {
            /* We've now consumed the next BAR too */
            *NextBar = Bar + 2;

            /* Read the next BAR */
            if (!PdoReadPciBar(DeviceExtension, Offset + 4,
                               &OriginalValue.Bars.Bar1,
                               &NewValue.Bars.Bar1))
            {
                return FALSE;
            }
        }
    }
    else
    {
        /* Write the maximum I/O port address */
        if (MaximumAddress != NULL)
        {
            *MaximumAddress = 0x00000000FFFFFFFFULL;
        }
    }

    if (NewValue.Bar == 0)
    {
        DPRINT("Unused address register\n");
        *Base = 0;
        *Length = 0;
        *Flags = 0;
        return TRUE;
    }

    *Base = ((OriginalValue.Bar & PCI_ADDRESS_IO_SPACE)
             ? (OriginalValue.Bar & PCI_ADDRESS_IO_ADDRESS_MASK_64)
             : (OriginalValue.Bar & PCI_ADDRESS_MEMORY_ADDRESS_MASK_64));

    Size = (NewValue.Bar & PCI_ADDRESS_IO_SPACE)
           ? (NewValue.Bar & PCI_ADDRESS_IO_ADDRESS_MASK_64)
           : (NewValue.Bar & PCI_ADDRESS_MEMORY_ADDRESS_MASK_64);
    *Length = Size & ~(Size - 1);

    *Flags = (OriginalValue.Bar & PCI_ADDRESS_IO_SPACE)
             ? (OriginalValue.Bar & ~PCI_ADDRESS_IO_ADDRESS_MASK_64)
             : (OriginalValue.Bar & ~PCI_ADDRESS_MEMORY_ADDRESS_MASK_64);

    return TRUE;
}


UCHAR
PciPdoRoutedInterruptLine(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ UCHAR InterruptPin,
    _In_ UCHAR InterruptLine)
{
#ifdef HAL_PCI_HAS_ROUTED_INTERRUPT_QUERY
    PPDO_DEVICE_EXTENSION CurrentExtension = DeviceExtension;
    PFDO_DEVICE_EXTENSION CurrentFdoExtension;
    UCHAR CurrentPin = InterruptPin;
    ULONG Gsi = 0;
    ULONG Depth = 0;

    while (CurrentExtension && CurrentPin != 0 && Depth < PCI_MAX_BRIDGE_NUMBER)
    {
        if (HalQueryPciRoutedInterrupt(PciPdoGetSegment(CurrentExtension), CurrentExtension->PciDevice->BusNumber, CurrentExtension->PciDevice->SlotNumber.u.bits.DeviceNumber, CurrentExtension->PciDevice->SlotNumber.u.bits.FunctionNumber, CurrentPin, &Gsi) && Gsi != 0 && Gsi < 0xFF)
        {
            if (Depth != 0)
            {
                DPRINT("PCI PDO: _PRT routes %02x:%02x.%u INT%c# through %02x:%02x.%u INT%c# to GSI %lu (line was %u)\n",
                        (UCHAR)DeviceExtension->PciDevice->BusNumber,
                        DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                        DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                        'A' + InterruptPin - 1,
                        (UCHAR)CurrentExtension->PciDevice->BusNumber,
                        CurrentExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                        CurrentExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                        'A' + CurrentPin - 1,
                        Gsi,
                        InterruptLine);
            }
            else if ((UCHAR)Gsi != InterruptLine)
            {
                DPRINT("PCI PDO: _PRT routes %02x:%02x.%u INT%c# to GSI %lu (line was %u)\n",
                        (UCHAR)DeviceExtension->PciDevice->BusNumber,
                        DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                        DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                        'A' + InterruptPin - 1,
                        Gsi,
                        InterruptLine);
            }

            return (UCHAR)Gsi;
        }

        if (!CurrentExtension->Fdo)
            break;

        CurrentFdoExtension = (PFDO_DEVICE_EXTENSION)CurrentExtension->Fdo->DeviceExtension;
        if (!CurrentFdoExtension || !CurrentFdoExtension->ParentPdo)
            break;

        CurrentPin = (UCHAR)(((CurrentPin - 1 + CurrentExtension->PciDevice->SlotNumber.u.bits.DeviceNumber) & 3) + 1);
        CurrentExtension = CurrentFdoExtension->ParentPdo;
        Depth++;
    }
#endif

#ifdef HAL_PCI_FIRMWARE_ROUTING_AUTHORITATIVE
    /* The platform firmware map is authoritative. A config-space
     * InterruptLine value is only a placeholder until that map is applied. */
    return 0;
#endif

    return InterruptLine;
}


#define PCI_MAX_BASE_RESOURCE_DESCRIPTORS 64

/*
 * Fills the length, alignment and address range of a memory requirement,
 * choosing the ordinary or the large-memory descriptor as the length needs.
 * The caller has already set the flags that describe the window itself; only
 * the size-class bits are added here.
 */
static
VOID
PciPdoSetMemoryRequirement(
    _Inout_ PIO_RESOURCE_DESCRIPTOR Descriptor,
    _In_ ULONGLONG Length,
    _In_ ULONGLONG Alignment,
    _In_ ULONGLONG Minimum,
    _In_ ULONGLONG Maximum)
{
    if (Length <= MAXULONG)
    {
        Descriptor->Type = CmResourceTypeMemory;
        Descriptor->u.Memory.Length = (ULONG)Length;
        Descriptor->u.Memory.Alignment = (ULONG)Alignment;
        Descriptor->u.Memory.MinimumAddress.QuadPart = Minimum;
        Descriptor->u.Memory.MaximumAddress.QuadPart = Maximum;
        return;
    }

    /* The length picks the encoding; an alignment finer than its unit is rounded up, which only tightens it */
    Descriptor->Type = CmResourceTypeMemoryLarge;
    if (Length <= CM_RESOURCE_MEMORY_LARGE_40_MAXLEN && (Length & 0xFF) == 0)
    {
        Alignment = (Alignment + 0xFF) & ~0xFFULL;
        Descriptor->Flags |= CM_RESOURCE_MEMORY_LARGE_40;
        Descriptor->u.Memory40.Length40 = (ULONG)(Length >> 8);
        Descriptor->u.Memory40.Alignment40 = (ULONG)(Alignment >> 8);
        Descriptor->u.Memory40.MinimumAddress.QuadPart = Minimum;
        Descriptor->u.Memory40.MaximumAddress.QuadPart = Maximum;
        ASSERT(((ULONGLONG)Descriptor->u.Memory40.Length40 << 8) == Length);
    }
    else if (Length <= CM_RESOURCE_MEMORY_LARGE_48_MAXLEN && (Length & 0xFFFF) == 0)
    {
        Alignment = (Alignment + 0xFFFF) & ~0xFFFFULL;
        Descriptor->Flags |= CM_RESOURCE_MEMORY_LARGE_48;
        Descriptor->u.Memory48.Length48 = (ULONG)(Length >> 16);
        Descriptor->u.Memory48.Alignment48 = (ULONG)(Alignment >> 16);
        Descriptor->u.Memory48.MinimumAddress.QuadPart = Minimum;
        Descriptor->u.Memory48.MaximumAddress.QuadPart = Maximum;
        ASSERT(((ULONGLONG)Descriptor->u.Memory48.Length48 << 16) == Length);
    }
    else
    {
        ASSERT((Length & 0xFFFFFFFFULL) == 0);
        Alignment = (Alignment + 0xFFFFFFFFULL) & ~0xFFFFFFFFULL;
        Descriptor->Flags |= CM_RESOURCE_MEMORY_LARGE_64;
        Descriptor->u.Memory64.Length64 = (ULONG)(Length >> 32);
        Descriptor->u.Memory64.Alignment64 = (ULONG)(Alignment >> 32);
        Descriptor->u.Memory64.MinimumAddress.QuadPart = Minimum;
        Descriptor->u.Memory64.MaximumAddress.QuadPart = Maximum;
    }
}

static
VOID
PciPdoInitializeBarRequirement(
    _Out_ PIO_RESOURCE_DESCRIPTOR Descriptor,
    _In_ UCHAR Option,
    _In_ ULONGLONG Minimum,
    _In_ ULONGLONG Maximum,
    _In_ ULONGLONG Length,
    _In_ ULONG Flags)
{
    ULONGLONG Alignment = (Option == IO_RESOURCE_PREFERRED) ? 1 : Length;

    RtlZeroMemory(Descriptor, sizeof(*Descriptor));
    Descriptor->Option = Option;
    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;

    if (Flags & PCI_ADDRESS_IO_SPACE)
    {
        Descriptor->Type = CmResourceTypePort;
        Descriptor->Flags = CM_RESOURCE_PORT_IO |
                            CM_RESOURCE_PORT_16_BIT_DECODE |
                            CM_RESOURCE_PORT_POSITIVE_DECODE |
                            CM_RESOURCE_PORT_BAR;
        Descriptor->u.Port.Length = (ULONG)Length;
        Descriptor->u.Port.Alignment = (ULONG)Alignment;
        Descriptor->u.Port.MinimumAddress.QuadPart = Minimum;
        Descriptor->u.Port.MaximumAddress.QuadPart = Maximum;
        return;
    }

    /*
     * A length of 4 GB or more does not fit the ordinary descriptor, so it is
     * published as a large-memory requirement instead.  A discrete graphics
     * adapter that exposes its whole video memory through one aperture needs
     * this: dropping the requirement starts the device with no frame buffer.
     */
    Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE |
                        CM_RESOURCE_MEMORY_BAR |
        ((Flags & PCI_ADDRESS_MEMORY_PREFETCHABLE) ? CM_RESOURCE_MEMORY_PREFETCHABLE : 0);
    PciPdoSetMemoryRequirement(Descriptor, Length, Alignment, Minimum, Maximum);
}

static
ULONGLONG
PciPdoPreferredBarBase(
    _In_opt_ PFDO_DEVICE_EXTENSION FdoExtension,
    _In_ ULONGLONG Base,
    _In_ ULONGLONG Length,
    _In_ ULONG Flags,
    _In_ BOOLEAN DecodeEnabled)
{
    PPCI_ADDRESS_WINDOW Windows;
    ULONG WindowCount;
    ULONG i;

    if (DecodeEnabled)
        return Base;

    if (!FdoExtension || Base == 0 || Length == 0 || Base > MAXULONGLONG - (Length - 1))
        return 0;

    if (Flags & PCI_ADDRESS_IO_SPACE)
    {
        Windows = FdoExtension->IoWindows;
        WindowCount = FdoExtension->IoWindowCount;
    }
    else
    {
        Windows = FdoExtension->MemoryWindows;
        WindowCount = FdoExtension->MemoryWindowCount;
    }

    for (i = 0; i < WindowCount; i++)
    {
        if (Base >= Windows[i].Start && Base + Length - 1 <= Windows[i].End)
            return Base;
    }

    return 0;
}

static
PIO_RESOURCE_DESCRIPTOR
PciPdoAppendBarRequirements(
    _In_opt_ PFDO_DEVICE_EXTENSION FdoExtension,
    _Inout_ PIO_RESOURCE_DESCRIPTOR Descriptor,
    _In_ PIO_RESOURCE_DESCRIPTOR DescriptorEnd,
    _In_ ULONGLONG Base,
    _In_ ULONGLONG Length,
    _In_ ULONG Flags,
    _In_ ULONGLONG MaximumAddress)
{
    PPCI_ADDRESS_WINDOW Windows;
    ULONG WindowCount;
    ULONG i;
    BOOLEAN AddedAlternative = FALSE;
    BOOLEAN HasPreferred = (Base != 0);
    BOOLEAN IsLegacyMemoryBar = !(Flags & PCI_ADDRESS_IO_SPACE) && ((Flags & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_20BIT);
    BOOLEAN Is64BitBar = !(Flags & PCI_ADDRESS_IO_SPACE) && ((Flags & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT);
    ULONG Pass;

    if (Length == 0)
        return Descriptor;

    if (HasPreferred && Descriptor < DescriptorEnd)
    {
        PciPdoInitializeBarRequirement(Descriptor++, IO_RESOURCE_PREFERRED, Base, Base + Length - 1, Length, Flags);
    }

    if (FdoExtension)
    {
        if (Flags & PCI_ADDRESS_IO_SPACE)
        {
            Windows = FdoExtension->IoWindows;
            WindowCount = FdoExtension->IoWindowCount;
        }
        else
        {
            Windows = FdoExtension->MemoryWindows;
            WindowCount = FdoExtension->MemoryWindowCount;
        }
    }
    else
    {
        Windows = NULL;
        WindowCount = 0;
    }

    for (Pass = 0; Pass < 2; Pass++)
    for (i = 0; i < WindowCount && Descriptor < DescriptorEnd; i++)
    {
        ULONGLONG Minimum = Windows[i].Start;
        ULONGLONG Maximum = Windows[i].End;
        ULONGLONG AlignmentMask = Length - 1;
        BOOLEAN HighWindow = (Windows[i].Start >= 0x100000000ULL);

        if (Is64BitBar ? ((Pass == 0) != HighWindow) : (Pass == 0))
            continue;

        if (!(Flags & PCI_ADDRESS_IO_SPACE) && Windows[i].Prefetchable && !(Flags & PCI_ADDRESS_MEMORY_PREFETCHABLE))
            continue;

        /* The root bridge also publishes the VGA and option-ROM apertures
         * below 1 MiB.  Only a 20-bit memory BAR may be placed there; an
         * ordinary 32/64-bit BAR must use a real PCI memory aperture. */
        if (!(Flags & PCI_ADDRESS_IO_SPACE) && !IsLegacyMemoryBar && Minimum < 0x100000)
            Minimum = 0x100000;

        if (Maximum > MaximumAddress)
            Maximum = MaximumAddress;

        if (Minimum > MAXULONGLONG - AlignmentMask)
            continue;

        Minimum = (Minimum + AlignmentMask) & ~AlignmentMask;
        if (Minimum == 0)
            Minimum = Length;

        if (Minimum > Maximum || AlignmentMask > Maximum - Minimum)
            continue;

        PciPdoInitializeBarRequirement(Descriptor++, (!HasPreferred && !AddedAlternative) ? 0 : IO_RESOURCE_ALTERNATIVE, Minimum, Maximum, Length, Flags);
        AddedAlternative = TRUE;
    }

    /* Legacy firmware and non-ACPI buses may not publish parent apertures. */
    if (WindowCount == 0 && Descriptor < DescriptorEnd)
    {
        ULONGLONG Minimum = Length;

        if (!(Flags & PCI_ADDRESS_IO_SPACE) && !IsLegacyMemoryBar && Minimum < 0x100000)
            Minimum = 0x100000;
        PciPdoInitializeBarRequirement(Descriptor++, HasPreferred ? IO_RESOURCE_ALTERNATIVE : 0, Minimum, MaximumAddress, Length, Flags);
    }

    return Descriptor;
}


static
BOOLEAN
PciPdoSizeSecondaryMemory(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ PPCI_COMMON_CONFIG BridgeConfig,
    _Out_ PULONGLONG WindowLength,
    _Out_ PULONGLONG WindowAlignment)
{
    USHORT Segment = PciPdoGetSegment(DeviceExtension);
    ULONG Bus = BridgeConfig->u.type1.SecondaryBus;
    UCHAR PortType = PciPdoExpressPortType(DeviceExtension);
    ULONG DeviceCount = (PortType == PciExpressRootPort || PortType == PciExpressDownstreamSwitchPort) ? 1 : PCI_MAX_DEVICES;
    ULONGLONG Total = 0, Largest = 0;
    PCI_SLOT_NUMBER Slot;
    ULONG Device, Function, FunctionCount, Offset, Original[2], Probe[2], AllOnes = MAXULONG;
    USHORT VendorId, Command, Quiet;
    UCHAR HeaderType;
    ULONGLONG Size;

    if (Bus == 0 || Bus <= DeviceExtension->PciDevice->BusNumber)
        return FALSE;
    Slot.u.AsULONG = 0;
    for (Device = 0; Device < DeviceCount; ++Device)
    {
        FunctionCount = 1;
        for (Function = 0; Function < FunctionCount; ++Function)
        {
            Slot.u.bits.DeviceNumber = Device;
            Slot.u.bits.FunctionNumber = Function;
            if (PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &VendorId, FIELD_OFFSET(PCI_COMMON_CONFIG, VendorID), sizeof(VendorId)) != sizeof(VendorId) ||
                VendorId == PCI_INVALID_VENDORID || VendorId == 0)
                continue;
            if (PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &HeaderType, FIELD_OFFSET(PCI_COMMON_CONFIG, HeaderType), sizeof(HeaderType)) != sizeof(HeaderType))
                continue;
            if (Function == 0 && (HeaderType & PCI_MULTIFUNCTION))
                FunctionCount = PCI_MAX_FUNCTION;
            if ((HeaderType & ~PCI_MULTIFUNCTION) != PCI_DEVICE_TYPE)
            {
                /* TODO: size the windows of bridges below a bridge whose own window is closed */
                continue;
            }
            if (PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &Command, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(Command)) != sizeof(Command))
                continue;
            Quiet = Command & ~(PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE);
            PciHalWriteConfig(Segment, Bus, Slot.u.AsULONG, &Quiet, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(Quiet));
            for (Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses);
                 Offset < FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CIS);
                 Offset += sizeof(ULONG))
            {
                Original[1] = Probe[1] = 0;
                PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &Original[0], Offset, sizeof(ULONG));
                if (Original[0] & PCI_ADDRESS_IO_SPACE)
                    continue;
                PciHalWriteConfig(Segment, Bus, Slot.u.AsULONG, &AllOnes, Offset, sizeof(ULONG));
                PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &Probe[0], Offset, sizeof(ULONG));
                PciHalWriteConfig(Segment, Bus, Slot.u.AsULONG, &Original[0], Offset, sizeof(ULONG));
                if ((Original[0] & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT)
                {
                    Offset += sizeof(ULONG);
                    if (Offset >= FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CIS))
                        break;
                    PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &Original[1], Offset, sizeof(ULONG));
                    PciHalWriteConfig(Segment, Bus, Slot.u.AsULONG, &AllOnes, Offset, sizeof(ULONG));
                    PciHalReadConfig(Segment, Bus, Slot.u.AsULONG, &Probe[1], Offset, sizeof(ULONG));
                    PciHalWriteConfig(Segment, Bus, Slot.u.AsULONG, &Original[1], Offset, sizeof(ULONG));
                }
                else
                {
                    Probe[1] = MAXULONG;
                }
                Size = (((ULONGLONG)Probe[1] << 32) | Probe[0]) & PCI_ADDRESS_MEMORY_ADDRESS_MASK_64;
                Size &= ~(Size - 1);
                if (Size == 0 || Size > 0x80000000ULL)
                    continue;
                Total += Size;
                Largest = max(Largest, Size);
            }
            PciHalWriteConfig(Segment, Bus, Slot.u.AsULONG, &Command, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(Command));
        }
    }
    if (Total == 0)
        return FALSE;
    *WindowAlignment = max(Largest, 0x100000ULL);
    *WindowLength = (Total + 0xFFFFFULL) & ~0xFFFFFULL;
    return TRUE;
}

static
PIO_RESOURCE_DESCRIPTOR
PciPdoAppendBridgeWindowRequirements(
    _In_ PFDO_DEVICE_EXTENSION FdoExtension,
    _Inout_ PIO_RESOURCE_DESCRIPTOR Descriptor,
    _In_ PIO_RESOURCE_DESCRIPTOR DescriptorEnd,
    _In_ ULONGLONG Length,
    _In_ ULONGLONG Alignment)
{
    BOOLEAN Added = FALSE;
    ULONGLONG Minimum, Maximum;
    ULONG i;

    for (i = 0; i < FdoExtension->MemoryWindowCount && Descriptor < DescriptorEnd; ++i)
    {
        if (FdoExtension->MemoryWindows[i].Prefetchable)
            continue;
        Minimum = max(FdoExtension->MemoryWindows[i].Start, 0x100000ULL);
        Maximum = min(FdoExtension->MemoryWindows[i].End, 0xFFFFFFFFULL);
        if (Minimum > MAXULONGLONG - (Alignment - 1))
            continue;
        Minimum = (Minimum + Alignment - 1) & ~(Alignment - 1);
        if (Minimum > Maximum || Length - 1 > Maximum - Minimum)
            continue;
        RtlZeroMemory(Descriptor, sizeof(*Descriptor));
        Descriptor->Option = Added ? IO_RESOURCE_ALTERNATIVE : 0;
        Descriptor->Type = CmResourceTypeMemory;
        Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
        Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_WINDOW_DECODE;
        Descriptor->u.Memory.Length = (ULONG)Length;
        Descriptor->u.Memory.Alignment = (ULONG)Alignment;
        Descriptor->u.Memory.MinimumAddress.QuadPart = (LONGLONG)Minimum;
        Descriptor->u.Memory.MaximumAddress.QuadPart = (LONGLONG)Maximum;
        Descriptor++;
        Added = TRUE;
    }
    return Descriptor;
}

static NTSTATUS
PdoQueryResourceRequirements(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    PCI_COMMON_CONFIG PciConfig;
    PIO_RESOURCE_REQUIREMENTS_LIST ResourceList;
    PIO_RESOURCE_DESCRIPTOR Descriptor;
    ULONG Size;
    ULONG ListSize;
    UCHAR Bar;
    ULONGLONG Base;
    ULONGLONG Length;
    ULONG Flags;
    ULONGLONG MaximumAddress;
    BOOLEAN HasMsi;
    BOOLEAN HasMsix;
    BOOLEAN AllowMsi;
    BOOLEAN AllowMsix;
    UCHAR InterruptPin;
    UCHAR LegacyLine;
    ULONG MsixMessageCount;
    UCHAR MsiMessageCount;
    ULONG MessageNumberLimit;
    BOOLEAN MemDecode = FALSE;
    BOOLEAN IoDecode = FALSE;
    UCHAR ReqBarIndex;
    ULONG BaseDescriptorCount;
    IO_RESOURCE_DESCRIPTOR BaseDescriptors[PCI_MAX_BASE_RESOURCE_DESCRIPTORS];
    ULONG RequirementsBusNumber;
    ULONGLONG WindowLength, WindowAlignment;
    BOOLEAN MsixOption;
    BOOLEAN MsiOption;
    BOOLEAN LegacyOption;
    BOOLEAN InterruptResourcesAllowed;
    ULONG OptionCount, ListCount;
    BOOLEAN SingleInterruptList;
    SIZE_T AllocationSize;
    PUCHAR ListPtr;
    ULONG OptionIndex;
    ULONG CurrentCount;
    ULONG InterruptCount;
    ULONG MessageIndex;
    typedef enum _PCI_INTERRUPT_REQUIREMENT {
        PciRequirementNone = 0,
        PciRequirementLegacy,
        PciRequirementMsi,
        PciRequirementMsix,
    } PCI_INTERRUPT_REQUIREMENT;
    PCI_INTERRUPT_REQUIREMENT Options[3];
    USHORT Segment;
    PFDO_DEVICE_EXTENSION FdoExtension;

    UNREFERENCED_PARAMETER(IrpSp);
    Segment = PciPdoGetSegment((PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension);
    DPRINT("PdoQueryResourceRequirements() called (seg %u)\n", Segment);

    DeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    FdoExtension = DeviceExtension && DeviceExtension->Fdo ? (PFDO_DEVICE_EXTENSION)DeviceExtension->Fdo->DeviceExtension : NULL;

    /* Get PCI configuration space */
    Size = PciPdoGetBusData(DeviceExtension,
                            &PciConfig,
                            PCI_COMMON_HDR_LENGTH);
    DPRINT("Size %lu (seg %u)\n", Size, Segment);
    if (Size < PCI_COMMON_HDR_LENGTH)
    {
        Irp->IoStatus.Information = 0;
        return STATUS_UNSUCCESSFUL;
    }

    DPRINT("Command register (seg %u): 0x%04hx\n", Segment, PciConfig.Command);
    MemDecode = !!(PciConfig.Command & PCI_ENABLE_MEMORY_SPACE);
    IoDecode = !!(PciConfig.Command & PCI_ENABLE_IO_SPACE);
    HasMsi = FALSE;
    HasMsix = FALSE;
    AllowMsi = FALSE;
    AllowMsix = FALSE;
    InterruptResourcesAllowed = PciPdoShouldExposeInterruptResources(&PciConfig);
    MessageNumberLimit = 0;

    PciPdoDetermineInterruptPolicy(DeviceExtension,
                                   &AllowMsi,
                                   &AllowMsix,
                                   &MessageNumberLimit);
    InterruptPin = 0;
    MsixMessageCount = 0;
    MsiMessageCount = 0;

    if (InterruptResourcesAllowed)
        InterruptPin = PciConfig.u.type0.InterruptPin;

    if (InterruptResourcesAllowed && (AllowMsi || AllowMsix))
    {
        PciPdoCacheMsiInfo(DeviceExtension);
        HasMsi = (DeviceExtension->PciDevice->MsiCapability != 0);
        HasMsix = (DeviceExtension->PciDevice->MsixCapability != 0);
        if (HasMsix)
        {
            MsixMessageCount = DeviceExtension->PciDevice->MsixTableSize;
            if (MsixMessageCount == 0)
                MsixMessageCount = 1;
            if (MessageNumberLimit != 0 && MsixMessageCount > MessageNumberLimit)
                MsixMessageCount = MessageNumberLimit;
        }
        if (HasMsi)
        {
            MsiMessageCount = DeviceExtension->PciDevice->MsiMaxCount;
            if (MsiMessageCount == 0)
                MsiMessageCount = 1;
            if (MessageNumberLimit != 0 && MsiMessageCount > MessageNumberLimit)
                MsiMessageCount = (UCHAR)MessageNumberLimit;
            MsiMessageCount = (UCHAR)PciPdoNormalizeMsiMessageCount(MsiMessageCount);
        }
    }

    RequirementsBusNumber = DeviceExtension->PciDevice->BusNumber;
    BaseDescriptorCount = 0;
    RtlZeroMemory(BaseDescriptors, sizeof(BaseDescriptors));
    Descriptor = BaseDescriptors;

    /* Build non-interrupt resource descriptors once */
    if (PCI_CONFIGURATION_TYPE(&PciConfig) == PCI_DEVICE_TYPE)
    {
        for (Bar = 0; Bar < PCI_TYPE0_ADDRESSES;)
        {
            ReqBarIndex = Bar;
            if (!PdoGetRangeLength(DeviceExtension,
                                   Bar,
                                   &Base,
                                   &Length,
                                   &Flags,
                                   &Bar,
                                   &MaximumAddress))
                break;

            if (Length == 0)
            {
                DPRINT("Unused address register (seg %u)\n", Segment);
                continue;
            }

            if ((Flags & PCI_ADDRESS_IO_SPACE) && !PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, Base))
                continue;

            Descriptor = PciPdoAppendBarRequirements(FdoExtension, Descriptor, BaseDescriptors + RTL_NUMBER_OF(BaseDescriptors), PciPdoPreferredBarBase(FdoExtension, Base, Length, Flags, (Flags & PCI_ADDRESS_IO_SPACE) ? IoDecode : MemDecode), Length, Flags, MaximumAddress);
            if (Descriptor < BaseDescriptors + RTL_NUMBER_OF(BaseDescriptors))
            {
                RtlZeroMemory(Descriptor, sizeof(*Descriptor));
                Descriptor->Option = 0;
                Descriptor->Type = CmResourceTypeDevicePrivate;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->u.DevicePrivate.Data[0] = 1;
                Descriptor->u.DevicePrivate.Data[1] = ReqBarIndex;
                Descriptor++;
            }
        }

        /* FIXME: Check ROM address */
    }
    else if (PCI_CONFIGURATION_TYPE(&PciConfig) == PCI_BRIDGE_TYPE)
    {
        for (Bar = 0; Bar < PCI_TYPE1_ADDRESSES;)
        {
            ReqBarIndex = Bar;
            if (!PdoGetRangeLength(DeviceExtension,
                                   Bar,
                                   &Base,
                                   &Length,
                                   &Flags,
                                   &Bar,
                                   &MaximumAddress))
                break;

            if (Length == 0)
            {
                DPRINT("Unused address register (seg %u)\n", Segment);
                continue;
            }

            if ((Flags & PCI_ADDRESS_IO_SPACE) && !PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, Base))
                continue;

            Descriptor = PciPdoAppendBarRequirements(FdoExtension, Descriptor, BaseDescriptors + RTL_NUMBER_OF(BaseDescriptors), PciPdoPreferredBarBase(FdoExtension, Base, Length, Flags, (Flags & PCI_ADDRESS_IO_SPACE) ? IoDecode : MemDecode), Length, Flags, MaximumAddress);
            if (Descriptor < BaseDescriptors + RTL_NUMBER_OF(BaseDescriptors))
            {
                RtlZeroMemory(Descriptor, sizeof(*Descriptor));
                Descriptor->Option = 0;
                Descriptor->Type = CmResourceTypeDevicePrivate;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->u.DevicePrivate.Data[0] = 1;
                Descriptor->u.DevicePrivate.Data[1] = ReqBarIndex;
                Descriptor++;
            }
        }

        if (DeviceExtension->PciDevice->PciConfig.BaseClass == PCI_CLASS_BRIDGE_DEV)
        {
            Descriptor->Option = 0;
            Descriptor->Type = CmResourceTypeBusNumber;
            Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;

            RequirementsBusNumber =
            Descriptor->u.BusNumber.MinBusNumber =
            Descriptor->u.BusNumber.MaxBusNumber = DeviceExtension->PciDevice->PciConfig.u.type1.SecondaryBus;
            Descriptor->u.BusNumber.Length = 1;
            Descriptor->u.BusNumber.Reserved = 0;
            Descriptor++;
        }

        /* Bridge I/O window requirement */
        {
            UCHAR IoBase = PciConfig.u.type1.IOBase;
            UCHAR IoLimit = PciConfig.u.type1.IOLimit;
            ULONG IoBaseFull, IoLimitFull;
            ULONGLONG IoMax;

            IoBaseFull = ((ULONG)IoBase << 8) & 0xF000;
            IoLimitFull = ((ULONG)IoLimit << 8) | 0x0FFF;
            IoMax = 0xFFFF;
            if ((IoBase & PCI_IO_RANGE_TYPE_MASK) == PCI_IO_RANGE_TYPE_32)
            {
                IoBaseFull |= ((ULONG)PciConfig.u.type1.IOBaseUpper16 << 16);
                IoLimitFull |= ((ULONG)PciConfig.u.type1.IOLimitUpper16 << 16);
                IoMax = 0xFFFFFFFF;
            }
            if (IoBaseFull <= IoLimitFull &&
                (IoDecode || (DeviceExtension->PciDevice->EnumeratedCommand & PCI_ENABLE_IO_SPACE)) &&
                PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, IoBaseFull))
            {
                ULONG IoLength = IoLimitFull - IoBaseFull + 1;

                /* Preferred: current assignment */
                Descriptor->Option = IO_RESOURCE_PREFERRED;
                Descriptor->Type = CmResourceTypePort;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_PORT_IO |
                                    CM_RESOURCE_PORT_POSITIVE_DECODE |
                                    CM_RESOURCE_PORT_WINDOW_DECODE;
                Descriptor->u.Port.Length = IoLength;
                Descriptor->u.Port.Alignment = 1;
                Descriptor->u.Port.MinimumAddress.QuadPart = IoBaseFull;
                Descriptor->u.Port.MaximumAddress.QuadPart = IoBaseFull + IoLength - 1;
                Descriptor++;

                /* Alternative: any valid range */
                Descriptor->Option = IO_RESOURCE_ALTERNATIVE;
                Descriptor->Type = CmResourceTypePort;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_PORT_IO |
                                    CM_RESOURCE_PORT_POSITIVE_DECODE |
                                    CM_RESOURCE_PORT_WINDOW_DECODE;
                Descriptor->u.Port.Length = IoLength;
                Descriptor->u.Port.Alignment = 0x1000;
                Descriptor->u.Port.MinimumAddress.QuadPart = 0x1000;
                Descriptor->u.Port.MaximumAddress.QuadPart = IoMax;
                Descriptor++;
            }
        }

        /* Bridge memory window requirement */
        {
            USHORT MemBase = PciConfig.u.type1.MemoryBase;
            USHORT MemLimit = PciConfig.u.type1.MemoryLimit;
            ULONG MemBaseFull, MemLimitFull;

            MemBaseFull = ((ULONG)MemBase << 16) & 0xFFF00000;
            MemLimitFull = ((ULONG)MemLimit << 16) | 0x000FFFFF;
            if (MemBaseFull <= MemLimitFull)
            {
                ULONG MemLength = MemLimitFull - MemBaseFull + 1;

                /* Preferred: current assignment */
                Descriptor->Option = IO_RESOURCE_PREFERRED;
                Descriptor->Type = CmResourceTypeMemory;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE |
                                    CM_RESOURCE_MEMORY_WINDOW_DECODE;
                Descriptor->u.Memory.Length = MemLength;
                Descriptor->u.Memory.Alignment = 1;
                Descriptor->u.Memory.MinimumAddress.QuadPart = MemBaseFull;
                Descriptor->u.Memory.MaximumAddress.QuadPart = MemBaseFull + MemLength - 1;
                Descriptor++;

                /* Alternative: any valid range */
                Descriptor->Option = IO_RESOURCE_ALTERNATIVE;
                Descriptor->Type = CmResourceTypeMemory;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE |
                                    CM_RESOURCE_MEMORY_WINDOW_DECODE;
                Descriptor->u.Memory.Length = MemLength;
                Descriptor->u.Memory.Alignment = 0x100000;
                Descriptor->u.Memory.MinimumAddress.QuadPart = 0x100000;
                Descriptor->u.Memory.MaximumAddress.QuadPart = 0xFFFFFFFF;
                Descriptor++;
            }
            else if (FdoExtension && PciPdoSizeSecondaryMemory(DeviceExtension, &PciConfig, &WindowLength, &WindowAlignment))
            {
                Descriptor = PciPdoAppendBridgeWindowRequirements(FdoExtension, Descriptor,
                                                                  BaseDescriptors + RTL_NUMBER_OF(BaseDescriptors),
                                                                  WindowLength, WindowAlignment);
            }
        }

        /* Bridge prefetchable memory window requirement */
        {
            USHORT PrefBase = PciConfig.u.type1.PrefetchBase;
            USHORT PrefLimit = PciConfig.u.type1.PrefetchLimit;
            ULONGLONG PrefBaseFull, PrefLimitFull;
            ULONGLONG PrefMax;

            PrefBaseFull = ((ULONGLONG)PrefBase << 16) & 0xFFF00000ULL;
            PrefLimitFull = ((ULONGLONG)PrefLimit << 16) | 0x000FFFFFULL;
            PrefMax = 0xFFFFFFFFULL;
            if ((PrefBase & PCI_PREF_RANGE_TYPE_MASK) == PCI_PREF_RANGE_TYPE_64)
            {
                PrefBaseFull |= ((ULONGLONG)PciConfig.u.type1.PrefetchBaseUpper32 << 32);
                PrefLimitFull |= ((ULONGLONG)PciConfig.u.type1.PrefetchLimitUpper32 << 32);
                PrefMax = 0xFFFFFFFFFFFFFFFFULL;
            }
            if (PrefBaseFull <= PrefLimitFull)
            {
                ULONGLONG PrefLength = PrefLimitFull - PrefBaseFull + 1;

                /* A 64-bit prefetchable window carries the whole video
                 * memory of a discrete adapter, so it routinely exceeds 4 GB
                 * and has to keep its full length. */

                /* Preferred: current assignment */
                Descriptor->Option = IO_RESOURCE_PREFERRED;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE |
                                    CM_RESOURCE_MEMORY_PREFETCHABLE |
                                    CM_RESOURCE_MEMORY_WINDOW_DECODE;
                PciPdoSetMemoryRequirement(Descriptor,
                                           PrefLength,
                                           1,
                                           PrefBaseFull,
                                           PrefBaseFull + PrefLength - 1);
                Descriptor++;

                /* Alternative: any valid range */
                Descriptor->Option = IO_RESOURCE_ALTERNATIVE;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE |
                                    CM_RESOURCE_MEMORY_PREFETCHABLE |
                                    CM_RESOURCE_MEMORY_WINDOW_DECODE;
                PciPdoSetMemoryRequirement(Descriptor,
                                           PrefLength,
                                           0x100000,
                                           0x100000,
                                           PrefMax);
                Descriptor++;
            }
        }
    }
    else if (PCI_CONFIGURATION_TYPE(&PciConfig) == PCI_CARDBUS_BRIDGE_TYPE)
    {
        /* FIXME: Count Cardbus bridge resources */
    }
    else
    {
        DPRINT1("Unsupported header type %d (seg %u)\n",
                PCI_CONFIGURATION_TYPE(&PciConfig),
                Segment);
    }

    BaseDescriptorCount = (ULONG)(Descriptor - BaseDescriptors);
    MsixOption = (HasMsix && AllowMsix);
    MsiOption = (HasMsi && AllowMsi);
    LegacyOption = (InterruptResourcesAllowed && InterruptPin != 0);
    LegacyLine = 0;
    if (LegacyOption)
    {
        LegacyLine = PciPdoRoutedInterruptLine(DeviceExtension, InterruptPin,
                                               PciConfig.u.type0.InterruptLine);
        if (LegacyLine == 0 || LegacyLine == 0xFF)
            LegacyOption = FALSE;
    }
    if (FdoExtension && FdoExtension->OscMasked)
    {
        ULONG Masked = FdoExtension->OscMasked;
        if (!AllowMsi || (Masked & HAL_ACPI_OSC_SUPPORT_MSI))
            MsiOption = FALSE;
        if (!AllowMsix)
            MsixOption = FALSE;
    }

    if ((MsiOption || MsixOption) && LegacyOption)
    {
        ULONGLONG MsiDoorbell = 0;
        BOOLEAN BlockedByBridge = FALSE;

        if (PciPdoMsiDoorbellBlockedByMemoryWindow(DeviceExtension,
                                                   BaseDescriptors,
                                                   BaseDescriptorCount,
                                                   &MsiDoorbell,
                                                   &BlockedByBridge))
        {
            DPRINT1("PCI PDO: Disabling MSI/MSI-X for %u:%02x:%02x.%u "
                    "(MSI doorbell 0x%I64x overlaps %s memory window); "
                    "falling back to INTx line %u\n",
                    Segment,
                    (UCHAR)DeviceExtension->PciDevice->BusNumber,
                    DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                    DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                    MsiDoorbell,
                    BlockedByBridge ? "upstream bridge" : "device BAR",
                    LegacyLine);
            MsiOption = FALSE;
            MsixOption = FALSE;
        }
    }

    if ((BaseDescriptorCount == 0) && !MsixOption && !MsiOption && !LegacyOption)
    {
        Irp->IoStatus.Information = 0;
        return STATUS_SUCCESS;
    }

    OptionCount = 0;
    if (MsixOption)
        Options[OptionCount++] = PciRequirementMsix;
    if (MsiOption)
        Options[OptionCount++] = PciRequirementMsi;
    if (LegacyOption)
        Options[OptionCount++] = PciRequirementLegacy;
    if (OptionCount == 0)
        Options[OptionCount++] = PciRequirementNone;

    /* When each interrupt choice needs one descriptor, report the BARs once
     * and encode the choices as IO_RESOURCE_ALTERNATIVEs of the preferred one.
     * Multiple MSI-X messages still need separate whole-list alternatives. */
    SingleInterruptList = !MsixOption || MsixMessageCount == 1;
    ListCount = SingleInterruptList ? 1 : OptionCount;
    AllocationSize = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0]);
    for (OptionIndex = 0; OptionIndex < ListCount; OptionIndex++)
    {
        InterruptCount = SingleInterruptList ?
                         ((Options[0] == PciRequirementNone) ? 0 : OptionCount) :
                         (Options[OptionIndex] == PciRequirementMsix) ? MsixMessageCount :
                         (Options[OptionIndex] == PciRequirementNone) ? 0 : 1;
        CurrentCount = BaseDescriptorCount + InterruptCount;
        AllocationSize += FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
                          CurrentCount * sizeof(IO_RESOURCE_DESCRIPTOR);
    }

    ListSize = (ULONG)AllocationSize;

    DPRINT("ListSize %lu (0x%lx) (seg %u)\n", ListSize, ListSize, Segment);

    /* Allocate the resource requirements list */
    ResourceList = ExAllocatePoolWithTag(PagedPool,
                                         ListSize,
                                         TAG_PCI);
    if (ResourceList == NULL)
    {
        Irp->IoStatus.Information = 0;
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(ResourceList, ListSize);
    ResourceList->ListSize = ListSize;
    ResourceList->InterfaceType = PCIBus;
    ResourceList->BusNumber = RequirementsBusNumber;
    ResourceList->SlotNumber = DeviceExtension->PciDevice->SlotNumber.u.AsULONG;
    ResourceList->AlternativeLists = ListCount;
    ListPtr = (PUCHAR)&ResourceList->List[0];

    for (OptionIndex = 0; OptionIndex < ListCount; OptionIndex++)
    {
        PIO_RESOURCE_LIST IoList = (PIO_RESOURCE_LIST)ListPtr;
        PIO_RESOURCE_DESCRIPTOR Dest;

        InterruptCount = SingleInterruptList ?
                         ((Options[0] == PciRequirementNone) ? 0 : OptionCount) :
                         (Options[OptionIndex] == PciRequirementMsix) ? MsixMessageCount :
                         (Options[OptionIndex] == PciRequirementNone) ? 0 : 1;
        CurrentCount = BaseDescriptorCount + InterruptCount;
        IoList->Version = 1;
        IoList->Revision = 1;
        IoList->Count = CurrentCount;

        Dest = &IoList->Descriptors[0];
        if (BaseDescriptorCount)
        {
            RtlCopyMemory(Dest,
                          BaseDescriptors,
                          BaseDescriptorCount * sizeof(IO_RESOURCE_DESCRIPTOR));
            Dest += BaseDescriptorCount;
        }

        for (MessageIndex = 0; MessageIndex < InterruptCount; MessageIndex++, Dest++)
        {
            ULONG InterruptOption = Options[SingleInterruptList ? MessageIndex : OptionIndex];
            Dest->Option = (SingleInterruptList && MessageIndex) ? IO_RESOURCE_ALTERNATIVE : 0;
            Dest->Type = CmResourceTypeInterrupt;

            if (InterruptOption == PciRequirementLegacy)
            {
                Dest->ShareDisposition = CmResourceShareShared;
                Dest->Flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
                ASSERT(LegacyLine != 0 && LegacyLine != 0xFF);
                Dest->u.Interrupt.MinimumVector = LegacyLine;
                Dest->u.Interrupt.MaximumVector = LegacyLine;
            }
            else
            {
                ULONG MsgCount = (InterruptOption == PciRequirementMsix) ? 1 : MsiMessageCount;
                Dest->ShareDisposition = CmResourceShareDeviceExclusive;
                Dest->Flags = CM_RESOURCE_INTERRUPT_LATCHED |
                              CM_RESOURCE_INTERRUPT_MESSAGE;
                /* MSI uses one descriptor for an aligned vector block. MSI-X
                 * uses one descriptor per independently allocated message. */
                Dest->u.Interrupt.MinimumVector = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN - MsgCount + 1;
                Dest->u.Interrupt.MaximumVector = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN;
            }

            Dest->u.Interrupt.AffinityPolicy = IrqPolicyMachineDefault;
            Dest->u.Interrupt.PriorityPolicy = IrqPriorityUndefined;
            Dest->u.Interrupt.TargetedProcessors = 0;
        }

        ListPtr += FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
                   CurrentCount * sizeof(IO_RESOURCE_DESCRIPTOR);
    }

    Irp->IoStatus.Information = (ULONG_PTR)ResourceList;

    return STATUS_SUCCESS;
}


static NTSTATUS
PdoQueryResources(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    PCI_COMMON_CONFIG PciConfig;
    PCM_RESOURCE_LIST ResourceList;
    PCM_PARTIAL_RESOURCE_LIST PartialList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    ULONG Size;
    ULONG ResCount = 0;
    ULONG ListSize;
    UCHAR Bar;
    UCHAR BarIndex;
    BOOLEAN MemDecode = FALSE;
    BOOLEAN IoDecode = FALSE;
    ULONGLONG Base;
    ULONGLONG Length;
    ULONG Flags;
    USHORT Segment;
    UCHAR ExposableRoutedLine = 0;
    BOOLEAN ExposeInterrupt = FALSE;

    Segment = PciPdoGetSegment((PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension);
    DPRINT("PdoQueryResources() called (seg %u)\n", Segment);

    UNREFERENCED_PARAMETER(IrpSp);
    DeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

    /* Get PCI configuration space */
    Size = PciPdoGetBusData(DeviceExtension,
                             &PciConfig,
                             PCI_COMMON_HDR_LENGTH);
    DPRINT("Size %lu (seg %u)\n", Size, Segment);
    if (Size < PCI_COMMON_HDR_LENGTH)
    {
        Irp->IoStatus.Information = 0;
        return STATUS_UNSUCCESSFUL;
    }

    DPRINT("Command register: 0x%04hx\n", PciConfig.Command);
    MemDecode = !!(PciConfig.Command & PCI_ENABLE_MEMORY_SPACE);
    IoDecode = !!(PciConfig.Command & PCI_ENABLE_IO_SPACE);

    /* Count required resource descriptors */
    ResCount = 0;
    if (PCI_CONFIGURATION_TYPE(&PciConfig) == PCI_DEVICE_TYPE)
    {
        for (Bar = 0; Bar < PCI_TYPE0_ADDRESSES;)
        {
            if (!PdoGetRangeLength(DeviceExtension,
                                   Bar,
                                   &Base,
                                   &Length,
                                   &Flags,
                                   &Bar,
                                   NULL))
                break;

            if (Length && Base != 0 &&
                (!(Flags & PCI_ADDRESS_IO_SPACE) || PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, Base)) &&
                ((Flags & PCI_ADDRESS_IO_SPACE) ? IoDecode : MemDecode))
                ResCount += 2;
        }

        if (PciPdoShouldExposeInterruptResources(&PciConfig) &&
            PciConfig.u.type0.InterruptPin != 0)
        {
            ExposableRoutedLine = PciPdoRoutedInterruptLine(DeviceExtension,
                                                            PciConfig.u.type0.InterruptPin,
                                                            PciConfig.u.type0.InterruptLine);
            ExposeInterrupt = ExposableRoutedLine != 0 &&
                              ExposableRoutedLine != 0xFF;
        }

        if (ExposeInterrupt)
            ResCount++;
    }
    else if (PCI_CONFIGURATION_TYPE(&PciConfig) == PCI_BRIDGE_TYPE)
    {
        for (Bar = 0; Bar < PCI_TYPE1_ADDRESSES;)
        {
            if (!PdoGetRangeLength(DeviceExtension,
                                   Bar,
                                   &Base,
                                   &Length,
                                   &Flags,
                                   &Bar,
                                   NULL))
                break;

            if (Length != 0 && Base != 0 &&
                (!(Flags & PCI_ADDRESS_IO_SPACE) || PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, Base)) &&
                ((Flags & PCI_ADDRESS_IO_SPACE) ? IoDecode : MemDecode))
                ResCount += 2;
        }

        if (DeviceExtension->PciDevice->PciConfig.BaseClass == PCI_CLASS_BRIDGE_DEV)
            ResCount++;

        /* Count bridge window resources */
        {
            UCHAR IoBase = PciConfig.u.type1.IOBase;
            UCHAR IoLimit = PciConfig.u.type1.IOLimit;
            ULONG IoBaseFull, IoLimitFull;

            IoBaseFull = ((ULONG)IoBase << 8) & 0xF000;
            IoLimitFull = ((ULONG)IoLimit << 8) | 0x0FFF;
            if ((IoBase & PCI_IO_RANGE_TYPE_MASK) == PCI_IO_RANGE_TYPE_32)
            {
                IoBaseFull |= ((ULONG)PciConfig.u.type1.IOBaseUpper16 << 16);
                IoLimitFull |= ((ULONG)PciConfig.u.type1.IOLimitUpper16 << 16);
            }
            if (IoBaseFull <= IoLimitFull && IoDecode && PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, IoBaseFull))
                ResCount++;
        }
        {
            USHORT MemBase = PciConfig.u.type1.MemoryBase;
            USHORT MemLimit = PciConfig.u.type1.MemoryLimit;
            ULONG MemBaseFull, MemLimitFull;

            MemBaseFull = ((ULONG)MemBase << 16) & 0xFFF00000;
            MemLimitFull = ((ULONG)MemLimit << 16) | 0x000FFFFF;
            if (MemBaseFull <= MemLimitFull)
                ResCount++;
        }
        {
            USHORT PrefBase = PciConfig.u.type1.PrefetchBase;
            USHORT PrefLimit = PciConfig.u.type1.PrefetchLimit;
            ULONGLONG PrefBaseFull, PrefLimitFull;

            PrefBaseFull = ((ULONGLONG)PrefBase << 16) & 0xFFF00000ULL;
            PrefLimitFull = ((ULONGLONG)PrefLimit << 16) | 0x000FFFFFULL;
            if ((PrefBase & PCI_PREF_RANGE_TYPE_MASK) == PCI_PREF_RANGE_TYPE_64)
            {
                PrefBaseFull |= ((ULONGLONG)PciConfig.u.type1.PrefetchBaseUpper32 << 32);
                PrefLimitFull |= ((ULONGLONG)PciConfig.u.type1.PrefetchLimitUpper32 << 32);
            }
            if (PrefBaseFull <= PrefLimitFull)
                ResCount++;
        }
    }
    else if (PCI_CONFIGURATION_TYPE(&PciConfig) == PCI_CARDBUS_BRIDGE_TYPE)
    {
        /* FIXME: Count Cardbus bridge resources */
    }
    else
    {
        DPRINT1("Unsupported header type %d\n", PCI_CONFIGURATION_TYPE(&PciConfig));
    }

    if (ResCount == 0)
    {
        Irp->IoStatus.Information = 0;
        return STATUS_SUCCESS;
    }

    /* Calculate the resource list size */
    ListSize = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) +
               ResCount * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);

    /* Allocate the resource list */
    ResourceList = ExAllocatePoolWithTag(PagedPool,
                                         ListSize,
                                         TAG_PCI);
    if (ResourceList == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(ResourceList, ListSize);
    ResourceList->Count = 1;
    ResourceList->List[0].InterfaceType = PCIBus;
    ResourceList->List[0].BusNumber = DeviceExtension->PciDevice->BusNumber;

    PartialList = &ResourceList->List[0].PartialResourceList;
    PartialList->Version = 1;
    PartialList->Revision = 1;
    PartialList->Count = ResCount;

    Descriptor = &PartialList->PartialDescriptors[0];
    if (PCI_CONFIGURATION_TYPE(&PciConfig) == PCI_DEVICE_TYPE)
    {
        for (Bar = 0; Bar < PCI_TYPE0_ADDRESSES;)
        {
            BarIndex = Bar;
            if (!PdoGetRangeLength(DeviceExtension,
                                   Bar,
                                   &Base,
                                   &Length,
                                   &Flags,
                                   &Bar,
                                   NULL))
                break;

            if (Length == 0 || Base == 0)
            {
                DPRINT("Unused address register\n");
                continue;
            }

            if ((Flags & PCI_ADDRESS_IO_SPACE) && !PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, Base))
                continue;

            if (!((Flags & PCI_ADDRESS_IO_SPACE) ? IoDecode : MemDecode))
                continue;

            if (Flags & PCI_ADDRESS_IO_SPACE)
            {
                Descriptor->Type = CmResourceTypePort;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_PORT_IO |
                                    CM_RESOURCE_PORT_16_BIT_DECODE |
                                    CM_RESOURCE_PORT_POSITIVE_DECODE |
                                    CM_RESOURCE_PORT_BAR;
                Descriptor->u.Port.Start.QuadPart = (ULONGLONG)Base;
                Descriptor->u.Port.Length = Length;

                /* Enable IO space access */
                DeviceExtension->PciDevice->EnableIoSpace = TRUE;
            }
            else
            {
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE |
                    CM_RESOURCE_MEMORY_BAR |
                    ((Flags & PCI_ADDRESS_MEMORY_PREFETCHABLE) ? CM_RESOURCE_MEMORY_PREFETCHABLE : 0);
                PciSetMemoryDescriptor(Descriptor, (ULONGLONG)Base, Length);

                /* Enable memory space access */
                DeviceExtension->PciDevice->EnableMemorySpace = TRUE;
            }

            Descriptor++;
            Descriptor->Type = CmResourceTypeDevicePrivate;
            Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
            Descriptor->Flags = 0;
            Descriptor->u.DevicePrivate.Data[0] = 1;
            Descriptor->u.DevicePrivate.Data[1] = BarIndex;
            Descriptor->u.DevicePrivate.Data[2] = 0;
            Descriptor++;
        }

        /* Add interrupt resource */
        if (ExposeInterrupt)
        {
            Descriptor->Type = CmResourceTypeInterrupt;
            Descriptor->ShareDisposition = CmResourceShareShared;
            Descriptor->Flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
            Descriptor->u.Interrupt.Level = ExposableRoutedLine;
            Descriptor->u.Interrupt.Vector = ExposableRoutedLine;
            Descriptor->u.Interrupt.Affinity = 0xFFFFFFFF;
        }

        /* Allow bus master mode */
       DeviceExtension->PciDevice->EnableBusMaster = TRUE;
    }
    else if (PCI_CONFIGURATION_TYPE(&PciConfig) == PCI_BRIDGE_TYPE)
    {
        for (Bar = 0; Bar < PCI_TYPE1_ADDRESSES;)
        {
            BarIndex = Bar;
            if (!PdoGetRangeLength(DeviceExtension,
                                   Bar,
                                   &Base,
                                   &Length,
                                   &Flags,
                                   &Bar,
                                   NULL))
                break;

            if (Length == 0 || Base == 0)
            {
                DPRINT("Unused address register\n");
                continue;
            }

            if ((Flags & PCI_ADDRESS_IO_SPACE) && !PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, Base))
                continue;

            if (!((Flags & PCI_ADDRESS_IO_SPACE) ? IoDecode : MemDecode))
                continue;

            if (Flags & PCI_ADDRESS_IO_SPACE)
            {
                Descriptor->Type = CmResourceTypePort;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_PORT_IO |
                                    CM_RESOURCE_PORT_16_BIT_DECODE |
                                    CM_RESOURCE_PORT_POSITIVE_DECODE |
                                    CM_RESOURCE_PORT_BAR;
                Descriptor->u.Port.Start.QuadPart = (ULONGLONG)Base;
                Descriptor->u.Port.Length = Length;

                /* Enable IO space access */
                DeviceExtension->PciDevice->EnableIoSpace = TRUE;
            }
            else
            {
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE |
                    CM_RESOURCE_MEMORY_BAR |
                    ((Flags & PCI_ADDRESS_MEMORY_PREFETCHABLE) ? CM_RESOURCE_MEMORY_PREFETCHABLE : 0);
                PciSetMemoryDescriptor(Descriptor, (ULONGLONG)Base, Length);

                /* Enable memory space access */
                DeviceExtension->PciDevice->EnableMemorySpace = TRUE;
            }

            Descriptor++;
            Descriptor->Type = CmResourceTypeDevicePrivate;
            Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
            Descriptor->Flags = 0;
            Descriptor->u.DevicePrivate.Data[0] = 1;
            Descriptor->u.DevicePrivate.Data[1] = BarIndex;
            Descriptor->u.DevicePrivate.Data[2] = 0;
            Descriptor++;
        }

        if (DeviceExtension->PciDevice->PciConfig.BaseClass == PCI_CLASS_BRIDGE_DEV)
        {
            Descriptor->Type = CmResourceTypeBusNumber;
            Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;

            ResourceList->List[0].BusNumber =
            Descriptor->u.BusNumber.Start = DeviceExtension->PciDevice->PciConfig.u.type1.SecondaryBus;
            Descriptor->u.BusNumber.Length = 1;
            Descriptor->u.BusNumber.Reserved = 0;
            Descriptor++;
        }

        /* Report bridge I/O window */
        {
            UCHAR IoBase = PciConfig.u.type1.IOBase;
            UCHAR IoLimit = PciConfig.u.type1.IOLimit;
            ULONG IoBaseFull, IoLimitFull;

            IoBaseFull = ((ULONG)IoBase << 8) & 0xF000;
            IoLimitFull = ((ULONG)IoLimit << 8) | 0x0FFF;
            if ((IoBase & PCI_IO_RANGE_TYPE_MASK) == PCI_IO_RANGE_TYPE_32)
            {
                IoBaseFull |= ((ULONG)PciConfig.u.type1.IOBaseUpper16 << 16);
                IoLimitFull |= ((ULONG)PciConfig.u.type1.IOLimitUpper16 << 16);
            }
            if (IoBaseFull <= IoLimitFull && IoDecode && PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, IoBaseFull))
            {
                Descriptor->Type = CmResourceTypePort;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_PORT_IO |
                                    CM_RESOURCE_PORT_POSITIVE_DECODE |
                                    CM_RESOURCE_PORT_WINDOW_DECODE;
                Descriptor->u.Port.Start.QuadPart = IoBaseFull;
                Descriptor->u.Port.Length = IoLimitFull - IoBaseFull + 1;
                Descriptor++;
            }
        }

        /* Report bridge memory window */
        {
            USHORT MemBase = PciConfig.u.type1.MemoryBase;
            USHORT MemLimit = PciConfig.u.type1.MemoryLimit;
            ULONG MemBaseFull, MemLimitFull;

            MemBaseFull = ((ULONG)MemBase << 16) & 0xFFF00000;
            MemLimitFull = ((ULONG)MemLimit << 16) | 0x000FFFFF;
            if (MemBaseFull <= MemLimitFull)
            {
                Descriptor->Type = CmResourceTypeMemory;
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE |
                                    CM_RESOURCE_MEMORY_WINDOW_DECODE;
                Descriptor->u.Memory.Start.QuadPart = MemBaseFull;
                Descriptor->u.Memory.Length = MemLimitFull - MemBaseFull + 1;
                Descriptor++;
            }
        }

        /* Report bridge prefetchable memory window */
        {
            USHORT PrefBase = PciConfig.u.type1.PrefetchBase;
            USHORT PrefLimit = PciConfig.u.type1.PrefetchLimit;
            ULONGLONG PrefBaseFull, PrefLimitFull;

            PrefBaseFull = ((ULONGLONG)PrefBase << 16) & 0xFFF00000ULL;
            PrefLimitFull = ((ULONGLONG)PrefLimit << 16) | 0x000FFFFFULL;
            if ((PrefBase & PCI_PREF_RANGE_TYPE_MASK) == PCI_PREF_RANGE_TYPE_64)
            {
                PrefBaseFull |= ((ULONGLONG)PciConfig.u.type1.PrefetchBaseUpper32 << 32);
                PrefLimitFull |= ((ULONGLONG)PciConfig.u.type1.PrefetchLimitUpper32 << 32);
            }
            if (PrefBaseFull <= PrefLimitFull)
            {
                Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
                Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE |
                                    CM_RESOURCE_MEMORY_PREFETCHABLE |
                                    CM_RESOURCE_MEMORY_WINDOW_DECODE;
                PciSetMemoryDescriptor(Descriptor, PrefBaseFull, PrefLimitFull - PrefBaseFull + 1);
                Descriptor++;
            }
        }
    }
    else if (PCI_CONFIGURATION_TYPE(&PciConfig) == PCI_CARDBUS_BRIDGE_TYPE)
    {
        /* FIXME: Add Cardbus bridge resources */
    }

    Irp->IoStatus.Information = (ULONG_PTR)ResourceList;

    return STATUS_SUCCESS;
}


static VOID NTAPI
InterfaceReference(
    IN PVOID Context)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;

    DPRINT("InterfaceReference(%p)\n", Context);

    DeviceExtension = (PPDO_DEVICE_EXTENSION)((PDEVICE_OBJECT)Context)->DeviceExtension;
    InterlockedIncrement(&DeviceExtension->References);
}


static VOID NTAPI
InterfaceDereference(
    IN PVOID Context)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;

    DPRINT("InterfaceDereference(%p)\n", Context);

    DeviceExtension = (PPDO_DEVICE_EXTENSION)((PDEVICE_OBJECT)Context)->DeviceExtension;
    InterlockedDecrement(&DeviceExtension->References);
}

static TRANSLATE_BUS_ADDRESS InterfaceBusTranslateBusAddress;

static
BOOLEAN
NTAPI
InterfaceBusTranslateBusAddress(
    IN PVOID Context,
    IN PHYSICAL_ADDRESS BusAddress,
    IN ULONG Length,
    IN OUT PULONG AddressSpace,
    OUT PPHYSICAL_ADDRESS TranslatedAddress)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;

    DPRINT("InterfaceBusTranslateBusAddress(%p %p 0x%lx %p %p)\n",
           Context, BusAddress, Length, AddressSpace, TranslatedAddress);

    DeviceExtension = (PPDO_DEVICE_EXTENSION)((PDEVICE_OBJECT)Context)->DeviceExtension;

    return HalTranslateBusAddress(PCIBus,
                                  DeviceExtension->PciDevice->BusNumber,
                                  BusAddress,
                                  AddressSpace,
                                  TranslatedAddress);
}

static
NTSTATUS
PdoQueryParentBusInterface(
    _In_ PDEVICE_OBJECT ParentDevice,
    _Out_ PBUS_INTERFACE_STANDARD BusInterface)
{
    PIO_STACK_LOCATION IrpSp;
    IO_STATUS_BLOCK IoStatus;
    PDEVICE_OBJECT Top;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    RtlZeroMemory(BusInterface, sizeof(*BusInterface));
    Top = IoGetAttachedDeviceReference(ParentDevice);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Top, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
    {
        ObDereferenceObject(Top);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IrpSp = IoGetNextIrpStackLocation(Irp);
    IrpSp->MinorFunction = IRP_MN_QUERY_INTERFACE;
    IrpSp->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    IrpSp->Parameters.QueryInterface.Size = sizeof(*BusInterface);
    IrpSp->Parameters.QueryInterface.Version = 1;
    IrpSp->Parameters.QueryInterface.Interface = (PINTERFACE)BusInterface;
    IrpSp->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    Status = IoCallDriver(Top, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    ObDereferenceObject(Top);
    return Status;
}

static GET_DMA_ADAPTER InterfaceBusGetDmaAdapter;

static
PDMA_ADAPTER
NTAPI
InterfaceBusGetDmaAdapter(
    IN PVOID Context,
    IN PDEVICE_DESCRIPTION DeviceDescription,
    OUT PULONG NumberOfMapRegisters)
{
    PDEVICE_OBJECT DeviceObject = Context;
    PPDO_DEVICE_EXTENSION DeviceExtension;
    PFDO_DEVICE_EXTENSION FdoExtension;
    BUS_INTERFACE_STANDARD Parent;
    PDMA_ADAPTER Adapter;

    DPRINT("InterfaceBusGetDmaAdapter(%p %p %p)\n",
           Context, DeviceDescription, NumberOfMapRegisters);

    if (DeviceObject != NULL)
    {
        DeviceExtension = DeviceObject->DeviceExtension;
        ASSERT(!DeviceExtension->Common.IsFDO);
        FdoExtension = DeviceExtension->Fdo->DeviceExtension;
        ASSERT(FdoExtension->Common.IsFDO);

        if (NT_SUCCESS(PdoQueryParentBusInterface(FdoExtension->Ldo, &Parent)) && Parent.GetDmaAdapter != NULL)
        {
            Adapter = Parent.GetDmaAdapter(Parent.Context, DeviceDescription, NumberOfMapRegisters);
            if (Parent.InterfaceDereference != NULL)
                Parent.InterfaceDereference(Parent.Context);
            return Adapter;
        }
    }

    return (PDMA_ADAPTER)HalGetAdapter(DeviceDescription, NumberOfMapRegisters);
}

static GET_SET_DEVICE_DATA InterfaceBusSetBusData;

static
ULONG
NTAPI
InterfaceBusSetBusData(
    IN PVOID Context,
    IN ULONG DataType,
    IN PVOID Buffer,
    IN ULONG Offset,
    IN ULONG Length)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    ULONG Size;

    DPRINT("InterfaceBusSetBusData(%p 0x%lx %p 0x%lx 0x%lx)\n",
           Context, DataType, Buffer, Offset, Length);

    if (DataType != PCI_WHICHSPACE_CONFIG && DataType != PCIConfiguration)
    {
        DPRINT("Unknown DataType %lu\n", DataType);
        return 0;
    }

    DeviceExtension = (PPDO_DEVICE_EXTENSION)((PDEVICE_OBJECT)Context)->DeviceExtension;

    /* Get PCI configuration space */
    Size = PciPdoSetBusDataByOffset(DeviceExtension,
                                    Buffer,
                                    Offset,
                                    Length);
    return Size;
}

static
BOOLEAN
PciPdoFindRomWindow(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ UCHAR BarCount,
    _In_ ULONG RomSize,
    _Out_ PULONG RomBase)
{
    ULONG AllOnes = MAXULONG;
    UCHAR Bar;

    for (Bar = 0; Bar < BarCount; Bar++)
    {
        ULONG Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) + Bar * sizeof(ULONG);
        ULONG Value;
        ULONG Probe = 0;
        ULONG High = 0;
        ULONG Size;

        if (PciPdoGetBusDataByOffset(DeviceExtension, &Value, Offset, sizeof(Value)) != sizeof(Value) ||
            (Value & PCI_ADDRESS_IO_SPACE))
        {
            continue;
        }

        if ((Value & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT)
        {
            if (Bar + 1 >= BarCount ||
                PciPdoGetBusDataByOffset(DeviceExtension, &High, Offset + sizeof(ULONG), sizeof(High)) != sizeof(High))
            {
                return FALSE;
            }
            Bar++;
        }

        PciPdoSetBusDataByOffset(DeviceExtension, &AllOnes, Offset, sizeof(AllOnes));
        PciPdoGetBusDataByOffset(DeviceExtension, &Probe, Offset, sizeof(Probe));
        PciPdoSetBusDataByOffset(DeviceExtension, &Value, Offset, sizeof(Value));

        Probe &= PCI_ADDRESS_MEMORY_ADDRESS_MASK;
        Size = Probe ? ~Probe + 1 : 0;
        if (High == 0 && (Value & PCI_ADDRESS_MEMORY_ADDRESS_MASK) != 0 && Size >= RomSize)
        {
            *RomBase = Value & PCI_ADDRESS_MEMORY_ADDRESS_MASK;
            return TRUE;
        }
    }

    return FALSE;
}

static
ULONG
PciPdoReadRom(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PCI_COMMON_CONFIG Header;
    PHYSICAL_ADDRESS Physical;
    ULONG RomOffset;
    ULONG RomBar;
    ULONG RomMask = PCI_ADDRESS_ROM_ADDRESS_MASK;
    ULONG Probe = 0;
    ULONG RomSize;
    ULONG RomBase;
    ULONG RomEnable;
    ULONG Copied = 0;
    USHORT Disabled;
    USHORT Decode;
    UCHAR BarCount;
    PUCHAR Rom;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL || Length == 0 ||
        PciPdoGetBusDataByOffset(DeviceExtension, &Header, 0, PCI_COMMON_HDR_LENGTH) != PCI_COMMON_HDR_LENGTH)
    {
        return 0;
    }

    switch (PCI_CONFIGURATION_TYPE(&Header))
    {
        case PCI_DEVICE_TYPE:
            RomOffset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.ROMBaseAddress);
            RomBar = Header.u.type0.ROMBaseAddress;
            BarCount = PCI_TYPE0_ADDRESSES;
            break;

        case PCI_BRIDGE_TYPE:
            RomOffset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.ROMBaseAddress);
            RomBar = Header.u.type1.ROMBaseAddress;
            BarCount = PCI_TYPE1_ADDRESSES;
            break;

        default:
            return 0;
    }

    KeWaitForSingleObject(&PciRomLock, Executive, KernelMode, FALSE, NULL);

    Disabled = Header.Command & ~(PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE);
    PciPdoSetBusDataByOffset(DeviceExtension, &Disabled, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(Disabled));

    PciPdoSetBusDataByOffset(DeviceExtension, &RomMask, RomOffset, sizeof(RomMask));
    PciPdoGetBusDataByOffset(DeviceExtension, &Probe, RomOffset, sizeof(Probe));
    Probe &= PCI_ADDRESS_ROM_ADDRESS_MASK;
    RomSize = Probe ? ~Probe + 1 : 0;

    /* TODO: read a ROM whose device has no 32-bit memory BAR at least as large as the ROM */
    if (RomSize != 0 && Offset < RomSize && PciPdoFindRomWindow(DeviceExtension, BarCount, RomSize, &RomBase))
    {
        RomEnable = RomBase | PCI_ROMADDRESS_ENABLED;
        Decode = Disabled | PCI_ENABLE_MEMORY_SPACE;
        PciPdoSetBusDataByOffset(DeviceExtension, &RomEnable, RomOffset, sizeof(RomEnable));
        PciPdoSetBusDataByOffset(DeviceExtension, &Decode, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(Decode));

        Physical.QuadPart = RomBase;
        Rom = MmMapIoSpace(Physical, RomSize, MmNonCached);
        if (Rom != NULL)
        {
            Copied = min(Length, RomSize - Offset);
            READ_REGISTER_BUFFER_UCHAR(Rom + Offset, Buffer, Copied);
            MmUnmapIoSpace(Rom, RomSize);
        }

        PciPdoSetBusDataByOffset(DeviceExtension, &Disabled, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(Disabled));
    }

    PciPdoSetBusDataByOffset(DeviceExtension, &RomBar, RomOffset, sizeof(RomBar));
    PciPdoSetBusDataByOffset(DeviceExtension, &Header.Command, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(Header.Command));

    KeSetEvent(&PciRomLock, IO_NO_INCREMENT, FALSE);
    return Copied;
}

static GET_SET_DEVICE_DATA InterfaceBusGetBusData;

static
ULONG
NTAPI
InterfaceBusGetBusData(
    IN PVOID Context,
    IN ULONG DataType,
    IN PVOID Buffer,
    IN ULONG Offset,
    IN ULONG Length)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    ULONG Size;

    DPRINT("InterfaceBusGetBusData(%p 0x%lx %p 0x%lx 0x%lx) called\n",
           Context, DataType, Buffer, Offset, Length);

    if (DataType == PCI_WHICHSPACE_ROM)
    {
        DeviceExtension = (PPDO_DEVICE_EXTENSION)((PDEVICE_OBJECT)Context)->DeviceExtension;
        return PciPdoReadRom(DeviceExtension, Buffer, Offset, Length);
    }

    if (DataType != PCI_WHICHSPACE_CONFIG && DataType != PCIConfiguration)
    {
        DPRINT("Unknown DataType %lu\n", DataType);
        return 0;
    }

    DeviceExtension = (PPDO_DEVICE_EXTENSION)((PDEVICE_OBJECT)Context)->DeviceExtension;

    /* Get PCI configuration space */
    Size = PciPdoGetBusDataByOffset(DeviceExtension,
                                    Buffer,
                                    Offset,
                                    Length);
    return Size;
}


static BOOLEAN NTAPI
InterfacePciDevicePresent(
    IN USHORT VendorID,
    IN USHORT DeviceID,
    IN UCHAR RevisionID,
    IN USHORT SubVendorID,
    IN USHORT SubSystemID,
    IN ULONG Flags)
{
    PFDO_DEVICE_EXTENSION FdoDeviceExtension;
    PPCI_DEVICE PciDevice;
    PLIST_ENTRY CurrentBus, CurrentEntry;
    KIRQL OldIrql;
    BOOLEAN Found = FALSE;

    KeAcquireSpinLock(&DriverExtension->BusListLock, &OldIrql);
    CurrentBus = DriverExtension->BusListHead.Flink;
    while (!Found && CurrentBus != &DriverExtension->BusListHead)
    {
        FdoDeviceExtension = CONTAINING_RECORD(CurrentBus, FDO_DEVICE_EXTENSION, ListEntry);

        KeAcquireSpinLockAtDpcLevel(&FdoDeviceExtension->DeviceListLock);
        CurrentEntry = FdoDeviceExtension->DeviceListHead.Flink;
        while (!Found && CurrentEntry != &FdoDeviceExtension->DeviceListHead)
        {
            PciDevice = CONTAINING_RECORD(CurrentEntry, PCI_DEVICE, ListEntry);
            if (PciDevice->PciConfig.VendorID == VendorID &&
                PciDevice->PciConfig.DeviceID == DeviceID)
            {
                if (!(Flags & PCI_USE_SUBSYSTEM_IDS) ||
                    /* TODO: a bridge's subsystem is its capability 0Dh value, as in pciids.c */
                    (PciDevice->PciConfig.u.type0.SubVendorID == SubVendorID &&
                     PciDevice->PciConfig.u.type0.SubSystemID == SubSystemID))
                {
                    if (!(Flags & PCI_USE_REVISION) ||
                        PciDevice->PciConfig.RevisionID == RevisionID)
                    {
                        DPRINT("Found the PCI device\n");
                        Found = TRUE;
                    }
                }
            }

            CurrentEntry = CurrentEntry->Flink;
        }

        KeReleaseSpinLockFromDpcLevel(&FdoDeviceExtension->DeviceListLock);
        CurrentBus = CurrentBus->Flink;
    }
    KeReleaseSpinLock(&DriverExtension->BusListLock, OldIrql);

    return Found;
}


static BOOLEAN
CheckPciDevice(
    IN PPCI_COMMON_CONFIG PciConfig,
    IN PPCI_DEVICE_PRESENCE_PARAMETERS Parameters)
{
    if ((Parameters->Flags & PCI_USE_VENDEV_IDS) &&
        (PciConfig->VendorID != Parameters->VendorID ||
         PciConfig->DeviceID != Parameters->DeviceID))
    {
        return FALSE;
    }

    if ((Parameters->Flags & PCI_USE_CLASS_SUBCLASS) &&
        (PciConfig->BaseClass != Parameters->BaseClass ||
         PciConfig->SubClass != Parameters->SubClass))
    {
        return FALSE;
    }

    if ((Parameters->Flags & PCI_USE_PROGIF) &&
         PciConfig->ProgIf != Parameters->ProgIf)
    {
        return FALSE;
    }

    if ((Parameters->Flags & PCI_USE_SUBSYSTEM_IDS) &&
        /* TODO: a bridge's subsystem is its capability 0Dh value, as in pciids.c */
        (PciConfig->u.type0.SubVendorID != Parameters->SubVendorID ||
         PciConfig->u.type0.SubSystemID != Parameters->SubSystemID))
    {
        return FALSE;
    }

    if ((Parameters->Flags & PCI_USE_REVISION) &&
        PciConfig->RevisionID != Parameters->RevisionID)
    {
        return FALSE;
    }

    return TRUE;
}


static BOOLEAN NTAPI
InterfacePciDevicePresentEx(
    IN PVOID Context,
    IN PPCI_DEVICE_PRESENCE_PARAMETERS Parameters)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    PFDO_DEVICE_EXTENSION MyFdoDeviceExtension;
    PFDO_DEVICE_EXTENSION FdoDeviceExtension;
    PPCI_DEVICE PciDevice;
    PLIST_ENTRY CurrentBus, CurrentEntry;
    KIRQL OldIrql;
    BOOLEAN Found = FALSE;

    DPRINT("InterfacePciDevicePresentEx(%p %p) called\n",
           Context, Parameters);

    if (!Parameters || Parameters->Size != sizeof(PCI_DEVICE_PRESENCE_PARAMETERS))
        return FALSE;

    DeviceExtension = (PPDO_DEVICE_EXTENSION)((PDEVICE_OBJECT)Context)->DeviceExtension;
    MyFdoDeviceExtension = (PFDO_DEVICE_EXTENSION)DeviceExtension->Fdo->DeviceExtension;

    if (Parameters->Flags & PCI_USE_LOCAL_DEVICE)
    {
        ULONG DeviceNumber = DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber;

        KeAcquireSpinLock(&MyFdoDeviceExtension->DeviceListLock, &OldIrql);
        for (CurrentEntry = MyFdoDeviceExtension->DeviceListHead.Flink;
             !Found && CurrentEntry != &MyFdoDeviceExtension->DeviceListHead;
             CurrentEntry = CurrentEntry->Flink)
        {
            PciDevice = CONTAINING_RECORD(CurrentEntry, PCI_DEVICE, ListEntry);

            if (PciDevice->SlotNumber.u.bits.DeviceNumber == DeviceNumber &&
                CheckPciDevice(&PciDevice->PciConfig, Parameters))
            {
                Found = TRUE;
            }
        }
        KeReleaseSpinLock(&MyFdoDeviceExtension->DeviceListLock, OldIrql);

        return Found;
    }

    KeAcquireSpinLock(&DriverExtension->BusListLock, &OldIrql);
    CurrentBus = DriverExtension->BusListHead.Flink;
    while (!Found && CurrentBus != &DriverExtension->BusListHead)
    {
        FdoDeviceExtension = CONTAINING_RECORD(CurrentBus, FDO_DEVICE_EXTENSION, ListEntry);
        if (!(Parameters->Flags & PCI_USE_LOCAL_BUS) || FdoDeviceExtension == MyFdoDeviceExtension)
        {
            KeAcquireSpinLockAtDpcLevel(&FdoDeviceExtension->DeviceListLock);
            CurrentEntry = FdoDeviceExtension->DeviceListHead.Flink;
            while (!Found && CurrentEntry != &FdoDeviceExtension->DeviceListHead)
            {
                PciDevice = CONTAINING_RECORD(CurrentEntry, PCI_DEVICE, ListEntry);

                if (CheckPciDevice(&PciDevice->PciConfig, Parameters))
                {
                    DPRINT("Found the PCI device\n");
                    Found = TRUE;
                }

                CurrentEntry = CurrentEntry->Flink;
            }

            KeReleaseSpinLockFromDpcLevel(&FdoDeviceExtension->DeviceListLock);
        }
        CurrentBus = CurrentBus->Flink;
    }
    KeReleaseSpinLock(&DriverExtension->BusListLock, OldIrql);

    return Found;
}


static VOID PciSaveMsiState(_In_ PPDO_DEVICE_EXTENSION DeviceExtension);
static VOID PciRestoreMsiState(_In_ PPDO_DEVICE_EXTENSION DeviceExtension);

UCHAR
PciPdoExpressPortType(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    USHORT Capabilities;
    UCHAR Offset;

    if (!PciPdoFindCapability(DeviceExtension, PCI_CAPABILITY_ID_PCI_EXPRESS, &Offset) ||
        PciPdoGetBusDataByOffset(DeviceExtension, &Capabilities, Offset + 2, sizeof(Capabilities)) != sizeof(Capabilities))
    {
        return MAXUCHAR;
    }
    return (UCHAR)((Capabilities >> 4) & 0xF);
}

static
PPDO_DEVICE_EXTENSION
PciPdoRootPortAbove(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPDO_DEVICE_EXTENSION Bridge;
    UCHAR PortType;

    if (DeviceExtension->Fdo == NULL)
        return NULL;
    PortType = PciPdoExpressPortType(DeviceExtension);
    if (PortType != PciExpressEndpoint && PortType != PciExpressLegacyEndpoint)
        return NULL;
    Bridge = ((PFDO_DEVICE_EXTENSION)DeviceExtension->Fdo->DeviceExtension)->ParentPdo;
    if (Bridge == NULL || PciPdoExpressPortType(Bridge) != PciExpressRootPort)
        return NULL;
    return Bridge;
}

static
VOID
PciPdoAlignMaxPayloadSize(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER Capabilities;
    PCI_EXPRESS_DEVICE_CONTROL_REGISTER PortControl;
    PCI_EXPRESS_DEVICE_CONTROL_REGISTER Control;
    PPDO_DEVICE_EXTENSION Port;
    UCHAR PortOffset;
    UCHAR Offset;
    UCHAR PortType;

    PAGED_CODE();

    if (DeviceExtension->Fdo == NULL)
        return;
    Port = ((PFDO_DEVICE_EXTENSION)DeviceExtension->Fdo->DeviceExtension)->ParentPdo;
    if (Port == NULL)
        return;
    PortType = PciPdoExpressPortType(Port);
    if (PortType != PciExpressRootPort && PortType != PciExpressDownstreamSwitchPort)
        return;
    if (!PciPdoFindCapability(Port, PCI_CAPABILITY_ID_PCI_EXPRESS, &PortOffset) ||
        !PciPdoFindCapability(DeviceExtension, PCI_CAPABILITY_ID_PCI_EXPRESS, &Offset) ||
        PciPdoGetBusDataByOffset(Port, &PortControl.AsUSHORT,
                                 PortOffset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl),
                                 sizeof(PortControl.AsUSHORT)) != sizeof(PortControl.AsUSHORT) ||
        PciPdoGetBusDataByOffset(DeviceExtension, &Capabilities.AsULONG,
                                 Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceCapabilities),
                                 sizeof(Capabilities.AsULONG)) != sizeof(Capabilities.AsULONG) ||
        PciPdoGetBusDataByOffset(DeviceExtension, &Control.AsUSHORT,
                                 Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl),
                                 sizeof(Control.AsUSHORT)) != sizeof(Control.AsUSHORT))
    {
        return;
    }
    if (Control.MaxPayloadSize == PortControl.MaxPayloadSize)
        return;
    if (Capabilities.MaxPayloadSizeSupported < PortControl.MaxPayloadSize)
    {
        /* FIXME: the port and its other functions are not lowered to what this function can receive */
        DPRINT1("PCI PDO: %02x:%02x.%u receives at most %u bytes but its port sends up to %u\n",
                (UCHAR)DeviceExtension->PciDevice->BusNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                128U << Capabilities.MaxPayloadSizeSupported,
                128U << PortControl.MaxPayloadSize);
        return;
    }

    DPRINT1("PCI PDO: %02x:%02x.%u max payload %u -> %u bytes to match its port\n",
            (UCHAR)DeviceExtension->PciDevice->BusNumber,
            DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
            DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
            128U << Control.MaxPayloadSize,
            128U << PortControl.MaxPayloadSize);
    Control.MaxPayloadSize = PortControl.MaxPayloadSize;
    PciPdoSetBusDataByOffset(DeviceExtension, &Control.AsUSHORT,
                             Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl),
                             sizeof(Control.AsUSHORT));
}

static
BOOLEAN
PciPdoIsDisplayController(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPCI_COMMON_CONFIG Config = &DeviceExtension->PciDevice->PciConfig;

    return (Config->BaseClass == PCI_CLASS_DISPLAY_CTLR && Config->SubClass == PCI_SUBCLASS_VID_VGA_CTLR) ||
           (Config->BaseClass == PCI_CLASS_PRE_20 && Config->SubClass == PCI_SUBCLASS_PRE_20_VGA);
}

static
ULONG
NTAPI
PciRootPortReadConfigSpace(
    _In_ PVOID Context,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PPDO_DEVICE_EXTENSION RootPort = PciPdoRootPortAbove(((PDEVICE_OBJECT)Context)->DeviceExtension);

    if (RootPort == NULL || Length > PCI_EXTENDED_CONFIG_LENGTH || Offset > PCI_EXTENDED_CONFIG_LENGTH - Length)
    {
        RtlFillMemory(Buffer, Length, 0xFF);
        return 0;
    }
    return PciPdoGetBusDataByOffset(RootPort, Buffer, Offset, Length);
}

static
ULONG
NTAPI
PciRootPortWriteConfigSpace(
    _In_ PVOID Context,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PPDO_DEVICE_EXTENSION RootPort = PciPdoRootPortAbove(((PDEVICE_OBJECT)Context)->DeviceExtension);

    if (RootPort == NULL || Length > PCI_EXTENDED_CONFIG_LENGTH || Offset > PCI_EXTENDED_CONFIG_LENGTH - Length)
        return 0;
    return PciPdoSetBusDataByOffset(RootPort, Buffer, Offset, Length);
}

static
VOID
PciReleaseQuiescentPeers(
    _In_ PVOID Tag,
    _In_reads_(Count) PDEVICE_OBJECT *Peers,
    _In_ ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
        IoReleaseRemoveLock(&((PPDO_DEVICE_EXTENSION)Peers[Index]->DeviceExtension)->RemoveLock, Tag);
    ExFreePoolWithTag(Peers, TAG_PCI);
}

static
NTSTATUS
NTAPI
PciEnterLinkQuiescentMode(
    _Inout_ PVOID Context)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = ((PDEVICE_OBJECT)Context)->DeviceExtension;
    PFDO_DEVICE_EXTENSION FdoExtension = DeviceExtension->Fdo->DeviceExtension;
    PDEVICE_OBJECT *Peers;
    PLIST_ENTRY Entry;
    ULONG Capacity = 0;
    ULONG Count = 0;
    ULONG Index;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL || DeviceExtension->LinkQuiescent)
        return STATUS_UNSUCCESSFUL;
    if (DeviceExtension->Common.DevicePowerState != PowerDeviceD0)
        return STATUS_INVALID_DEVICE_STATE;

    KeWaitForSingleObject(&FdoExtension->LinkQuiescentLock, Executive, KernelMode, FALSE, NULL);

    KeAcquireSpinLock(&FdoExtension->DeviceListLock, &OldIrql);
    for (Entry = FdoExtension->DeviceListHead.Flink; Entry != &FdoExtension->DeviceListHead; Entry = Entry->Flink)
        Capacity++;
    KeReleaseSpinLock(&FdoExtension->DeviceListLock, OldIrql);

    Peers = ExAllocatePoolWithTag(NonPagedPool, max(Capacity, 1) * sizeof(*Peers), TAG_PCI);
    if (Peers == NULL)
    {
        KeSetEvent(&FdoExtension->LinkQuiescentLock, IO_NO_INCREMENT, FALSE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    KeAcquireSpinLock(&FdoExtension->DeviceListLock, &OldIrql);
    for (Entry = FdoExtension->DeviceListHead.Flink;
         Entry != &FdoExtension->DeviceListHead && Count < Capacity;
         Entry = Entry->Flink)
    {
        PPCI_DEVICE Device = CONTAINING_RECORD(Entry, PCI_DEVICE, ListEntry);

        if (Device->Pdo == NULL)
            continue;
        Status = IoAcquireRemoveLock(&((PPDO_DEVICE_EXTENSION)Device->Pdo->DeviceExtension)->RemoveLock, Context);
        if (!NT_SUCCESS(Status))
            break;
        Peers[Count++] = Device->Pdo;
    }
    KeReleaseSpinLock(&FdoExtension->DeviceListLock, OldIrql);

    if (!NT_SUCCESS(Status))
    {
        PciReleaseQuiescentPeers(Context, Peers, Count);
        KeSetEvent(&FdoExtension->LinkQuiescentLock, IO_NO_INCREMENT, FALSE);
        return Status;
    }

    for (Index = 0; Index < Count; Index++)
    {
        PPDO_DEVICE_EXTENSION Peer = Peers[Index]->DeviceExtension;

        PciSaveDeviceConfig(Peer->PciDevice);
        PciSaveMsiState(Peer);
    }
    DeviceExtension->QuiescentPeers = Peers;
    DeviceExtension->QuiescentPeerCount = Count;
    DeviceExtension->LinkQuiescent = TRUE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PciExitLinkQuiescentMode(
    _Inout_ PVOID Context)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = ((PDEVICE_OBJECT)Context)->DeviceExtension;
    PFDO_DEVICE_EXTENSION FdoExtension = DeviceExtension->Fdo->DeviceExtension;
    ULONG Index;

    if (!DeviceExtension->LinkQuiescent)
        return STATUS_INVALID_DEVICE_STATE;

    for (Index = 0; Index < DeviceExtension->QuiescentPeerCount; Index++)
    {
        PPDO_DEVICE_EXTENSION Peer = DeviceExtension->QuiescentPeers[Index]->DeviceExtension;

        PciRestoreDeviceConfig(Peer->PciDevice);
        PciRestoreMsiState(Peer);
    }
    PciReleaseQuiescentPeers(Context, DeviceExtension->QuiescentPeers, DeviceExtension->QuiescentPeerCount);
    DeviceExtension->QuiescentPeers = NULL;
    DeviceExtension->QuiescentPeerCount = 0;
    DeviceExtension->LinkQuiescent = FALSE;
    KeSetEvent(&FdoExtension->LinkQuiescentLock, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
PciPdoQueryD3Cold(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ SYSTEM_POWER_STATE SystemState,
    _Out_ PACPI_PCI_D3COLD_INFORMATION Information)
{
    PPCI_DEVICE Device = DeviceExtension->PciDevice;

    return PciAcpiQueryD3Cold(PciPdoGetSegment(DeviceExtension), Device->BusNumber,
                              Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber,
                              SystemState, Information);
}

static
VOID
NTAPI
PciD3ColdSetSupport(
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context,
    _In_ BOOLEAN D3ColdSupport)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = ((PDEVICE_OBJECT)Context)->DeviceExtension;

    PAGED_CODE();

    /* TODO: publish DEVPKEY_PciDevice_D3ColdSupport (the key is not in the SDK headers) */
    DeviceExtension->D3ColdEnabled = D3ColdSupport;
}

static
NTSTATUS
NTAPI
PciD3ColdGetIdleWakeInfo(
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context,
    _In_ SYSTEM_POWER_STATE SystemPowerState,
    _Out_ PDEVICE_WAKE_DEPTH DeepestWakeableDstate)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = ((PDEVICE_OBJECT)Context)->DeviceExtension;
    ACPI_PCI_D3COLD_INFORMATION Information;

    PAGED_CODE();

    if (NT_SUCCESS(PciPdoQueryD3Cold(DeviceExtension, SystemPowerState, &Information)) &&
        NT_SUCCESS(Information.IdleWakeStatus))
    {
        *DeepestWakeableDstate = (DEVICE_WAKE_DEPTH)Information.IdleWakeDepth;
        return STATUS_SUCCESS;
    }

    if (SystemPowerState != PowerSystemWorking)
        return STATUS_NOT_IMPLEMENTED;

    /* FIXME: Windows 11 derives an S0 depth from PME support and the parent bus for some functions; LiberNT reports not wakeable */
    *DeepestWakeableDstate = DeviceWakeDepthNotWakeable;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PciD3ColdGetCapability(
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context,
    _Out_ PBOOLEAN D3ColdSupported)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = ((PDEVICE_OBJECT)Context)->DeviceExtension;
    ACPI_PCI_D3COLD_INFORMATION Information;

    PAGED_CODE();

    if (NT_SUCCESS(PciPdoQueryD3Cold(DeviceExtension, PowerSystemWorking, &Information)))
    {
        *D3ColdSupported = Information.D3ColdCapable;
        return STATUS_SUCCESS;
    }

    /* FIXME: Windows 11 takes the answer from a parent bus value for functions without ACPI objects; LiberNT reports FALSE */
    *D3ColdSupported = FALSE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PciD3ColdGetBusDriverSupport(
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context,
    _Out_ PBOOLEAN D3ColdSupported)
{
    UNREFERENCED_PARAMETER(Context);

    *D3ColdSupported = TRUE;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
PciD3ColdGetLastTransitionStatus(
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context,
    _Out_ PD3COLD_LAST_TRANSITION_STATUS LastTransitionStatus)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = ((PDEVICE_OBJECT)Context)->DeviceExtension;

    *LastTransitionStatus = DeviceExtension->D3ColdAcpiDevice ? DeviceExtension->D3ColdLastTransition :
                                                                LastDStateTransitionStatusUnknown;
}

static
VOID
PciPdoSleepMs(
    _In_ ULONG Milliseconds)
{
    LARGE_INTEGER Delay;

    Delay.QuadPart = -10000LL * Milliseconds;
    KeDelayExecutionThread(KernelMode, FALSE, &Delay);
}

static
BOOLEAN
PciPdoSupportsFlr(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _Out_ PUCHAR ExpressOffset)
{
    PCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER Capabilities;

    *ExpressOffset = 0;
    if (!PciPdoFindCapability(DeviceExtension, PCI_CAPABILITY_ID_PCI_EXPRESS, ExpressOffset) ||
        PciPdoGetBusDataByOffset(DeviceExtension, &Capabilities.AsULONG,
                                 *ExpressOffset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceCapabilities),
                                 sizeof(Capabilities.AsULONG)) != sizeof(Capabilities.AsULONG))
    {
        return FALSE;
    }
    return Capabilities.FunctionLevelResetCapability != 0;
}

static
NTSTATUS
PciPdoFunctionLevelReset(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ UCHAR Offset)
{
    PCI_EXPRESS_CAPABILITIES_REGISTER Express;
    PCI_EXPRESS_DEVICE_CONTROL_REGISTER Control, Reset;
    PCI_EXPRESS_DEVICE_STATUS_REGISTER DeviceStatus;
    USHORT LinkControl = 0, Control2 = 0, LinkControl2 = 0;
    BOOLEAN Version2;
    ULONG Waited, Id = MAXULONG;

    if (PciPdoGetBusDataByOffset(DeviceExtension, &Express.AsUSHORT,
                                 Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, ExpressCapabilities),
                                 sizeof(Express.AsUSHORT)) != sizeof(Express.AsUSHORT) ||
        PciPdoGetBusDataByOffset(DeviceExtension, &Control.AsUSHORT,
                                 Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl),
                                 sizeof(Control.AsUSHORT)) != sizeof(Control.AsUSHORT))
    {
        return STATUS_DEVICE_NOT_CONNECTED;
    }
    Version2 = Express.CapabilityVersion >= 2;
    PciPdoGetBusDataByOffset(DeviceExtension, &LinkControl, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl),
                             sizeof(LinkControl));
    if (Version2)
    {
        PciPdoGetBusDataByOffset(DeviceExtension, &Control2, Offset + PCI_EXPRESS_DEVICE_CONTROL2_OFFSET, sizeof(Control2));
        PciPdoGetBusDataByOffset(DeviceExtension, &LinkControl2, Offset + PCI_EXPRESS_LINK_CONTROL2_OFFSET,
                                 sizeof(LinkControl2));
    }
    PciSaveDeviceConfig(DeviceExtension->PciDevice);
    PciSaveMsiState(DeviceExtension);

    for (Waited = 0; Waited < PCI_FLR_PENDING_WAIT_MS; Waited += PCI_FLR_POLL_MS)
    {
        if (PciPdoGetBusDataByOffset(DeviceExtension, &DeviceStatus.AsUSHORT,
                                     Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceStatus),
                                     sizeof(DeviceStatus.AsUSHORT)) != sizeof(DeviceStatus.AsUSHORT) ||
            !DeviceStatus.TransactionsPending)
        {
            break;
        }
        PciPdoSleepMs(PCI_FLR_POLL_MS);
    }

    Reset.AsUSHORT = Control.AsUSHORT;
    Reset.InitiateFunctionLevelReset = 1;
    PciPdoSetBusDataByOffset(DeviceExtension, &Reset.AsUSHORT, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl),
                             sizeof(Reset.AsUSHORT));
    PciPdoSleepMs(PCI_FLR_SETTLE_MS);
    for (Waited = 0;; Waited += PCI_FLR_POLL_MS)
    {
        if (PciPdoGetBusDataByOffset(DeviceExtension, &Id, 0, sizeof(Id)) == sizeof(Id) && Id != MAXULONG && Id != 0)
            break;
        if (Waited >= PCI_FLR_READY_WAIT_MS)
        {
            DPRINT1("PCI: function %02lx:%02lx.%lx did not return from its function-level reset\n",
                    DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                    DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
            return STATUS_DEVICE_NOT_CONNECTED;
        }
        PciPdoSleepMs(PCI_FLR_POLL_MS);
    }

    Control.InitiateFunctionLevelReset = 0;
    PciPdoSetBusDataByOffset(DeviceExtension, &Control.AsUSHORT, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl),
                             sizeof(Control.AsUSHORT));
    PciPdoSetBusDataByOffset(DeviceExtension, &LinkControl, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl),
                             sizeof(LinkControl));
    if (Version2)
    {
        PciPdoSetBusDataByOffset(DeviceExtension, &Control2, Offset + PCI_EXPRESS_DEVICE_CONTROL2_OFFSET, sizeof(Control2));
        PciPdoSetBusDataByOffset(DeviceExtension, &LinkControl2, Offset + PCI_EXPRESS_LINK_CONTROL2_OFFSET,
                                 sizeof(LinkControl2));
    }
    PciRestoreDeviceConfig(DeviceExtension->PciDevice);
    PciRestoreMsiState(DeviceExtension);
    return STATUS_SUCCESS;
}

static
NTSTATUS
PciDeviceReset(
    _In_ PVOID InterfaceContext,
    _In_ DEVICE_RESET_TYPE ResetType,
    _In_ ULONG Flags,
    _In_opt_ PVOID ResetParameters)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = ((PDEVICE_OBJECT)InterfaceContext)->DeviceExtension;
    PFUNCTION_LEVEL_DEVICE_RESET_PARAMETERS Parameters = ResetParameters;
    PDEVICE_RESET_COMPLETION Completion = NULL;
    UCHAR Offset;
    NTSTATUS Status;

    if (ResetType != FunctionLevelDeviceReset)
        return STATUS_NOT_SUPPORTED;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    if (Parameters != NULL && Parameters->Size >= sizeof(*Parameters))
        Completion = Parameters->DeviceResetCompletion;

    UNREFERENCED_PARAMETER(Flags);
    if (!DeviceExtension->Started)
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    else if (!PciPdoSupportsFlr(DeviceExtension, &Offset))
        Status = STATUS_NOT_SUPPORTED;
    else if (DeviceExtension->Common.DevicePowerState != PowerDeviceD0)
        Status = STATUS_INVALID_DEVICE_STATE;
    else
        Status = PciPdoFunctionLevelReset(DeviceExtension, Offset);

    if (Completion != NULL)
        Completion(Status, Parameters->CompletionContext);
    return Status;
}

static NTSTATUS
PdoQueryInterface(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Irp);

    if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                         &GUID_BUS_INTERFACE_STANDARD, sizeof(GUID)) == sizeof(GUID))
    {
        /* BUS_INTERFACE_STANDARD */
        if (IrpSp->Parameters.QueryInterface.Version < 1)
            Status = STATUS_NOT_SUPPORTED;
        else if (IrpSp->Parameters.QueryInterface.Size < sizeof(BUS_INTERFACE_STANDARD))
            Status = STATUS_BUFFER_TOO_SMALL;
        else
        {
            PBUS_INTERFACE_STANDARD BusInterface;
            BusInterface = (PBUS_INTERFACE_STANDARD)IrpSp->Parameters.QueryInterface.Interface;
            BusInterface->Size = sizeof(BUS_INTERFACE_STANDARD);
            BusInterface->Version = 1;
            BusInterface->TranslateBusAddress = InterfaceBusTranslateBusAddress;
            BusInterface->GetDmaAdapter = InterfaceBusGetDmaAdapter;
            BusInterface->SetBusData = InterfaceBusSetBusData;
            BusInterface->GetBusData = InterfaceBusGetBusData;
            Status = STATUS_SUCCESS;
        }
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_ACPI_INTERFACE_STANDARD2, sizeof(GUID)) == sizeof(GUID))
    {
        /*
         * ACPI notifications on this function's own namespace node.  On
         * Windows acpi.sys answers this as a filter beneath the device; here
         * it is fetched from acpi.sys for the PDO's location.
         */
        if (IrpSp->Parameters.QueryInterface.Version < 1)
            Status = STATUS_NOT_SUPPORTED;
        else if (IrpSp->Parameters.QueryInterface.Size < sizeof(ACPI_INTERFACE_STANDARD2))
            Status = STATUS_BUFFER_TOO_SMALL;
        else
        {
            PPDO_DEVICE_EXTENSION PdoExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
            ULONG Segment = 0;

            if (PdoExtension->Fdo)
                Segment = ((PFDO_DEVICE_EXTENSION)PdoExtension->Fdo->DeviceExtension)->BusSegment;
            Status = PciAcpiQueryNotifyInterface(
                         Segment,
                         PdoExtension->PciDevice->BusNumber,
                         PdoExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                         PdoExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                         (PACPI_INTERFACE_STANDARD2)IrpSp->Parameters.QueryInterface.Interface);
            /* No namespace node means no notifications: not this bus's
             * interface to give. */
            if (Status == STATUS_NOT_FOUND)
                Status = STATUS_NOT_SUPPORTED;
            return Status;
        }
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_PCI_DEVICE_PRESENT_INTERFACE, sizeof(GUID)) == sizeof(GUID))
    {
        /* PCI_DEVICE_PRESENT_INTERFACE */
        if (IrpSp->Parameters.QueryInterface.Version < 1)
            Status = STATUS_NOT_SUPPORTED;
        else if (IrpSp->Parameters.QueryInterface.Size < sizeof(PCI_DEVICE_PRESENT_INTERFACE))
            Status = STATUS_BUFFER_TOO_SMALL;
        else
        {
            PPCI_DEVICE_PRESENT_INTERFACE PciDevicePresentInterface;
            PciDevicePresentInterface = (PPCI_DEVICE_PRESENT_INTERFACE)IrpSp->Parameters.QueryInterface.Interface;
            PciDevicePresentInterface->Size = sizeof(PCI_DEVICE_PRESENT_INTERFACE);
            PciDevicePresentInterface->Version = 1;
            PciDevicePresentInterface->IsDevicePresent = InterfacePciDevicePresent;
            PciDevicePresentInterface->IsDevicePresentEx = InterfacePciDevicePresentEx;
            Status = STATUS_SUCCESS;
        }
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_MSIX_TABLE_CONFIG_INTERFACE, sizeof(GUID)) == sizeof(GUID))
    {
        if (IrpSp->Parameters.QueryInterface.Version != PCI_MSIX_TABLE_CONFIG_INTERFACE_VERSION)
        {
            Status = STATUS_NOT_SUPPORTED;
        }
        else if (IrpSp->Parameters.QueryInterface.Size < PCI_MSIX_TABLE_CONFIG_MINIMUM_SIZE)
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            Status = PciPdoGetMsixConfigInterface(
                         (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension,
                         (PPCI_MSIX_TABLE_CONFIG_INTERFACE)IrpSp->Parameters.QueryInterface.Interface,
                         IrpSp->Parameters.QueryInterface.Size);
        }
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_AGP_TARGET_BUS_INTERFACE_STANDARD, sizeof(GUID)) == sizeof(GUID))
    {
        DPRINT("GUID_AGP_TARGET_BUS_INTERFACE_STANDARD requested\n");
        Status = STATUS_NOT_SUPPORTED;
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_PCI_PME_INTERFACE, sizeof(GUID)) == sizeof(GUID))
    {
        DPRINT("GUID_PCI_PME_INTERFACE requested\n");
        Status = STATUS_NOT_SUPPORTED;
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_PCI_EXPRESS_LINK_QUIESCENT_INTERFACE, sizeof(GUID)) == sizeof(GUID))
    {
        PPDO_DEVICE_EXTENSION PdoExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

        if (IrpSp->Parameters.QueryInterface.Version != PCI_EXPRESS_LINK_QUIESCENT_INTERFACE_VERSION ||
            !PciPdoIsDisplayController(PdoExtension) || PciPdoRootPortAbove(PdoExtension) == NULL)
        {
            Status = STATUS_NOT_SUPPORTED;
        }
        else if (IrpSp->Parameters.QueryInterface.Size < sizeof(PCI_EXPRESS_LINK_QUIESCENT_INTERFACE))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            PPCI_EXPRESS_LINK_QUIESCENT_INTERFACE Quiescent;

            Quiescent = (PPCI_EXPRESS_LINK_QUIESCENT_INTERFACE)IrpSp->Parameters.QueryInterface.Interface;
            Quiescent->Size = sizeof(PCI_EXPRESS_LINK_QUIESCENT_INTERFACE);
            Quiescent->Version = PCI_EXPRESS_LINK_QUIESCENT_INTERFACE_VERSION;
            Quiescent->PciExpressEnterLinkQuiescentMode = PciEnterLinkQuiescentMode;
            Quiescent->PciExpressExitLinkQuiescentMode = PciExitLinkQuiescentMode;
            Status = STATUS_SUCCESS;
        }
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_PCI_EXPRESS_ROOT_PORT_INTERFACE, sizeof(GUID)) == sizeof(GUID))
    {
        if (IrpSp->Parameters.QueryInterface.Version != PCI_EXPRESS_ROOT_PORT_INTERFACE_VERSION ||
            PciPdoRootPortAbove((PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension) == NULL)
        {
            Status = STATUS_NOT_SUPPORTED;
        }
        else if (IrpSp->Parameters.QueryInterface.Size < sizeof(PCI_EXPRESS_ROOT_PORT_INTERFACE))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            PPCI_EXPRESS_ROOT_PORT_INTERFACE RootPortInterface;

            RootPortInterface = (PPCI_EXPRESS_ROOT_PORT_INTERFACE)IrpSp->Parameters.QueryInterface.Interface;
            RootPortInterface->Size = sizeof(PCI_EXPRESS_ROOT_PORT_INTERFACE);
            RootPortInterface->Version = PCI_EXPRESS_ROOT_PORT_INTERFACE_VERSION;
            RootPortInterface->ReadConfigSpace = PciRootPortReadConfigSpace;
            RootPortInterface->WriteConfigSpace = PciRootPortWriteConfigSpace;
            Status = STATUS_SUCCESS;
        }
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_D3COLD_SUPPORT_INTERFACE, sizeof(GUID)) == sizeof(GUID))
    {
        if (IrpSp->Parameters.QueryInterface.Version != D3COLD_SUPPORT_INTERFACE_VERSION)
        {
            Status = STATUS_NOT_SUPPORTED;
        }
        else if (IrpSp->Parameters.QueryInterface.Size < sizeof(D3COLD_SUPPORT_INTERFACE))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            PPDO_DEVICE_EXTENSION PdoExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
            PD3COLD_SUPPORT_INTERFACE D3Cold;
            ACPI_PCI_D3COLD_INFORMATION Information;

            PdoExtension->D3ColdAcpiDevice = NT_SUCCESS(PciPdoQueryD3Cold(PdoExtension, PowerSystemWorking, &Information));
            D3Cold = (PD3COLD_SUPPORT_INTERFACE)IrpSp->Parameters.QueryInterface.Interface;
            D3Cold->Size = sizeof(D3COLD_SUPPORT_INTERFACE);
            D3Cold->Version = D3COLD_SUPPORT_INTERFACE_VERSION;
            D3Cold->SetD3ColdSupport = PciD3ColdSetSupport;
            D3Cold->GetIdleWakeInfo = PciD3ColdGetIdleWakeInfo;
            D3Cold->GetD3ColdCapability = PciD3ColdGetCapability;
            D3Cold->GetBusDriverD3ColdSupport = PciD3ColdGetBusDriverSupport;
            D3Cold->GetLastTransitionStatus = PciD3ColdGetLastTransitionStatus;
            Status = STATUS_SUCCESS;
        }
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_DEVICE_RESET_INTERFACE_STANDARD, sizeof(GUID)) == sizeof(GUID))
    {
        if (IrpSp->Parameters.QueryInterface.Version < DEVICE_RESET_INTERFACE_VERSION)
        {
            Status = STATUS_NOT_SUPPORTED;
        }
        else if (IrpSp->Parameters.QueryInterface.Size < RTL_SIZEOF_THROUGH_FIELD(DEVICE_RESET_INTERFACE_STANDARD, Reserved))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            PDEVICE_RESET_INTERFACE_STANDARD Reset;
            UCHAR Offset;

            Reset = (PDEVICE_RESET_INTERFACE_STANDARD)IrpSp->Parameters.QueryInterface.Interface;
            RtlZeroMemory(Reset, min(IrpSp->Parameters.QueryInterface.Size, sizeof(*Reset)));
            Reset->Size = RTL_SIZEOF_THROUGH_FIELD(DEVICE_RESET_INTERFACE_STANDARD, Reserved);
            Reset->Version = DEVICE_RESET_INTERFACE_VERSION;
            Reset->DeviceReset = PciDeviceReset;
            Reset->SupportedResetTypes =
                PciPdoSupportsFlr((PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension, &Offset) ?
                (1UL << FunctionLevelDeviceReset) : 0;
            Status = STATUS_SUCCESS;
        }
    }
    else if (RtlCompareMemory(IrpSp->Parameters.QueryInterface.InterfaceType,
                              &GUID_PCI_VIRTUALIZATION_INTERFACE, sizeof(GUID)) == sizeof(GUID))
    {
        DPRINT("GUID_PCI_VIRTUALIZATION_INTERFACE requested\n");
        Status = STATUS_NOT_SUPPORTED;
    }
    else
    {
        /* Not a supported interface */
        return STATUS_NOT_SUPPORTED;
    }

    if (NT_SUCCESS(Status))
    {
        /* Add a reference for the returned interface */
        PINTERFACE Interface;
        Interface = (PINTERFACE)IrpSp->Parameters.QueryInterface.Interface;
        Interface->Context = DeviceObject;
        Interface->InterfaceReference = InterfaceReference;
        Interface->InterfaceDereference = InterfaceDereference;
        Interface->InterfaceReference(Interface->Context);
    }

    return Status;
}

static
NTSTATUS
PciPdoProgramType0Bars(
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ PCM_RESOURCE_LIST ResourceList)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Assigned[PCI_TYPE0_ADDRESSES];
    BOOLEAN Used[PCI_TYPE0_ADDRESSES];
    PCM_FULL_RESOURCE_DESCRIPTOR FullDescriptor;
    PCI_COMMON_CONFIG *PciConfig = &DeviceExtension->PciDevice->PciConfig;
    ULONG OriginalBars[PCI_TYPE0_ADDRESSES];
    ULONG AssignedCount = 0;
    ULONG FullIndex;
    UCHAR Bar;
    USHORT OriginalCommand;
    USHORT DisabledCommand;
    BOOLEAN DecodeDisabled = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    if (PCI_CONFIGURATION_TYPE(PciConfig) != PCI_DEVICE_TYPE)
        return STATUS_SUCCESS;

    RtlZeroMemory(Assigned, sizeof(Assigned));
    RtlZeroMemory(Used, sizeof(Used));
    RtlCopyMemory(OriginalBars, PciConfig->u.type0.BaseAddresses, sizeof(OriginalBars));
    FullDescriptor = &ResourceList->List[0];
    for (FullIndex = 0; FullIndex < ResourceList->Count; FullIndex++)
    {
        PCM_PARTIAL_RESOURCE_LIST PartialList = &FullDescriptor->PartialResourceList;
        ULONG PartialIndex;

        for (PartialIndex = 0; PartialIndex < PartialList->Count; PartialIndex++)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptor = &PartialList->PartialDescriptors[PartialIndex];

            if (AssignedCount >= RTL_NUMBER_OF(Assigned))
                break;
            if ((PartialDescriptor->Type == CmResourceTypeMemory ||
                 PartialDescriptor->Type == CmResourceTypeMemoryLarge) &&
                !(PartialDescriptor->Flags & CM_RESOURCE_MEMORY_WINDOW_DECODE))
            {
                /* An aperture of 4 GB or more arrives as the large form; it
                 * still describes one base address register. */
                Assigned[AssignedCount++] = PartialDescriptor;
            }
            else if (PartialDescriptor->Type == CmResourceTypePort &&
                     !(PartialDescriptor->Flags & CM_RESOURCE_PORT_WINDOW_DECODE))
            {
                Assigned[AssignedCount++] = PartialDescriptor;
            }
        }

        FullDescriptor = CmiGetNextResourceDescriptor(FullDescriptor);
    }

    OriginalCommand = PciConfig->Command;
    DisabledCommand = OriginalCommand & ~(PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE);

    for (Bar = 0; Bar < PCI_TYPE0_ADDRESSES;)
    {
        UCHAR CurrentBar = Bar;
        UCHAR NextBar;
        ULONGLONG Base;
        ULONGLONG Length;
        ULONGLONG MaximumAddress;
        ULONGLONG AssignedBase = 0;
        ULONGLONG AddressMask;
        ULONGLONG BarValue;
        ULONG Flags;
        ULONG ResourceIndex;
        ULONG LowPart;
        ULONG HighPart = 0;
        ULONG ReadLow = 0;
        ULONG ReadHigh = 0;
        BOOLEAN Found = FALSE;
        BOOLEAN IsIo;

        if (!PdoGetRangeLength(DeviceExtension, CurrentBar, &Base, &Length, &Flags, &NextBar, &MaximumAddress))
        {
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;
        }
        Bar = NextBar;
        if (Length == 0)
            continue;

        IsIo = !!(Flags & PCI_ADDRESS_IO_SPACE);
        if (IsIo && !PciPdoIoBarReachable(DeviceExtension->PciDevice->BusNumber, Base))
            continue;
        for (ResourceIndex = 0; ResourceIndex < AssignedCount; ResourceIndex++)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = Assigned[ResourceIndex];

            if (Used[ResourceIndex])
                continue;
            if (IsIo)
            {
                if (Resource->Type != CmResourceTypePort)
                    continue;
                if (Resource->u.Port.Length != Length)
                    continue;
            }
            else
            {
                /* An aperture of 4 GB or more comes back as the large-memory
                 * type, whose length is scaled; match on the decoded value. */
                if (Resource->Type != CmResourceTypeMemory &&
                    Resource->Type != CmResourceTypeMemoryLarge)
                {
                    continue;
                }
                if (PciMemoryDescriptorLength(Resource) != Length)
                    continue;
            }

            AssignedBase = Resource->u.Memory.Start.QuadPart;
            Used[ResourceIndex] = TRUE;
            Found = TRUE;
            break;
        }

        if (!Found)
        {
            if (Base == 0)
            {
                DPRINT1("PCI PDO: no assigned resource for BAR%u on %02x:%02x.%u\n",
                        CurrentBar,
                        (UCHAR)DeviceExtension->PciDevice->BusNumber,
                        DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                        DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
                Status = STATUS_CONFLICTING_ADDRESSES;
                break;
            }
            continue;
        }

        if (AssignedBase == 0 || AssignedBase > MaximumAddress ||
            Length - 1 > MaximumAddress - AssignedBase ||
            (AssignedBase & (Length - 1)) != 0)
        {
            DPRINT1("PCI PDO: invalid BAR%u assignment 0x%I64x len 0x%I64x max 0x%I64x\n",
                    CurrentBar, AssignedBase, Length, MaximumAddress);
            Status = STATUS_CONFLICTING_ADDRESSES;
            break;
        }

        AddressMask = IsIo ? PCI_ADDRESS_IO_ADDRESS_MASK_64 : PCI_ADDRESS_MEMORY_ADDRESS_MASK_64;
        BarValue = (AssignedBase & AddressMask) | (Flags & ~AddressMask);
        LowPart = (ULONG)BarValue;
        HighPart = (ULONG)(BarValue >> 32);

        if (LowPart == OriginalBars[CurrentBar] &&
            (NextBar != CurrentBar + 2 || HighPart == OriginalBars[CurrentBar + 1]))
        {
            continue;
        }
        if (!DecodeDisabled && DisabledCommand != OriginalCommand)
        {
            if (PciPdoSetBusDataByOffset(DeviceExtension, &DisabledCommand, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(DisabledCommand)) != sizeof(DisabledCommand))
            {
                Status = STATUS_DEVICE_CONFIGURATION_ERROR;
                break;
            }
            DecodeDisabled = TRUE;
        }

        if (PciPdoSetBusDataByOffset(DeviceExtension, &LowPart, 0x10 + CurrentBar * sizeof(ULONG), sizeof(LowPart)) != sizeof(LowPart))
        {
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;
        }
        if (NextBar == CurrentBar + 2 &&
            PciPdoSetBusDataByOffset(DeviceExtension, &HighPart, 0x10 + (CurrentBar + 1) * sizeof(ULONG), sizeof(HighPart)) != sizeof(HighPart))
        {
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;
        }

        if (PciPdoGetBusDataByOffset(DeviceExtension, &ReadLow, 0x10 + CurrentBar * sizeof(ULONG), sizeof(ReadLow)) != sizeof(ReadLow) ||
            (NextBar == CurrentBar + 2 &&
             PciPdoGetBusDataByOffset(DeviceExtension, &ReadHigh, 0x10 + (CurrentBar + 1) * sizeof(ULONG), sizeof(ReadHigh)) != sizeof(ReadHigh)))
        {
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;
        }

        BarValue = ((ULONGLONG)ReadHigh << 32) | ReadLow;
        if ((BarValue & AddressMask) != AssignedBase)
        {
            DPRINT1("PCI PDO: BAR%u readback mismatch assigned 0x%I64x read 0x%I64x\n",
                    CurrentBar, AssignedBase, BarValue & AddressMask);
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;
        }

        PciConfig->u.type0.BaseAddresses[CurrentBar] = ReadLow;
        if (NextBar == CurrentBar + 2)
            PciConfig->u.type0.BaseAddresses[CurrentBar + 1] = ReadHigh;

        DPRINT("PCI PDO: assigned BAR%u=0x%I64x len=0x%I64x for %02x:%02x.%u\n",
                CurrentBar,
                AssignedBase,
                Length,
                (UCHAR)DeviceExtension->PciDevice->BusNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
    }

    if (!NT_SUCCESS(Status))
    {
        ULONG RestoreBar;

        for (RestoreBar = 0; RestoreBar < PCI_TYPE0_ADDRESSES; RestoreBar++)
        {
            if (PciPdoSetBusDataByOffset(DeviceExtension, &OriginalBars[RestoreBar], 0x10 + RestoreBar * sizeof(ULONG), sizeof(ULONG)) != sizeof(ULONG))
                DPRINT1("PCI PDO: failed to restore BAR%lu after start failure\n", RestoreBar);
        }
        RtlCopyMemory(PciConfig->u.type0.BaseAddresses, OriginalBars, sizeof(OriginalBars));
    }

    if (DecodeDisabled)
    {
        if (PciPdoSetBusDataByOffset(DeviceExtension, &OriginalCommand, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(OriginalCommand)) != sizeof(OriginalCommand) &&
            NT_SUCCESS(Status))
        {
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
        }
    }

    return Status;
}

static
BOOLEAN
PciPdoWindowBounds(
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Window,
    _In_ ULONGLONG Granularity,
    _In_ ULONGLONG Highest,
    _Out_ PULONGLONG Start,
    _Out_ PULONGLONG End)
{
    ULONGLONG Length;

    ASSERT(Granularity != 0 && (Granularity & (Granularity - 1)) == 0);

    if (Window->Type == CmResourceTypePort)
    {
        *Start = (ULONGLONG)Window->u.Port.Start.QuadPart;
        Length = Window->u.Port.Length;
    }
    else
    {
        Length = PciMemoryDescriptorLength(Window);
        *Start = (ULONGLONG)Window->u.Memory.Start.QuadPart;
    }

    if (Length == 0 || Length - 1 > Highest || *Start > Highest - (Length - 1))
        return FALSE;

    *End = *Start + (Length - 1);
    return ((*Start & (Granularity - 1)) == 0) && (((*End + 1) & (Granularity - 1)) == 0);
}

/* A bridge forwards exactly the windows it was given: a window that differs from the registers is written with decoding off */
static
NTSTATUS
PciPdoProgramBridgeWindows(
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ PCM_RESOURCE_LIST ResourceList)
{
    PCI_COMMON_CONFIG *PciConfig = &DeviceExtension->PciDevice->PciConfig;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Memory = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Prefetch = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Io = NULL;
    PCM_FULL_RESOURCE_DESCRIPTOR FullDescriptor;
    ULONGLONG MemStart = 0, MemEnd = 0, PrefStart = 0, PrefEnd = 0, IoStart = 0, IoEnd = 0;
    ULONGLONG CurrentStart, CurrentEnd;
    BOOLEAN WriteMem = FALSE, WritePref = FALSE, WriteIo = FALSE;
    USHORT OriginalCommand, DisabledCommand;
    BOOLEAN Prefetch64, Io32;
    ULONG FullIndex, PartialIndex;

    if (PCI_CONFIGURATION_TYPE(PciConfig) != PCI_BRIDGE_TYPE)
        return STATUS_SUCCESS;

    FullDescriptor = &ResourceList->List[0];
    for (FullIndex = 0; FullIndex < ResourceList->Count; FullIndex++)
    {
        for (PartialIndex = 0; PartialIndex < FullDescriptor->PartialResourceList.Count; PartialIndex++)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Partial = &FullDescriptor->PartialResourceList.PartialDescriptors[PartialIndex];

            if ((Partial->Type == CmResourceTypeMemory || Partial->Type == CmResourceTypeMemoryLarge) &&
                (Partial->Flags & CM_RESOURCE_MEMORY_WINDOW_DECODE))
            {
                if (Partial->Flags & CM_RESOURCE_MEMORY_PREFETCHABLE)
                {
                    if (Prefetch == NULL)
                        Prefetch = Partial;
                }
                else if (Memory == NULL)
                {
                    Memory = Partial;
                }
            }
            else if (Partial->Type == CmResourceTypePort && (Partial->Flags & CM_RESOURCE_PORT_WINDOW_DECODE) && Io == NULL)
            {
                Io = Partial;
            }
        }
        FullDescriptor = CmiGetNextResourceDescriptor(FullDescriptor);
    }

    Prefetch64 = (PciConfig->u.type1.PrefetchBase & PCI_PREF_RANGE_TYPE_MASK) == PCI_PREF_RANGE_TYPE_64;
    Io32 = (PciConfig->u.type1.IOBase & PCI_IO_RANGE_TYPE_MASK) == PCI_IO_RANGE_TYPE_32;

    if ((Memory != NULL && !PciPdoWindowBounds(Memory, 0x100000, 0xFFFFFFFFULL, &MemStart, &MemEnd)) ||
        (Prefetch != NULL && !PciPdoWindowBounds(Prefetch, 0x100000, Prefetch64 ? MAXULONGLONG : 0xFFFFFFFFULL, &PrefStart, &PrefEnd)) ||
        (Io != NULL && !PciPdoWindowBounds(Io, 0x1000, Io32 ? 0xFFFFFFFFULL : 0xFFFFULL, &IoStart, &IoEnd)))
    {
        DPRINT1("PCI: bridge %02lx:%02x.%u was given a window its registers cannot hold\n",
                DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    if (Memory != NULL)
    {
        CurrentStart = ((ULONG)PciConfig->u.type1.MemoryBase << 16) & 0xFFF00000;
        CurrentEnd = ((ULONG)PciConfig->u.type1.MemoryLimit << 16) | 0x000FFFFF;
        WriteMem = (CurrentStart != MemStart || CurrentEnd != MemEnd);
    }
    if (Prefetch != NULL)
    {
        CurrentStart = ((ULONGLONG)PciConfig->u.type1.PrefetchBase << 16) & 0xFFF00000ULL;
        CurrentEnd = ((ULONGLONG)PciConfig->u.type1.PrefetchLimit << 16) | 0x000FFFFFULL;
        if (Prefetch64)
        {
            CurrentStart |= (ULONGLONG)PciConfig->u.type1.PrefetchBaseUpper32 << 32;
            CurrentEnd |= (ULONGLONG)PciConfig->u.type1.PrefetchLimitUpper32 << 32;
        }
        WritePref = (CurrentStart != PrefStart || CurrentEnd != PrefEnd);
    }
    if (Io != NULL)
    {
        CurrentStart = ((ULONG)PciConfig->u.type1.IOBase & 0xF0) << 8;
        CurrentEnd = (((ULONG)PciConfig->u.type1.IOLimit & 0xF0) << 8) | 0xFFF;
        if (Io32)
        {
            CurrentStart |= (ULONG)PciConfig->u.type1.IOBaseUpper16 << 16;
            CurrentEnd |= (ULONG)PciConfig->u.type1.IOLimitUpper16 << 16;
        }
        WriteIo = (CurrentStart != IoStart || CurrentEnd != IoEnd);
    }

    if (!WriteMem && !WritePref && !WriteIo)
        return STATUS_SUCCESS;

    OriginalCommand = PciConfig->Command;
    DisabledCommand = OriginalCommand & ~(PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE);
    if (DisabledCommand != OriginalCommand &&
        PciPdoSetBusDataByOffset(DeviceExtension, &DisabledCommand, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(DisabledCommand)) != sizeof(DisabledCommand))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    if (WriteMem)
    {
        USHORT Base = (USHORT)((MemStart >> 16) & 0xFFF0);
        USHORT Limit = (USHORT)((MemEnd >> 16) & 0xFFF0);

        PciPdoSetBusDataByOffset(DeviceExtension, &Base, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.MemoryBase), sizeof(Base));
        PciPdoSetBusDataByOffset(DeviceExtension, &Limit, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.MemoryLimit), sizeof(Limit));
        PciConfig->u.type1.MemoryBase = Base;
        PciConfig->u.type1.MemoryLimit = Limit;
        DPRINT1("PCI: bridge %02lx:%02x.%u memory window [0x%I64x-0x%I64x] for bus %u\n",
                DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber, MemStart, MemEnd, PciConfig->u.type1.SecondaryBus);
    }

    if (WritePref)
    {
        USHORT Base = (USHORT)(((PrefStart >> 16) & 0xFFF0) | (PciConfig->u.type1.PrefetchBase & PCI_PREF_RANGE_TYPE_MASK));
        USHORT Limit = (USHORT)(((PrefEnd >> 16) & 0xFFF0) | (PciConfig->u.type1.PrefetchLimit & PCI_PREF_RANGE_TYPE_MASK));
        ULONG BaseUpper = (ULONG)(PrefStart >> 32);
        ULONG LimitUpper = (ULONG)(PrefEnd >> 32);
        ULONG Zero = 0;

        if (Prefetch64)
            PciPdoSetBusDataByOffset(DeviceExtension, &Zero, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrefetchLimitUpper32), sizeof(Zero));
        PciPdoSetBusDataByOffset(DeviceExtension, &Base, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrefetchBase), sizeof(Base));
        PciPdoSetBusDataByOffset(DeviceExtension, &Limit, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrefetchLimit), sizeof(Limit));
        if (Prefetch64)
        {
            PciPdoSetBusDataByOffset(DeviceExtension, &BaseUpper, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrefetchBaseUpper32), sizeof(BaseUpper));
            PciPdoSetBusDataByOffset(DeviceExtension, &LimitUpper, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.PrefetchLimitUpper32), sizeof(LimitUpper));
            PciConfig->u.type1.PrefetchBaseUpper32 = BaseUpper;
            PciConfig->u.type1.PrefetchLimitUpper32 = LimitUpper;
        }
        PciConfig->u.type1.PrefetchBase = Base;
        PciConfig->u.type1.PrefetchLimit = Limit;
        DPRINT1("PCI: bridge %02lx:%02x.%u prefetchable window [0x%I64x-0x%I64x] for bus %u\n",
                DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber, PrefStart, PrefEnd, PciConfig->u.type1.SecondaryBus);
    }

    if (WriteIo)
    {
        UCHAR Base = (UCHAR)(((IoStart >> 8) & 0xF0) | (PciConfig->u.type1.IOBase & PCI_IO_RANGE_TYPE_MASK));
        UCHAR Limit = (UCHAR)(((IoEnd >> 8) & 0xF0) | (PciConfig->u.type1.IOLimit & PCI_IO_RANGE_TYPE_MASK));
        USHORT BaseUpper = (USHORT)(IoStart >> 16);
        USHORT LimitUpper = (USHORT)(IoEnd >> 16);
        ULONG Closed = 0x0000FFFF;

        if (Io32)
            PciPdoSetBusDataByOffset(DeviceExtension, &Closed, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.IOBaseUpper16), sizeof(Closed));
        PciPdoSetBusDataByOffset(DeviceExtension, &Base, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.IOBase), sizeof(Base));
        PciPdoSetBusDataByOffset(DeviceExtension, &Limit, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.IOLimit), sizeof(Limit));
        if (Io32)
        {
            PciPdoSetBusDataByOffset(DeviceExtension, &BaseUpper, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.IOBaseUpper16), sizeof(BaseUpper));
            PciPdoSetBusDataByOffset(DeviceExtension, &LimitUpper, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.IOLimitUpper16), sizeof(LimitUpper));
            PciConfig->u.type1.IOBaseUpper16 = BaseUpper;
            PciConfig->u.type1.IOLimitUpper16 = LimitUpper;
        }
        PciConfig->u.type1.IOBase = Base;
        PciConfig->u.type1.IOLimit = Limit;
        DPRINT1("PCI: bridge %02lx:%02x.%u I/O window [0x%I64x-0x%I64x] for bus %u\n",
                DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber, IoStart, IoEnd, PciConfig->u.type1.SecondaryBus);
    }

    if (DisabledCommand != OriginalCommand &&
        PciPdoSetBusDataByOffset(DeviceExtension, &OriginalCommand, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(OriginalCommand)) != sizeof(OriginalCommand))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    return STATUS_SUCCESS;
}

static NTSTATUS
PdoStartDevice(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    PCM_RESOURCE_LIST RawResList = IrpSp->Parameters.StartDevice.AllocatedResources;
    PCM_FULL_RESOURCE_DESCRIPTOR RawFullDesc;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR RawPartialDesc;
    PCM_RESOURCE_LIST TranslatedResList;
    PCM_FULL_RESOURCE_DESCRIPTOR TranslatedFullDesc;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR TranslatedPartialDesc;
    PPCI_MSIX_MESSAGE_INFO MsixMessages = NULL;
    ULONG MsixMessageCount = 0;
    ULONG MsixMessageLimit = 0;
    BOOLEAN UsingMsix = FALSE;
    BOOLEAN UsingMsi = FALSE;
    BOOLEAN DisableIntx = FALSE;
    BOOLEAN HadMessageResource = FALSE;
    BOOLEAN MsixAllowed = FALSE;
    BOOLEAN MsiAllowed = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;
    NTSTATUS MsixStatus = STATUS_SUCCESS;
    NTSTATUS MsiStatus = STATUS_SUCCESS;
    ULONG i, ii;
    PPDO_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
    PFDO_DEVICE_EXTENSION FdoExtension = DeviceExtension->Fdo ? (PFDO_DEVICE_EXTENSION)DeviceExtension->Fdo->DeviceExtension : NULL;
    USHORT Segment = FdoExtension ? FdoExtension->BusSegment : 0;
    UCHAR Irq;
    USHORT Command;
    BOOLEAN HasMemResource = FALSE;
    BOOLEAN HasIoResource = FALSE;
    BOOLEAN HasLineInterrupt = FALSE;

    UNREFERENCED_PARAMETER(Irp);

    if (!RawResList)
        return STATUS_SUCCESS;

    TranslatedResList = IrpSp->Parameters.StartDevice.AllocatedResourcesTranslated;
    TranslatedFullDesc = TranslatedResList ? &TranslatedResList->List[0] : NULL;

    PciPdoGetBusData(DeviceExtension,
                     &DeviceExtension->PciDevice->PciConfig,
                     PCI_COMMON_HDR_LENGTH);
    if (DeviceExtension->PciDevice->PciConfig.VendorID == PCI_INVALID_VENDORID ||
        DeviceExtension->PciDevice->PciConfig.VendorID == 0)
    {
        DPRINT1("PCI PDO: Invalid VID on first read for %u:%02x:%02x.%u; retrying config read\n",
                Segment,
                (UCHAR)DeviceExtension->PciDevice->BusNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
        PciPdoGetBusData(DeviceExtension,
                         &DeviceExtension->PciDevice->PciConfig,
                         PCI_COMMON_HDR_LENGTH);
        if (DeviceExtension->PciDevice->PciConfig.VendorID == PCI_INVALID_VENDORID ||
            DeviceExtension->PciDevice->PciConfig.VendorID == 0)
        {
            DPRINT1("PCI PDO: Config read still invalid for %u:%02x:%02x.%u; failing START_DEVICE\n",
                    Segment,
                    (UCHAR)DeviceExtension->PciDevice->BusNumber,
                    DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                    DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
            return STATUS_UNSUCCESSFUL;
        }
    }

    PciPdoCacheMsiInfo(DeviceExtension);
    {
        DEVICE_POWER_STATE PreviousPowerState = PciGetPowerLevel(DeviceExtension->PciDevice);
        NTSTATUS AcpiPowerStatus;

        /* The platform D0 (power resources, _PS0) is not implied by PMCSR D0. */
        AcpiPowerStatus = PciAcpiSetPower(Segment, DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber, 0,
                                          PreviousPowerState != PowerDeviceD0 ? ACPI_PCI_SET_POWER_FLAG_FORCE : 0, NULL);
        if (!NT_SUCCESS(AcpiPowerStatus) && AcpiPowerStatus != STATUS_NOT_FOUND && AcpiPowerStatus != STATUS_NOT_SUPPORTED)
            DPRINT1("PCI PDO: ACPI D0 transition failed for %u:%02x:%02x.%u (0x%08lx)\n", Segment, (UCHAR)DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber, AcpiPowerStatus);
    }
    if (PciGetPowerLevel(DeviceExtension->PciDevice) != PowerDeviceD0)
    {
        DPRINT1("PCI PDO: waking %u:%02x:%02x.%u from D%u before BAR programming\n", Segment, (UCHAR)DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber, PciGetPowerLevel(DeviceExtension->PciDevice) - PowerDeviceD0);
        PciSetPowerLevel(DeviceExtension->PciDevice, PowerDeviceD0);
        PciPdoGetBusData(DeviceExtension, &DeviceExtension->PciDevice->PciConfig, PCI_COMMON_HDR_LENGTH);
    }
    if (DeviceExtension->Common.DevicePowerState != PowerDeviceD0)
    {
        POWER_STATE D0State;

        DeviceExtension->Common.DevicePowerState = PowerDeviceD0;
        D0State.DeviceState = PowerDeviceD0;
        PoSetPowerState(DeviceObject, DevicePowerState, D0State);
    }
    PciPdoAlignMaxPayloadSize(DeviceExtension);
    Status = PciPdoProgramType0Bars(DeviceExtension, RawResList);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = PciPdoProgramBridgeWindows(DeviceExtension, RawResList);
    if (!NT_SUCCESS(Status))
        return Status;

    PciPdoCacheMsiInfo(DeviceExtension);
    PciPdoPublishDeviceProperties(DeviceExtension);
    if (DeviceExtension->PciDevice->MsixCapability)
    {
        MsixMessageLimit = DeviceExtension->PciDevice->MsixTableSize;
        if (MsixMessageLimit == 0)
            MsixMessageLimit = 1;
    }

    PciPdoDetermineInterruptPolicy(DeviceExtension,
                                   &MsiAllowed,
                                   &MsixAllowed,
                                   NULL);

    RawFullDesc = &RawResList->List[0];
    for (i = 0; i < RawResList->Count; i++, RawFullDesc = CmiGetNextResourceDescriptor(RawFullDesc))
    {
        PCM_FULL_RESOURCE_DESCRIPTOR CurrentTranslated = TranslatedFullDesc;
        if (TranslatedFullDesc)
            TranslatedFullDesc = CmiGetNextResourceDescriptor(TranslatedFullDesc);

        for (ii = 0; ii < RawFullDesc->PartialResourceList.Count; ii++)
        {
            /* Partial resource descriptors can be of variable size (CmResourceTypeDeviceSpecific),
               but only one is allowed and it must be the last one in the list! */
            RawPartialDesc = &RawFullDesc->PartialResourceList.PartialDescriptors[ii];
            TranslatedPartialDesc = NULL;
            if (CurrentTranslated &&
                ii < CurrentTranslated->PartialResourceList.Count)
            {
                TranslatedPartialDesc = &CurrentTranslated->PartialResourceList.PartialDescriptors[ii];
            }

            if (RawPartialDesc->Type == CmResourceTypeInterrupt)
            {
                UCHAR LegacyLine;

                if (RawPartialDesc->Flags & CM_RESOURCE_INTERRUPT_MESSAGE)
                {
                    if (!(MsixAllowed || MsiAllowed))
                        continue;

                    HadMessageResource = TRUE;

                    if (MsixAllowed && DeviceExtension->PciDevice->MsixCapability)
                    {
                        if (!MsixMessages && MsixMessageLimit != 0)
                        {
                            MsixMessages = ExAllocatePoolWithTag(NonPagedPool,
                                                                 MsixMessageLimit * sizeof(PCI_MSIX_MESSAGE_INFO),
                                                                 TAG_PCI);
                            if (MsixMessages)
                                RtlZeroMemory(MsixMessages, MsixMessageLimit * sizeof(PCI_MSIX_MESSAGE_INFO));
                            else
                                DPRINT1("PCI PDO: Failed to allocate MSI-X message table for %u:%02x:%02x.%u\n",
                                        Segment,
                                        (UCHAR)DeviceExtension->PciDevice->BusNumber,
                                        DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                                        DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
                        }

                        if (MsixMessages &&
                            MsixMessageCount < MsixMessageLimit)
                        {
                            MsixMessages[MsixMessageCount].Vector =
                                TranslatedPartialDesc ?
                                TranslatedPartialDesc->u.Interrupt.Vector :
                                PCI_MSG_RAW(RawPartialDesc)->Vector;
                            MsixMessages[MsixMessageCount].Affinity =
                                TranslatedPartialDesc ?
                                TranslatedPartialDesc->u.Interrupt.Affinity :
                                0;
                            MsixMessageCount++;
                            UsingMsix = TRUE;
                        }
                    }
                    else if (MsiAllowed &&
                             !UsingMsi &&
                             DeviceExtension->PciDevice->MsiCapability)
                    {
                        MsiStatus = PciPdoEnableMsi(DeviceExtension,
                                                    RawPartialDesc,
                                                    TranslatedPartialDesc);
                        if (NT_SUCCESS(MsiStatus))
                        {
                            UsingMsi = TRUE;
                            DisableIntx = TRUE;
                        }
                        else
                        {
                            DPRINT1("PCI PDO: MSI enable failed for %u:%02x:%02x.%u (status 0x%08lx)\n",
                                    Segment,
                                    (UCHAR)DeviceExtension->PciDevice->BusNumber,
                                    DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                                    DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                                    MsiStatus);
                        }
                    }

                    continue;
                }

                if (UsingMsix || UsingMsi)
                    continue;

                HasLineInterrupt = TRUE;
                if (RawPartialDesc->u.Interrupt.Level <= 0xFF)
                {
                    LegacyLine = (UCHAR)RawPartialDesc->u.Interrupt.Level;
                }
                else
                {
                    LegacyLine = (UCHAR)RawPartialDesc->u.Interrupt.Vector;
                    DPRINT1("PCI PDO: GSI %lu exceeds legacy range for %u:%02x:%02x.%u; using system vector %u for config write.\n",
                            RawPartialDesc->u.Interrupt.Level,
                            Segment,
                            (UCHAR)DeviceExtension->PciDevice->BusNumber,
                            DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                            DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                            RawPartialDesc->u.Interrupt.Vector);
                }

                DPRINT("Assigning PCI_INTERRUPT_LINE %u (system vector %u) to PCI device 0x%x on seg %u bus 0x%x\n",
                       LegacyLine,
                       RawPartialDesc->u.Interrupt.Vector,
                       DeviceExtension->PciDevice->SlotNumber.u.AsULONG,
                       Segment,
                       DeviceExtension->PciDevice->BusNumber);

                Irq = LegacyLine;
                PciPdoSetBusDataByOffset(DeviceExtension,
                                          &Irq,
                                          0x3c /* PCI_INTERRUPT_LINE */,
                                          sizeof(UCHAR));
            }
            else if (RawPartialDesc->Type == CmResourceTypeMemory ||
                     RawPartialDesc->Type == CmResourceTypeMemoryLarge)
            {
                /* A device whose only aperture is 4 GB or more reports it in
                 * the large form; it still needs memory decode enabled. */
                HasMemResource = TRUE;
            }
            else if (RawPartialDesc->Type == CmResourceTypePort)
            {
                HasIoResource = TRUE;
            }
        }
    }

    DPRINT("PCI PDO: MSI/X state UsingMsix=%d MsixMessageCount=%lu MsixMessages=%p UsingMsi=%d\n",
            UsingMsix, MsixMessageCount, MsixMessages, UsingMsi);

    if (UsingMsix && MsixMessageCount > 0 && MsixMessages)
    {
        DPRINT1("PCI PDO: calling PciPdoEnableMsix MessageCount=%lu Vector[0]=%u Affinity[0]=0x%Ix\n",
                MsixMessageCount, MsixMessages[0].Vector, MsixMessages[0].Affinity);
        MsixStatus = PciPdoEnableMsix(DeviceExtension,
                                      MsixMessages,
                                      MsixMessageCount);
        DPRINT1("PCI PDO: PciPdoEnableMsix returned 0x%08lx\n", MsixStatus);
        if (NT_SUCCESS(MsixStatus))
        {
            DisableIntx = TRUE;
        }
        else
        {
            DPRINT1("PCI PDO: MSI-X enable failed for %u:%02x:%02x.%u (status 0x%08lx)\n",
                    Segment,
                    (UCHAR)DeviceExtension->PciDevice->BusNumber,
                    DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                    DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                    MsixStatus);
            UsingMsix = FALSE;
        }
    }

    if (MsixMessages)
        ExFreePoolWithTag(MsixMessages, TAG_PCI);

    if (HadMessageResource && !(UsingMsix || UsingMsi))
    {
        DPRINT1("PCI PDO: Device %u:%02x:%02x.%u was assigned message interrupts it cannot signal; failing START_DEVICE\n",
                Segment,
                (UCHAR)DeviceExtension->PciDevice->BusNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
        if (!NT_SUCCESS(MsixStatus))
            return MsixStatus;
        if (!NT_SUCCESS(MsiStatus))
            return MsiStatus;
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    /* A function left signalling messages from a previous start would never raise the line interrupt it now has */
    if (!UsingMsix)
        PciPdoFreeMsixConfig(DeviceExtension->PciDevice);
    if (!UsingMsix && DeviceExtension->PciDevice->MsixCapability != 0)
        PciPdoClearConfigBit(DeviceExtension, DeviceExtension->PciDevice->MsixCapability + PCI_MSIX_FLAGS, PCI_MSIX_FLAGS_ENABLE);
    if (!UsingMsi && DeviceExtension->PciDevice->MsiCapability != 0)
        PciPdoClearConfigBit(DeviceExtension, DeviceExtension->PciDevice->MsiCapability + PCI_MSI_FLAGS, PCI_MSI_FLAGS_ENABLE);
    if (HasLineInterrupt && !DisableIntx)
    {
        PciPdoClearConfigBit(DeviceExtension, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), PCI_COMMAND_INTX_DISABLE);
        DeviceExtension->PciDevice->PciConfig.Command &= ~PCI_COMMAND_INTX_DISABLE;
    }

    Command = 0;

    DBGPRINT("pci!PdoStartDevice: Enabling command flags for PCI device 0x%x on bus 0x%x: ",
            DeviceExtension->PciDevice->SlotNumber.u.AsULONG,
            DeviceExtension->PciDevice->BusNumber);
    /*
     * A message-signalled interrupt is a memory write issued by the function
     * itself, so a device routed to MSI or MSI-X cannot signal at all unless
     * it is a bus master.  EnableBusMaster is only set while answering
     * IRP_MN_QUERY_RESOURCES, which the PnP manager need not send, and the
     * cached command register only carries the bit when firmware happened to
     * leave the device enabled -- neither is true of a discrete adapter the
     * firmware did not boot from.  Starting such a device with the legacy
     * line already disconnected leaves it with no interrupt at all.
     */
    if (DeviceExtension->PciDevice->EnableBusMaster ||
        (DeviceExtension->PciDevice->PciConfig.Command & PCI_ENABLE_BUS_MASTER) ||
        PCI_CONFIGURATION_TYPE(&DeviceExtension->PciDevice->PciConfig) != PCI_DEVICE_TYPE ||
        UsingMsi || UsingMsix)
    {
        Command |= PCI_ENABLE_BUS_MASTER;
        DBGPRINT("[Bus master] ");
    }

    if (HasMemResource ||
        DeviceExtension->PciDevice->EnableMemorySpace ||
        (DeviceExtension->PciDevice->PciConfig.Command & PCI_ENABLE_MEMORY_SPACE))
    {
        Command |= PCI_ENABLE_MEMORY_SPACE;
        DBGPRINT("[Memory space enable] ");
    }

    if (HasIoResource ||
        DeviceExtension->PciDevice->EnableIoSpace ||
        (DeviceExtension->PciDevice->PciConfig.Command & PCI_ENABLE_IO_SPACE))
    {
        Command |= PCI_ENABLE_IO_SPACE;
        DBGPRINT("[I/O space enable] ");
    }

    if (DisableIntx)
    {
        Command |= PCI_COMMAND_INTX_DISABLE;
        DBGPRINT("[INTx disable] ");
    }

    if (Command != 0)
    {
        DBGPRINT("\n");

        /* Force-enable bus master and MEM/IO as requested by policy and existing state */
        Command |= DeviceExtension->PciDevice->PciConfig.Command;

        PciPdoSetBusDataByOffset(DeviceExtension,
                                  &Command,
                                  FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                                  sizeof(USHORT));
    }
    else
    {
        DBGPRINT("None\n");
    }

    return Status;
}

static NTSTATUS
PdoReadConfig(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    ULONG Size;

    DPRINT("PdoReadConfig() called\n");

    Size = InterfaceBusGetBusData(DeviceObject,
                                  IrpSp->Parameters.ReadWriteConfig.WhichSpace,
                                  IrpSp->Parameters.ReadWriteConfig.Buffer,
                                  IrpSp->Parameters.ReadWriteConfig.Offset,
                                  IrpSp->Parameters.ReadWriteConfig.Length);

    if (Size != IrpSp->Parameters.ReadWriteConfig.Length)
    {
        DPRINT1("Size %lu  Length %lu\n", Size, IrpSp->Parameters.ReadWriteConfig.Length);
        Irp->IoStatus.Information = 0;
        return STATUS_UNSUCCESSFUL;
    }

    Irp->IoStatus.Information = Size;

    return STATUS_SUCCESS;
}


static NTSTATUS
PdoWriteConfig(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    ULONG Size;

    DPRINT1("PdoWriteConfig() called\n");

    /* Get PCI configuration space */
    Size = InterfaceBusSetBusData(DeviceObject,
                                  IrpSp->Parameters.ReadWriteConfig.WhichSpace,
                                  IrpSp->Parameters.ReadWriteConfig.Buffer,
                                  IrpSp->Parameters.ReadWriteConfig.Offset,
                                  IrpSp->Parameters.ReadWriteConfig.Length);

    if (Size != IrpSp->Parameters.ReadWriteConfig.Length)
    {
        DPRINT1("Size %lu  Length %lu\n", Size, IrpSp->Parameters.ReadWriteConfig.Length);
        Irp->IoStatus.Information = 0;
        return STATUS_UNSUCCESSFUL;
    }

    Irp->IoStatus.Information = Size;

    return STATUS_SUCCESS;
}

static
VOID
PciPdoDisableDecodes(_Inout_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    USHORT Command;
    USHORT DisabledCommand;

    /* The kernel debugger keeps driving its device whatever happens to the device node */
    if (DeviceExtension->PciDevice->IsDebuggingDevice)
        return;

    if (PciPdoGetBusDataByOffset(DeviceExtension, &Command, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(Command)) != sizeof(Command))
    {
        DPRINT1("PCI PDO: failed to read command register while disabling %u:%02x:%02x.%u\n", PciPdoGetSegment(DeviceExtension), (UCHAR)DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
        return;
    }

    DisabledCommand = Command & ~(PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER);
    if (DisabledCommand != Command && PciPdoSetBusDataByOffset(DeviceExtension, &DisabledCommand, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), sizeof(DisabledCommand)) != sizeof(DisabledCommand))
    {
        DPRINT1("PCI PDO: failed to disable command decoding for %u:%02x:%02x.%u\n", PciPdoGetSegment(DeviceExtension), (UCHAR)DeviceExtension->PciDevice->BusNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber, DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
        return;
    }

    DeviceExtension->PciDevice->PciConfig.Command = DisabledCommand;
}

static NTSTATUS
PdoQueryDeviceRelations(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp,
    PIO_STACK_LOCATION IrpSp)
{
    PDEVICE_RELATIONS DeviceRelations;

    /* We only support TargetDeviceRelation for child PDOs */
    if (IrpSp->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
        return Irp->IoStatus.Status;

    /* We can do this because we only return 1 PDO for TargetDeviceRelation */
    DeviceRelations = ExAllocatePoolWithTag(PagedPool, sizeof(*DeviceRelations), TAG_PCI);
    if (!DeviceRelations)
        return STATUS_INSUFFICIENT_RESOURCES;

    DeviceRelations->Count = 1;
    DeviceRelations->Objects[0] = DeviceObject;

    /* The PnP manager will remove this when it is done with the PDO */
    ObReferenceObject(DeviceObject);

    Irp->IoStatus.Information = (ULONG_PTR)DeviceRelations;

    return STATUS_SUCCESS;
}


static
NTSTATUS
PdoEject(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PFDO_DEVICE_EXTENSION FdoExtension = DeviceExtension->Fdo->DeviceExtension;
    ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER Input;
    NTSTATUS Status;

    RtlZeroMemory(&Input, sizeof(Input));
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE;
    RtlCopyMemory(Input.MethodName, "_EJ0", sizeof(Input.MethodName));
    Input.IntegerArgument = 1;

    Status = PciAcpiEvalMethod(PciPdoGetSegment(DeviceExtension),
                               DeviceExtension->PciDevice->BusNumber,
                               DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                               DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber,
                               (PACPI_EVAL_INPUT_BUFFER)&Input,
                               sizeof(Input),
                               NULL,
                               0,
                               NULL);
    if (NT_SUCCESS(Status))
        IoInvalidateDeviceRelations(FdoExtension->PhysicalDeviceObject, BusRelations);

    return Status;
}

static
VOID
PdoPowerDownForRemove(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPCI_DEVICE Device = DeviceExtension->PciDevice;
    POWER_STATE State;
    NTSTATUS Status;

    if (!Device->Reported || Device->IsDebuggingDevice ||
        DeviceExtension->Common.DevicePowerState == PowerDeviceD3)
    {
        return;
    }
    /* TODO: power down a removed bridge once the debugger path below it is tracked */
    if (PCI_CONFIGURATION_TYPE(&Device->PciConfig) != PCI_DEVICE_TYPE)
        return;

    PciSetPowerLevel(Device, PowerDeviceD3);
    Status = PciAcpiSetPower(PciPdoGetSegment(DeviceExtension), Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber, PowerDeviceD3 - PowerDeviceD0, 0, NULL);
    if (!NT_SUCCESS(Status) && Status != STATUS_NOT_FOUND && Status != STATUS_NOT_SUPPORTED)
        DPRINT1("PCI PDO: ACPI D3 transition failed for %u:%02x:%02x.%u (0x%08lx)\n", PciPdoGetSegment(DeviceExtension), (UCHAR)Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber, Status);

    DeviceExtension->Common.DevicePowerState = PowerDeviceD3;
    State.DeviceState = PowerDeviceD3;
    PoSetPowerState(DeviceObject, DevicePowerState, State);
}

static
BOOLEAN
PdoUnlinkIfNotReported(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PFDO_DEVICE_EXTENSION FdoExtension = DeviceExtension->Fdo->DeviceExtension;
    PPCI_DEVICE Device = DeviceExtension->PciDevice;
    BOOLEAN Unlink;
    KIRQL OldIrql;

    KeEnterCriticalRegion();
    KeWaitForSingleObject(&PciGlobalLock, Executive, KernelMode, FALSE, NULL);
    Unlink = !Device->Reported && !DeviceExtension->AcpiWakeActive;
    if (Unlink)
    {
        KeAcquireSpinLock(&FdoExtension->DeviceListLock, &OldIrql);
        RemoveEntryList(&Device->ListEntry);
        KeReleaseSpinLock(&FdoExtension->DeviceListLock, OldIrql);
    }
    KeSetEvent(&PciGlobalLock, IO_NO_INCREMENT, FALSE);
    KeLeaveCriticalRegion();
    return Unlink;
}

static
VOID
PdoDelete(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPCI_DEVICE Device = DeviceExtension->PciDevice;

    RtlFreeUnicodeString(&DeviceExtension->DeviceID);
    RtlFreeUnicodeString(&DeviceExtension->InstanceID);
    RtlFreeUnicodeString(&DeviceExtension->HardwareIDs);
    RtlFreeUnicodeString(&DeviceExtension->CompatibleIDs);
    RtlFreeUnicodeString(&DeviceExtension->DeviceDescription);
    RtlFreeUnicodeString(&DeviceExtension->DeviceLocation);
    if (DeviceExtension->AcpiWakeIrp != NULL)
        IoFreeIrp(DeviceExtension->AcpiWakeIrp);
    if (DeviceExtension->AcpiWakeWorkItem != NULL)
        IoFreeWorkItem(DeviceExtension->AcpiWakeWorkItem);
    if (DeviceExtension->D3ColdWorkItem != NULL)
        IoFreeWorkItem(DeviceExtension->D3ColdWorkItem);
    if (Device->SavedMsixTable != NULL)
        ExFreePoolWithTag(Device->SavedMsixTable, TAG_PCI);
    PciPdoFreeMsixConfig(Device);
    ExFreePoolWithTag(Device, TAG_PCI);
    IoDeleteDevice(DeviceExtension->Common.DeviceObject);
}

/*** PUBLIC ******************************************************************/

VOID
PdoDeleteForParentRemoval(
    _In_ PPCI_DEVICE Device)
{
    PPDO_DEVICE_EXTENSION DeviceExtension;

    PAGED_CODE();
    ASSERT(Device != NULL);

    if (Device->Pdo == NULL)
    {
        ExFreePoolWithTag(Device, TAG_PCI);
        return;
    }

    DeviceExtension = (PPDO_DEVICE_EXTENSION)Device->Pdo->DeviceExtension;
    ASSERT(DeviceExtension->PciDevice == Device);
    ASSERT(!DeviceExtension->Started);
    PdoDelete(DeviceExtension);
}

NTSTATUS
PdoPnpControl(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
/*
 * FUNCTION: Handle Plug and Play IRPs for the child device
 * ARGUMENTS:
 *     DeviceObject = Pointer to physical device object of the child device
 *     Irp          = Pointer to IRP that should be handled
 * RETURNS:
 *     Status
 */
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    PIO_STACK_LOCATION IrpSp;
    NTSTATUS Status;
    BOOLEAN Gone;

    DPRINT("Called\n");

    DeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

    Status = Irp->IoStatus.Status;

    IrpSp = IoGetCurrentIrpStackLocation(Irp);

    Status = IoAcquireRemoveLock(&DeviceExtension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    switch (IrpSp->MinorFunction)
    {
        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            DPRINT("IRP_MN_DEVICE_USAGE_NOTIFICATION received\n");
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_EJECT:
            Status = PdoEject(DeviceExtension);
            break;

        case IRP_MN_QUERY_BUS_INFORMATION:
            Status = PdoQueryBusInformation(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_QUERY_CAPABILITIES:
            Status = PdoQueryCapabilities(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            Status = PdoQueryDeviceRelations(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_QUERY_DEVICE_TEXT:
            DPRINT("IRP_MN_QUERY_DEVICE_TEXT received\n");
            Status = PdoQueryDeviceText(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_QUERY_ID:
            DPRINT("IRP_MN_QUERY_ID received\n");
            Status = PdoQueryId(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
        {
            DPRINT("IRP_MN_QUERY_PNP_DEVICE_STATE received\n");
            if (DeviceExtension->PciDevice->IsDebuggingDevice)
            {
                Irp->IoStatus.Information |= PNP_DEVICE_NOT_DISABLEABLE;
            }
            if (PciPdoNeedsMessageInterruptRequirementsRefresh(DeviceExtension))
            {
                DPRINT1("PCI PDO: requesting resource requirements refresh for %u:%02x:%02x.%u\n",
                        PciPdoGetSegment(DeviceExtension),
                        (UCHAR)DeviceExtension->PciDevice->BusNumber,
                        DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber,
                        DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber);
                Irp->IoStatus.Information |= PNP_DEVICE_RESOURCE_REQUIREMENTS_CHANGED;
            }
            Status = STATUS_SUCCESS;
            break;
        }

        case IRP_MN_QUERY_RESOURCE_REQUIREMENTS:
            DPRINT("IRP_MN_QUERY_RESOURCE_REQUIREMENTS received\n");
            Status = PdoQueryResourceRequirements(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_QUERY_RESOURCES:
            DPRINT("IRP_MN_QUERY_RESOURCES received\n");
            Status = PdoQueryResources(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_SET_LOCK:
            DPRINT("IRP_MN_SET_LOCK received\n");
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_START_DEVICE:
            Status = PdoStartDevice(DeviceObject, Irp, IrpSp);
            DeviceExtension->Started = NT_SUCCESS(Status);
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            DeviceExtension->Started = FALSE;
            PciPdoDisableDecodes(DeviceExtension);
            PciPdoFreeMsixConfig(DeviceExtension->PciDevice);
            PciPdoReleaseMessageRoutes(DeviceExtension);
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            DeviceExtension->Started = FALSE;
            PdoCompleteWaitWake(DeviceExtension, STATUS_NO_SUCH_DEVICE);
            PciPdoDisableDecodes(DeviceExtension);
            PciPdoFreeMsixConfig(DeviceExtension->PciDevice);
            PciPdoReleaseMessageRoutes(DeviceExtension);
            IoReleaseRemoveLockAndWait(&DeviceExtension->RemoveLock, Irp);
            PdoPowerDownForRemove(DeviceObject, DeviceExtension);
            Gone = PdoUnlinkIfNotReported(DeviceExtension);
            if (!Gone)
                IoInitializeRemoveLock(&DeviceExtension->RemoveLock, TAG_PCI, 0, 0);
            Status = STATUS_SUCCESS;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            if (Gone)
                PdoDelete(DeviceExtension);
            return Status;

        case IRP_MN_QUERY_INTERFACE:
            DPRINT("IRP_MN_QUERY_INTERFACE received\n");
            Status = PdoQueryInterface(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_READ_CONFIG:
            DPRINT("IRP_MN_READ_CONFIG received\n");
            Status = PdoReadConfig(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_WRITE_CONFIG:
            DPRINT("IRP_MN_WRITE_CONFIG received\n");
            Status = PdoWriteConfig(DeviceObject, Irp, IrpSp);
            break;

        case IRP_MN_FILTER_RESOURCE_REQUIREMENTS:
            DPRINT("IRP_MN_FILTER_RESOURCE_REQUIREMENTS received\n");
            /* Nothing to do */
            Status = Irp->IoStatus.Status;
            break;

        default:
            DPRINT1("Unknown IOCTL 0x%lx\n", IrpSp->MinorFunction);
            Status = Irp->IoStatus.Status;
            break;
    }

    IoReleaseRemoveLock(&DeviceExtension->RemoveLock, Irp);

    if (Status != STATUS_PENDING)
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    DPRINT("Leaving. Status 0x%X\n", Status);

    return Status;
}

/**
 * @brief Set the PCI PM capability D-state for a device.
 *
 * Programs the PowerState field (bits 1:0) of the PCI Power Management
 * Capability Status/Control Register (PMCSR) to transition the device
 * to the requested D-state.
 */
VOID
PciSetPowerLevel(
    _In_ PPCI_DEVICE Device,
    _In_ DEVICE_POWER_STATE DeviceState)
{
    USHORT Pmcsr;
    UCHAR DStateBits;

    if (Device->PmCapability == 0)
    {
        DPRINT("PciSetPowerLevel: No PM capability, skipping\n");
        return;
    }

    /* Read current PMCSR (2 bytes at PM capability offset + 4) */
    PciReadDeviceConfig(Device, &Pmcsr, Device->PmCapability + 4, sizeof(USHORT));

    /* Map DEVICE_POWER_STATE to hardware D-state bits */
    switch (DeviceState)
    {
        case PowerDeviceD0: DStateBits = 0; break;
        case PowerDeviceD1: DStateBits = 1; break;
        case PowerDeviceD2: DStateBits = 2; break;
        case PowerDeviceD3: DStateBits = 3; break;
        default:
            DPRINT("PciSetPowerLevel: Invalid D-state %d\n", DeviceState);
            return;
    }

    /* Clear D-state bits (1:0) and set new value */
    Pmcsr = (Pmcsr & ~(USHORT)0x3) | DStateBits;

    PciWriteDeviceConfig(Device, &Pmcsr, Device->PmCapability + 4, sizeof(USHORT));

    DPRINT("PciSetPowerLevel: Bus %lu Dev %lu Func %lu -> D%d (PMCSR=0x%04x)\n",
           Device->BusNumber,
           Device->SlotNumber.u.bits.DeviceNumber,
           Device->SlotNumber.u.bits.FunctionNumber,
           DStateBits, Pmcsr);

    /* D3->D0 recovery delay per PCI PM spec (10ms minimum) */
    if (DeviceState == PowerDeviceD0)
    {
        if (KeGetCurrentIrql() < DISPATCH_LEVEL)
        {
            LARGE_INTEGER Delay;
            Delay.QuadPart = -10 * 1000 * 10; /* 10ms in 100ns units, negative = relative */
            KeDelayExecutionThread(KernelMode, FALSE, &Delay);
        }
        else
        {
            ULONG Stall;

            for (Stall = 0; Stall < 10; Stall++)
                KeStallExecutionProcessor(1000);
        }
    }
}

/**
 * @brief Read the current D-state from the PCI PM capability.
 */
DEVICE_POWER_STATE
PciGetPowerLevel(
    _In_ PPCI_DEVICE Device)
{
    USHORT Pmcsr;
    UCHAR DStateBits;

    if (Device->PmCapability == 0)
        return PowerDeviceD0;

    PciReadDeviceConfig(Device, &Pmcsr, Device->PmCapability + 4, sizeof(USHORT));

    DStateBits = (UCHAR)(Pmcsr & 0x3);

    switch (DStateBits)
    {
        case 0: return PowerDeviceD0;
        case 1: return PowerDeviceD1;
        case 2: return PowerDeviceD2;
        case 3: return PowerDeviceD3;
        default: return PowerDeviceD0;
    }
}

/**
 * @brief Save PCI config space header into the cached PciConfig structure.
 *
 * Reads the full PCI common header from hardware into Device->PciConfig
 * so it can be restored after a D-state transition back to D0.
 */
VOID
PciSaveDeviceConfig(
    _In_ PPCI_DEVICE Device)
{
    PciReadDeviceConfig(Device,
                        &Device->PciConfig,
                        0,
                        PCI_COMMON_HDR_LENGTH);

    DPRINT("PciSaveDeviceConfig: Bus %lu Dev %lu Func %lu saved "
           "BARs[0]=0x%08lx Command=0x%04x IntLine=%u CacheLine=%u Latency=%u\n",
           Device->BusNumber,
           Device->SlotNumber.u.bits.DeviceNumber,
           Device->SlotNumber.u.bits.FunctionNumber,
           Device->PciConfig.u.type0.BaseAddresses[0],
           Device->PciConfig.Command,
           Device->PciConfig.u.type0.InterruptLine,
           Device->PciConfig.CacheLineSize,
           Device->PciConfig.LatencyTimer);
}

/**
 * @brief Restore PCI config space from cached values after D0 transition.
 *
 * Writes back the saved BARs, command register, interrupt line, and
 * cache line size + latency timer from the cached PciConfig structure.
 */
VOID
PciRestoreDeviceConfig(
    _In_ PPCI_DEVICE Device)
{
    /* Restore BARs */
    PciWriteDeviceConfig(Device,
                         &Device->PciConfig.u.type0.BaseAddresses[0],
                         FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[0]),
                         sizeof(Device->PciConfig.u.type0.BaseAddresses));

    /* Restore command register */
    PciWriteDeviceConfig(Device,
                         &Device->PciConfig.Command,
                         FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                         sizeof(USHORT));

    /* Restore interrupt line */
    PciWriteDeviceConfig(Device,
                         &Device->PciConfig.u.type0.InterruptLine,
                         FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.InterruptLine),
                         sizeof(UCHAR));

    /* Restore cache line size and latency timer (2 contiguous bytes) */
    PciWriteDeviceConfig(Device,
                         &Device->PciConfig.CacheLineSize,
                         FIELD_OFFSET(PCI_COMMON_CONFIG, CacheLineSize),
                         2 * sizeof(UCHAR));

    DPRINT("PciRestoreDeviceConfig: Bus %lu Dev %lu Func %lu restored "
           "BARs[0]=0x%08lx Command=0x%04x IntLine=%u CacheLine=%u Latency=%u\n",
           Device->BusNumber,
           Device->SlotNumber.u.bits.DeviceNumber,
           Device->SlotNumber.u.bits.FunctionNumber,
           Device->PciConfig.u.type0.BaseAddresses[0],
           Device->PciConfig.Command,
           Device->PciConfig.u.type0.InterruptLine,
           Device->PciConfig.CacheLineSize,
           Device->PciConfig.LatencyTimer);
}


static
VOID
PciSaveMsiState(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPCI_DEVICE Device = DeviceExtension->PciDevice;
    PHYSICAL_ADDRESS TableAddress;
    PPCI_MSIX_TABLE_ENTRY Table;
    ULONG Length;

    if (Device->MsiCapability)
    {
        PciReadDeviceConfig(Device, &Device->SavedMsiControl, Device->MsiCapability + PCI_MSI_FLAGS, sizeof(USHORT));
        PciReadDeviceConfig(Device, &Device->SavedMsiAddressLow, Device->MsiCapability + PCI_MSI_ADDRESS_LO, sizeof(ULONG));
        if (Device->SavedMsiControl & PCI_MSI_FLAGS_64BIT)
        {
            PciReadDeviceConfig(Device, &Device->SavedMsiAddressHigh, Device->MsiCapability + PCI_MSI_ADDRESS_HI, sizeof(ULONG));
            PciReadDeviceConfig(Device, &Device->SavedMsiData, Device->MsiCapability + PCI_MSI_DATA_64, sizeof(USHORT));
        }
        else
        {
            PciReadDeviceConfig(Device, &Device->SavedMsiData, Device->MsiCapability + PCI_MSI_DATA_32, sizeof(USHORT));
        }
    }

    Device->SavedMsixEntries = 0;
    if (Device->MsixCapability == 0 || Device->MsixTableSize == 0)
        return;

    PciReadDeviceConfig(Device, &Device->SavedMsixControl, Device->MsixCapability + PCI_MSIX_FLAGS, sizeof(USHORT));
    if (!(Device->SavedMsixControl & PCI_MSIX_FLAGS_ENABLE) ||
        !PciPdoGetMsixTableAddress(DeviceExtension, &TableAddress))
    {
        return;
    }

    Length = Device->MsixTableSize * sizeof(PCI_MSIX_TABLE_ENTRY);
    if (Device->SavedMsixTable == NULL)
    {
        Device->SavedMsixTable = ExAllocatePoolWithTag(NonPagedPool, Length, TAG_PCI);
        if (Device->SavedMsixTable == NULL)
            return;
    }

    Table = MmMapIoSpace(TableAddress, Length, MmNonCached);
    if (Table == NULL)
        return;

    READ_REGISTER_BUFFER_ULONG((PULONG)Table, Device->SavedMsixTable, Length / sizeof(ULONG));
    MmUnmapIoSpace(Table, Length);
    Device->SavedMsixEntries = Device->MsixTableSize;
}

static
VOID
PciRestoreMsiState(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPCI_DEVICE Device = DeviceExtension->PciDevice;
    PHYSICAL_ADDRESS TableAddress;
    PPCI_MSIX_TABLE_ENTRY Table;
    USHORT Control;
    ULONG Length;

    if (Device->MsiCapability && (Device->SavedMsiControl & PCI_MSI_FLAGS_ENABLE))
    {
        Control = Device->SavedMsiControl & ~PCI_MSI_FLAGS_ENABLE;
        PciWriteDeviceConfig(Device, &Control, Device->MsiCapability + PCI_MSI_FLAGS, sizeof(USHORT));
        PciWriteDeviceConfig(Device, &Device->SavedMsiAddressLow, Device->MsiCapability + PCI_MSI_ADDRESS_LO, sizeof(ULONG));
        if (Device->SavedMsiControl & PCI_MSI_FLAGS_64BIT)
        {
            PciWriteDeviceConfig(Device, &Device->SavedMsiAddressHigh, Device->MsiCapability + PCI_MSI_ADDRESS_HI, sizeof(ULONG));
            PciWriteDeviceConfig(Device, &Device->SavedMsiData, Device->MsiCapability + PCI_MSI_DATA_64, sizeof(USHORT));
        }
        else
        {
            PciWriteDeviceConfig(Device, &Device->SavedMsiData, Device->MsiCapability + PCI_MSI_DATA_32, sizeof(USHORT));
        }
        PciWriteDeviceConfig(Device, &Device->SavedMsiControl, Device->MsiCapability + PCI_MSI_FLAGS, sizeof(USHORT));
    }

    if (Device->SavedMsixEntries == 0 || Device->SavedMsixTable == NULL)
        return;

    Control = Device->SavedMsixControl | PCI_MSIX_FLAGS_MASKALL;
    PciWriteDeviceConfig(Device, &Control, Device->MsixCapability + PCI_MSIX_FLAGS, sizeof(USHORT));

    if (PciPdoGetMsixTableAddress(DeviceExtension, &TableAddress))
    {
        Length = Device->SavedMsixEntries * sizeof(PCI_MSIX_TABLE_ENTRY);
        Table = MmMapIoSpace(TableAddress, Length, MmNonCached);
        if (Table != NULL)
        {
            WRITE_REGISTER_BUFFER_ULONG((PULONG)Table, Device->SavedMsixTable, Length / sizeof(ULONG));
            MmUnmapIoSpace(Table, Length);
        }
    }

    PciWriteDeviceConfig(Device, &Device->SavedMsixControl, Device->MsixCapability + PCI_MSIX_FLAGS, sizeof(USHORT));
}

static
VOID
PdoSetPmeEnable(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ BOOLEAN Enable)
{
    USHORT Control;
    ULONG Offset;

    if (!DeviceExtension->PciDevice || DeviceExtension->PciDevice->PmCapability == 0)
        return;

    Offset = DeviceExtension->PciDevice->PmCapability + PCI_PM_CTRL;
    if (PciPdoGetBusDataByOffset(DeviceExtension, &Control, Offset, sizeof(Control)) != sizeof(Control))
        return;

    Control &= ~PCI_PM_CTRL_PME_ENABLE;
    Control |= PCI_PM_CTRL_PME_STATUS;
    if (Enable)
        Control |= PCI_PM_CTRL_PME_ENABLE;
    PciPdoSetBusDataByOffset(DeviceExtension, &Control, Offset, sizeof(Control));
}

static IO_COMPLETION_ROUTINE PdoAcpiWakeComplete;
static IO_WORKITEM_ROUTINE PdoAcpiWakeWorker;
static DRIVER_CANCEL PdoWaitWakeCancel;

static
VOID
NTAPI
PdoAcpiWakeWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
    SYSTEM_POWER_STATE SystemState;
    BOOLEAN Send;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Context);

    KeAcquireSpinLock(&DeviceExtension->WaitWakeSpinLock, &OldIrql);
    Send = (DeviceExtension->WaitWakeIrp != NULL);
    if (Send)
        SystemState = IoGetCurrentIrpStackLocation(DeviceExtension->WaitWakeIrp)->Parameters.WaitWake.PowerState;
    else
        DeviceExtension->AcpiWakeActive = FALSE;
    KeReleaseSpinLock(&DeviceExtension->WaitWakeSpinLock, OldIrql);

    if (!Send)
        return;

    RtlZeroMemory(&DeviceExtension->AcpiWakeInput, sizeof(DeviceExtension->AcpiWakeInput));
    DeviceExtension->AcpiWakeInput.Signature = ACPI_PCI_WAKE_INPUT_BUFFER_SIGNATURE;
    DeviceExtension->AcpiWakeInput.Segment = PciPdoGetSegment(DeviceExtension);
    DeviceExtension->AcpiWakeInput.Bus = DeviceExtension->PciDevice->BusNumber;
    DeviceExtension->AcpiWakeInput.Device = DeviceExtension->PciDevice->SlotNumber.u.bits.DeviceNumber;
    DeviceExtension->AcpiWakeInput.Function = DeviceExtension->PciDevice->SlotNumber.u.bits.FunctionNumber;
    DeviceExtension->AcpiWakeInput.SystemState = SystemState;

    PciAcpiSendWaitWake(DeviceExtension->AcpiWakeIrp,
                        &DeviceExtension->AcpiWakeInput,
                        PdoAcpiWakeComplete,
                        DeviceExtension);
}

static
NTSTATUS
NTAPI
PdoAcpiWakeComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP AcpiIrp,
    _In_opt_ PVOID Context)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = Context;
    NTSTATUS Status = AcpiIrp->IoStatus.Status;
    BOOLEAN Restart = FALSE;
    KIRQL OldIrql;
    PIRP Irp;

    UNREFERENCED_PARAMETER(DeviceObject);

    KeAcquireSpinLock(&DeviceExtension->WaitWakeSpinLock, &OldIrql);
    Irp = DeviceExtension->WaitWakeIrp;
    if (Status == STATUS_CANCELLED && Irp != NULL)
    {
        Restart = TRUE;
        Irp = NULL;
    }
    else
    {
        DeviceExtension->AcpiWakeActive = FALSE;
        if (Irp != NULL && IoSetCancelRoutine(Irp, NULL) != NULL)
            DeviceExtension->WaitWakeIrp = NULL;
        else
            Irp = NULL;
    }
    KeReleaseSpinLock(&DeviceExtension->WaitWakeSpinLock, OldIrql);

    if (Restart)
    {
        IoQueueWorkItem(DeviceExtension->AcpiWakeWorkItem, PdoAcpiWakeWorker, DelayedWorkQueue, NULL);
        return STATUS_MORE_PROCESSING_REQUIRED;
    }

    if (Irp != NULL)
    {
        PdoSetPmeEnable(DeviceExtension, FALSE);
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
NTAPI
PdoWaitWakeCancel(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
    BOOLEAN Active;
    KIRQL OldIrql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&DeviceExtension->WaitWakeSpinLock, &OldIrql);
    if (DeviceExtension->WaitWakeIrp == Irp)
        DeviceExtension->WaitWakeIrp = NULL;
    Active = DeviceExtension->AcpiWakeActive;
    KeReleaseSpinLock(&DeviceExtension->WaitWakeSpinLock, OldIrql);

    if (Active)
        IoCancelIrp(DeviceExtension->AcpiWakeIrp);

    PdoSetPmeEnable(DeviceExtension, FALSE);
    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
VOID
PdoCompleteWaitWake(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ NTSTATUS Status)
{
    BOOLEAN Active = FALSE;
    KIRQL OldIrql;
    PIRP Irp;

    KeAcquireSpinLock(&DeviceExtension->WaitWakeSpinLock, &OldIrql);
    Irp = DeviceExtension->WaitWakeIrp;
    if (Irp != NULL && IoSetCancelRoutine(Irp, NULL) != NULL)
    {
        DeviceExtension->WaitWakeIrp = NULL;
        Active = DeviceExtension->AcpiWakeActive;
    }
    else
    {
        Irp = NULL;
    }
    KeReleaseSpinLock(&DeviceExtension->WaitWakeSpinLock, OldIrql);

    if (Irp == NULL)
        return;

    if (Active)
        IoCancelIrp(DeviceExtension->AcpiWakeIrp);

    PdoSetPmeEnable(DeviceExtension, FALSE);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
VOID
PdoApplyWakeForSystemState(
    _In_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ SYSTEM_POWER_STATE SystemState)
{
    SYSTEM_POWER_STATE ArmedState = PowerSystemUnspecified;
    BOOLEAN Pending;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    KeAcquireSpinLock(&DeviceExtension->WaitWakeSpinLock, &OldIrql);
    Pending = DeviceExtension->WaitWakeIrp != NULL;
    if (Pending)
        ArmedState = DeviceExtension->WaitWakeSystemState;
    KeReleaseSpinLock(&DeviceExtension->WaitWakeSpinLock, OldIrql);

    if (!Pending)
        return;

    ASSERT(ArmedState < PowerSystemMaximum);
    PdoSetPmeEnable(DeviceExtension, SystemState <= ArmedState);
}

static
NTSTATUS
PdoWaitWake(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
    SYSTEM_POWER_STATE SystemState = IoGetCurrentIrpStackLocation(Irp)->Parameters.WaitWake.PowerState;
    BOOLEAN StartAcpi = FALSE;
    NTSTATUS Status;
    KIRQL OldIrql;

    PoStartNextPowerIrp(Irp);

    if (!DeviceExtension->PciDevice ||
        (DeviceExtension->PciDevice->PmCapability == 0 && DeviceExtension->AcpiWakeIrp == NULL) ||
        DeviceExtension->SystemWake == PowerSystemUnspecified)
    {
        Status = STATUS_NOT_SUPPORTED;
        goto Complete;
    }

    if (SystemState > DeviceExtension->SystemWake)
    {
        Status = STATUS_INVALID_DEVICE_STATE;
        goto Complete;
    }

    KeAcquireSpinLock(&DeviceExtension->WaitWakeSpinLock, &OldIrql);
    if (DeviceExtension->WaitWakeIrp != NULL)
    {
        KeReleaseSpinLock(&DeviceExtension->WaitWakeSpinLock, OldIrql);
        Status = STATUS_DEVICE_BUSY;
        goto Complete;
    }

    IoMarkIrpPending(Irp);
    DeviceExtension->WaitWakeIrp = Irp;
    DeviceExtension->WaitWakeSystemState = SystemState;
    IoSetCancelRoutine(Irp, PdoWaitWakeCancel);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL)
    {
        DeviceExtension->WaitWakeIrp = NULL;
        KeReleaseSpinLock(&DeviceExtension->WaitWakeSpinLock, OldIrql);
        Irp->IoStatus.Status = STATUS_CANCELLED;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_PENDING;
    }

    if (DeviceExtension->AcpiWakeIrp != NULL && !DeviceExtension->AcpiWakeActive)
    {
        DeviceExtension->AcpiWakeActive = TRUE;
        StartAcpi = TRUE;
    }
    KeReleaseSpinLock(&DeviceExtension->WaitWakeSpinLock, OldIrql);

    PdoSetPmeEnable(DeviceExtension, TRUE);
    if (StartAcpi)
        IoQueueWorkItem(DeviceExtension->AcpiWakeWorkItem, PdoAcpiWakeWorker, DelayedWorkQueue, NULL);

    return STATUS_PENDING;

Complete:
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
VOID
PdoPlatformPowerDown(
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension,
    _In_ POWER_ACTION ShutdownType)
{
    PPCI_DEVICE Device = DeviceExtension->PciDevice;
    ULONG Reached;
    NTSTATUS Status;

    PAGED_CODE();

    DeviceExtension->D3ColdLastTransition = LastDStateTransitionD3hot;
    /* TODO: run the platform D3hot transition (_PS3, _PR0 release) when D3cold is not enabled */
    if (!DeviceExtension->D3ColdEnabled || ShutdownType != PowerActionNone || Device->IsDebuggingDevice)
        return;

    if (DeviceExtension->D3ColdWorkItem == NULL)
        DeviceExtension->D3ColdWorkItem = IoAllocateWorkItem(DeviceExtension->Common.DeviceObject);
    if (DeviceExtension->D3ColdWorkItem == NULL)
        return;

    Status = PciAcpiSetPower(PciPdoGetSegment(DeviceExtension), Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber,
                             PowerDeviceD3 - PowerDeviceD0, ACPI_PCI_SET_POWER_FLAG_D3COLD, &Reached);
    if (!NT_SUCCESS(Status))
    {
        if (Status != STATUS_NOT_FOUND && Status != STATUS_NOT_SUPPORTED)
            DPRINT1("PCI PDO: ACPI D3 transition failed for %u:%02x:%02x.%u (0x%08lx)\n", PciPdoGetSegment(DeviceExtension), (UCHAR)Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber, Status);
        return;
    }

    DeviceExtension->PlatformPoweredDown = TRUE;
    if (Reached == ACPI_PCI_POWER_STATE_D3COLD)
        DeviceExtension->D3ColdLastTransition = LastDStateTransitionD3cold;
}

static
VOID
PdoPlatformPowerUp(
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPCI_DEVICE Device = DeviceExtension->PciDevice;
    LARGE_INTEGER Delay;
    USHORT VendorId;
    NTSTATUS Status;
    ULONG Waited;

    PAGED_CODE();

    DeviceExtension->PlatformPoweredDown = FALSE;
    Status = PciAcpiSetPower(PciPdoGetSegment(DeviceExtension), Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber,
                             0, 0, NULL);
    if (!NT_SUCCESS(Status))
        DPRINT1("PCI PDO: ACPI D0 transition failed for %u:%02x:%02x.%u (0x%08lx)\n", PciPdoGetSegment(DeviceExtension), (UCHAR)Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber, Status);
    if (DeviceExtension->D3ColdLastTransition != LastDStateTransitionD3cold)
        return;

    /* TODO: shorten the reset recovery with the _DSM delay function and readiness notifications */
    Delay.QuadPart = -10 * 1000 * 100;
    KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    for (Waited = 100; Waited < 1000; Waited += 100)
    {
        if (PciReadDeviceConfig(Device, &VendorId, 0, sizeof(VendorId)) == sizeof(VendorId) &&
            VendorId != PCI_INVALID_VENDORID && VendorId != 0x0001)
        {
            break;
        }
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
}

static
VOID
PdoEnterD0(
    _Inout_ PPDO_DEVICE_EXTENSION DeviceExtension)
{
    PPCI_DEVICE Device = DeviceExtension->PciDevice;

    if (!Device)
        return;

    if (DeviceExtension->PlatformPoweredDown)
        PdoPlatformPowerUp(DeviceExtension);

    /* Transitioning to D0: program PM cap then restore config */
    PciSetPowerLevel(Device, PowerDeviceD0);
    PciRestoreDeviceConfig(Device);

    /* Enable I/O and memory decoding, using IPI synchronization
     * for debug devices to prevent races with KD on other CPUs */
    if (Device->IsDebuggingDevice)
    {
        KdDisableDebugger();
        PciExecuteIpiConfig(PciDecodeEnable,
                            Device,
                            (PVOID)(ULONG_PTR)TRUE);
        KdEnableDebugger();
    }
    else
    {
        PciDecodeEnable(Device, (PVOID)(ULONG_PTR)TRUE);
    }

    PciRestoreMsiState(DeviceExtension);
}

static
VOID
NTAPI
PdoPlatformPowerUpWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PPDO_DEVICE_EXTENSION DeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    PIRP Irp = (PIRP)Context;

    PdoEnterD0(DeviceExtension);
    DeviceExtension->Common.DevicePowerState = PowerDeviceD0;
    PoSetPowerState(DeviceObject, DevicePowerState, IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

NTSTATUS
PdoPowerControl(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
/*
 * FUNCTION: Handle power management IRPs for the child device
 * ARGUMENTS:
 *     DeviceObject = Pointer to physical device object of the child device
 *     Irp          = Pointer to IRP that should be handled
 * RETURNS:
 *     Status
 */
{
    PPDO_DEVICE_EXTENSION DeviceExtension;
    PIO_STACK_LOCATION IrpSp;
    NTSTATUS Status = STATUS_SUCCESS;

    DPRINT("Called\n");

    DeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    IrpSp = IoGetCurrentIrpStackLocation(Irp);

    switch (IrpSp->MinorFunction)
    {
        case IRP_MN_SET_POWER:
            if (IrpSp->Parameters.Power.Type == DevicePowerState)
            {
                DEVICE_POWER_STATE NewState = IrpSp->Parameters.Power.State.DeviceState;
                DEVICE_POWER_STATE OldState = DeviceExtension->Common.DevicePowerState;

                DPRINT("PDO IRP_MN_SET_POWER: D%d -> D%d\n",
                       OldState - PowerDeviceD0, NewState - PowerDeviceD0);

                if (NewState == OldState)
                {
                    /* No transition needed */
                    Status = STATUS_SUCCESS;
                }
                else if (NewState == PowerDeviceD0)
                {
                    if (DeviceExtension->PlatformPoweredDown && KeGetCurrentIrql() > PASSIVE_LEVEL)
                    {
                        IoMarkIrpPending(Irp);
                        IoQueueWorkItem(DeviceExtension->D3ColdWorkItem, PdoPlatformPowerUpWorker, DelayedWorkQueue, Irp);
                        return STATUS_PENDING;
                    }
                    PdoEnterD0(DeviceExtension);
                    Status = STATUS_SUCCESS;
                }
                else
                {
                    /* Transitioning to Dx (D1/D2/D3): save config then set PM level */
                    if (DeviceExtension->PciDevice)
                    {
                        PciSaveDeviceConfig(DeviceExtension->PciDevice);
                        PciSaveMsiState(DeviceExtension);
                        PciSetPowerLevel(DeviceExtension->PciDevice, NewState);
                        if (NewState == PowerDeviceD3)
                            PdoPlatformPowerDown(DeviceExtension, IrpSp->Parameters.Power.ShutdownType);
                    }
                    Status = STATUS_SUCCESS;
                }

                /* Update power state */
                DeviceExtension->Common.DevicePowerState = NewState;
                PoSetPowerState(DeviceObject, DevicePowerState, IrpSp->Parameters.Power.State);
            }
            else if (IrpSp->Parameters.Power.Type == SystemPowerState)
            {
                PPCI_DEVICE Device = DeviceExtension->PciDevice;

                DPRINT("PDO IRP_MN_SET_POWER: System state S%d\n",
                       IrpSp->Parameters.Power.State.SystemState - PowerSystemWorking);

                PdoApplyWakeForSystemState(DeviceExtension, IrpSp->Parameters.Power.State.SystemState);

                if (Device && !Device->IsDebuggingDevice)
                {
                    if (IrpSp->Parameters.Power.State.SystemState == PowerSystemWorking)
                    {
                        if (Device->SleepStateSaved)
                        {
                            Device->SleepStateSaved = FALSE;
                            PciRestoreDeviceConfig(Device);
                            PciDecodeEnable(Device, (PVOID)(ULONG_PTR)TRUE);
                            PciRestoreMsiState(DeviceExtension);
                        }
                    }
                    else if (IrpSp->Parameters.Power.State.SystemState != PowerSystemShutdown &&
                             DeviceExtension->Common.DevicePowerState == PowerDeviceD0)
                    {
                        PciSaveDeviceConfig(Device);
                        PciSaveMsiState(DeviceExtension);
                        Device->SleepStateSaved = TRUE;
                    }
                }
                Status = STATUS_SUCCESS;
            }
            break;

        case IRP_MN_QUERY_POWER:
            /* PDO always succeeds power queries */
            DPRINT("PDO IRP_MN_QUERY_POWER\n");
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_WAIT_WAKE:
            return PdoWaitWake(DeviceObject, Irp);

        case IRP_MN_POWER_SEQUENCE:
            DPRINT("PDO IRP_MN_POWER_SEQUENCE\n");
            Status = STATUS_NOT_SUPPORTED;
            break;

        default:
            DPRINT("PDO Unknown power IRP minor 0x%x\n", IrpSp->MinorFunction);
            Status = STATUS_NOT_SUPPORTED;
            break;
    }

    /* PDO is the bottom of the stack - complete the IRP */
    Irp->IoStatus.Status = Status;
    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    DPRINT("Leaving. Status 0x%X\n", Status);
    return Status;
}

/* EOF */
