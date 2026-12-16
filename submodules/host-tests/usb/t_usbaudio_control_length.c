/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Truncated USB Audio control descriptors are not read outside the configuration
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include "drivers/usb/usbaudio/filter.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <unistd.h>

PUSB_COMMON_DESCRIPTOR
NTAPI
USBD_ParseDescriptors(
    _In_ PVOID DescriptorBuffer,
    _In_ ULONG TotalLength,
    _In_ PVOID StartPosition,
    _In_ LONG DescriptorType)
{
    PUSB_COMMON_DESCRIPTOR CommonDescriptor = StartPosition;

    while ((ULONG_PTR)CommonDescriptor + sizeof(*CommonDescriptor) <= (ULONG_PTR)DescriptorBuffer + TotalLength)
    {
        if (CommonDescriptor->bDescriptorType == DescriptorType)
            return CommonDescriptor;
        if (!CommonDescriptor->bLength)
            return NULL;
        CommonDescriptor = (PUSB_COMMON_DESCRIPTOR)((ULONG_PTR)CommonDescriptor + CommonDescriptor->bLength);
    }
    return NULL;
}

PUSB_INTERFACE_DESCRIPTOR
NTAPI
USBD_ParseConfigurationDescriptorEx(
    _In_ PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor,
    _In_ PVOID StartPosition,
    _In_ LONG InterfaceNumber,
    _In_ LONG AlternateSetting,
    _In_ LONG InterfaceClass,
    _In_ LONG InterfaceSubClass,
    _In_ LONG InterfaceProtocol)
{
    PUSB_INTERFACE_DESCRIPTOR InterfaceDescriptor = StartPosition;

    while ((InterfaceDescriptor = (PUSB_INTERFACE_DESCRIPTOR)USBD_ParseDescriptors(ConfigurationDescriptor,
                                                                                  ConfigurationDescriptor->wTotalLength,
                                                                                  InterfaceDescriptor,
                                                                                  USB_INTERFACE_DESCRIPTOR_TYPE)) != NULL)
    {
        if ((InterfaceNumber == -1 || InterfaceNumber == InterfaceDescriptor->bInterfaceNumber) &&
            (AlternateSetting == -1 || AlternateSetting == InterfaceDescriptor->bAlternateSetting) &&
            (InterfaceClass == -1 || InterfaceClass == InterfaceDescriptor->bInterfaceClass) &&
            (InterfaceSubClass == -1 || InterfaceSubClass == InterfaceDescriptor->bInterfaceSubClass) &&
            (InterfaceProtocol == -1 || InterfaceProtocol == InterfaceDescriptor->bInterfaceProtocol))
        {
            return InterfaceDescriptor;
        }
        if (!InterfaceDescriptor->bLength)
            return NULL;
        InterfaceDescriptor = (PUSB_INTERFACE_DESCRIPTOR)((ULONG_PTR)InterfaceDescriptor + InterfaceDescriptor->bLength);
    }
    return NULL;
}

static ULONG
BuildConfiguration(
    _Out_writes_bytes_(128) PUCHAR Configuration,
    _In_reads_bytes_(EntityLength) const UCHAR *Entities,
    _In_ ULONG EntityLength)
{
    ULONG TotalLength = 26 + EntityLength;
    ULONG ControlLength = 8 + EntityLength;

    RtlZeroMemory(Configuration, 128);
    Configuration[0] = 9;
    Configuration[1] = USB_CONFIGURATION_DESCRIPTOR_TYPE;
    Configuration[2] = (UCHAR)TotalLength;
    Configuration[3] = (UCHAR)(TotalLength >> 8);
    Configuration[4] = 1;
    Configuration[9] = 9;
    Configuration[10] = USB_INTERFACE_DESCRIPTOR_TYPE;
    Configuration[14] = USB_DEVICE_CLASS_AUDIO;
    Configuration[15] = 1;
    Configuration[18] = 8;
    Configuration[19] = USB_AUDIO_CONTROL_TERMINAL_DESCRIPTOR_TYPE;
    Configuration[20] = 1;
    Configuration[21] = USB_AUDIO_VERSION_1 & 0xFF;
    Configuration[22] = USB_AUDIO_VERSION_1 >> 8;
    Configuration[23] = (UCHAR)ControlLength;
    Configuration[24] = (UCHAR)(ControlLength >> 8);
    Configuration[25] = 1;
    memcpy(Configuration + 26, Entities, EntityLength);
    return TotalLength;
}

static NTSTATUS
CountTerminalUnitsGuarded(
    _In_ PUSB_CONFIGURATION_DESCRIPTOR Configuration,
    _Out_ PULONG NonStreamingCount,
    _Out_ PULONG TotalCount)
{
    NTSTATUS Status;

    _SEH2_TRY
    {
        CountTerminalUnits(Configuration, NonStreamingCount, TotalCount);
        Status = STATUS_SUCCESS;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static NTSTATUS
CountTopologyComponentsGuarded(
    _Inout_ PDEVICE_EXTENSION DeviceExtension,
    _Out_ PULONG DescriptorCount,
    _Out_ PULONG NodeCount)
{
    NTSTATUS Status;

    _SEH2_TRY
    {
        *NodeCount = CountTopologyComponents(DeviceExtension, DescriptorCount);
        Status = STATUS_SUCCESS;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static NTSTATUS
CountTopologyConnectionsGuarded(
    _Inout_ PDEVICE_EXTENSION DeviceExtension,
    _Inout_ PNODE_CONTEXT NodeContext,
    _In_ ULONG NodeContextCount,
    _Out_ PULONG ConnectionsCount)
{
    NTSTATUS Status;

    _SEH2_TRY
    {
        Status = UsbAudioCountTopologyConnections(DeviceExtension,
                                                  NodeContext,
                                                  NodeContextCount,
                                                  0,
                                                  ConnectionsCount);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static PUSB_CONFIGURATION_DESCRIPTOR
InstallConfiguration(
    _In_ PUCHAR GuardStart,
    _In_ ULONG ControlLength,
    _In_reads_bytes_(EntityLength) const UCHAR *Entities,
    _In_ ULONG EntityLength)
{
    UCHAR Storage[128];
    ULONG TotalLength = BuildConfiguration(Storage, Entities, EntityLength);
    PUCHAR Start = GuardStart + ControlLength - TotalLength;

    memcpy(Start, Storage, TotalLength);
    return (PUSB_CONFIGURATION_DESCRIPTOR)Start;
}

static PUSB_CONFIGURATION_DESCRIPTOR
InstallTruncatedControlHeader(
    _In_ PUCHAR GuardStart,
    _In_ ULONG GuardSize)
{
    UCHAR Storage[32];
    ULONG TotalLength = 20;
    PUCHAR Start;

    RtlZeroMemory(Storage, sizeof(Storage));
    Storage[0] = 9;
    Storage[1] = USB_CONFIGURATION_DESCRIPTOR_TYPE;
    Storage[2] = (UCHAR)TotalLength;
    Storage[4] = 1;
    Storage[9] = 9;
    Storage[10] = USB_INTERFACE_DESCRIPTOR_TYPE;
    Storage[14] = USB_DEVICE_CLASS_AUDIO;
    Storage[15] = 1;
    Storage[18] = 8;
    Storage[19] = USB_AUDIO_CONTROL_TERMINAL_DESCRIPTOR_TYPE;
    Start = GuardStart + GuardSize - TotalLength;
    memcpy(Start, Storage, TotalLength);
    return (PUSB_CONFIGURATION_DESCRIPTOR)Start;
}

int main(void)
{
    static const UCHAR ValidEntities[] =
    {
        12, USB_AUDIO_CONTROL_TERMINAL_DESCRIPTOR_TYPE, USB_AUDIO_INPUT_TERMINAL, 1,
        0x01, 0x01, 0, 2, 0, 0, 0, 0,
        9, USB_AUDIO_CONTROL_TERMINAL_DESCRIPTOR_TYPE, USB_AUDIO_OUTPUT_TERMINAL, 2,
        0x01, 0x03, 0, 1, 0
    };
    static const UCHAR ShortInputTerminal[] =
    {
        4, USB_AUDIO_CONTROL_TERMINAL_DESCRIPTOR_TYPE, USB_AUDIO_INPUT_TERMINAL, 1
    };
    static const UCHAR OverlongInputTerminal[] =
    {
        255, USB_AUDIO_CONTROL_TERMINAL_DESCRIPTOR_TYPE, USB_AUDIO_INPUT_TERMINAL
    };
    static const UCHAR ShortMixerUnit[] =
    {
        4, USB_AUDIO_CONTROL_TERMINAL_DESCRIPTOR_TYPE, USB_AUDIO_MIXER_UNIT, 1
    };
    static const UCHAR TruncatedMixerPins[] =
    {
        5, USB_AUDIO_CONTROL_TERMINAL_DESCRIPTOR_TYPE, USB_AUDIO_MIXER_UNIT, 1, 1
    };
    ULONG PageSize = (ULONG)getpagesize();
    PUCHAR Pages;
    PUSB_CONFIGURATION_DESCRIPTOR Configuration;
    DEVICE_EXTENSION DeviceExtension;
    NODE_CONTEXT NodeContext[1];
    ULONG NonStreamingCount, TotalCount, DescriptorCount, NodeCount, ConnectionsCount;
    NTSTATUS Status;

    Pages = mmap(NULL, 2 * PageSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK_MSG(Pages != MAP_FAILED, "the guarded pages were not mapped");
    HOST_CHECK_MSG(mprotect(Pages + PageSize, PageSize, PROT_NONE) == 0, "the guard page was not protected");

    Configuration = InstallConfiguration(Pages, PageSize, ValidEntities, sizeof(ValidEntities));
    NonStreamingCount = TotalCount = 0;
    Status = CountTerminalUnitsGuarded(Configuration, &NonStreamingCount, &TotalCount);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && NonStreamingCount == 1 && TotalCount == 2,
                   "valid terminals returned status 0x%08X and counts %lu/%lu",
                   (unsigned)Status,
                   (unsigned long)NonStreamingCount,
                   (unsigned long)TotalCount);

    Configuration = InstallTruncatedControlHeader(Pages, PageSize);
    NonStreamingCount = TotalCount = 0;
    Status = CountTerminalUnitsGuarded(Configuration, &NonStreamingCount, &TotalCount);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && NonStreamingCount == 0 && TotalCount == 0,
                   "a truncated control header returned status 0x%08X and counts %lu/%lu",
                   (unsigned)Status,
                   (unsigned long)NonStreamingCount,
                   (unsigned long)TotalCount);

    Configuration = InstallConfiguration(Pages, PageSize, ShortInputTerminal, sizeof(ShortInputTerminal));
    NonStreamingCount = TotalCount = 0;
    Status = CountTerminalUnitsGuarded(Configuration, &NonStreamingCount, &TotalCount);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && NonStreamingCount == 0 && TotalCount == 0,
                   "a four-byte input terminal returned status 0x%08X and counts %lu/%lu",
                   (unsigned)Status,
                   (unsigned long)NonStreamingCount,
                   (unsigned long)TotalCount);

    Configuration = InstallConfiguration(Pages, PageSize, OverlongInputTerminal, sizeof(OverlongInputTerminal));
    NonStreamingCount = TotalCount = 0;
    Status = CountTerminalUnitsGuarded(Configuration, &NonStreamingCount, &TotalCount);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && NonStreamingCount == 0 && TotalCount == 0,
                   "an overdeclared input terminal returned status 0x%08X and counts %lu/%lu",
                   (unsigned)Status,
                   (unsigned long)NonStreamingCount,
                   (unsigned long)TotalCount);

    Configuration = InstallConfiguration(Pages, PageSize, ShortMixerUnit, sizeof(ShortMixerUnit));
    RtlZeroMemory(&DeviceExtension, sizeof(DeviceExtension));
    DeviceExtension.ConfigurationDescriptor = Configuration;
    DeviceExtension.AudioVersion = USB_AUDIO_VERSION_1;
    DescriptorCount = NodeCount = 0;
    Status = CountTopologyComponentsGuarded(&DeviceExtension, &DescriptorCount, &NodeCount);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && DescriptorCount == 0 && NodeCount == 0,
                   "a four-byte mixer unit returned status 0x%08X and counts %lu/%lu",
                   (unsigned)Status,
                   (unsigned long)DescriptorCount,
                   (unsigned long)NodeCount);

    Configuration = InstallConfiguration(Pages, PageSize, TruncatedMixerPins, sizeof(TruncatedMixerPins));
    DeviceExtension.ConfigurationDescriptor = Configuration;
    RtlZeroMemory(NodeContext, sizeof(NodeContext));
    ConnectionsCount = 0;
    Status = CountTopologyConnectionsGuarded(&DeviceExtension, NodeContext, 1, &ConnectionsCount);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && ConnectionsCount == 0,
                   "a mixer unit truncated inside its source array returned status 0x%08X and %lu connections",
                   (unsigned)Status,
                   (unsigned long)ConnectionsCount);

    munmap(Pages, 2 * PageSize);
    return HOST_CHECK_DONE();
}
