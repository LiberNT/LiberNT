/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The boot video driver describes a memory surface as its display, and the firmware screen otherwise
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define _FRAMEBUF_BOOTVID_
#define MODULE_HEADER "framebuf/framebuf.h"
#include "drivers/base/bootvid/framebuf/memdisp.c"
#include <hostrt.h>

LOADER_PARAMETER_FRAMEBUFFER VidpFrameBufferInfo;
static ULONG FirmwareQueries, FirmwareTranslations, Starts;
static BOOLEAN StartResult;
static UCHAR Surface[VID_MEMORY_DISPLAY_SIZE];

NTSTATUS
FindBootDisplay(PPHYSICAL_ADDRESS Address, PULONG Size, PCM_FRAMEBUF_DEVICE_DATA Video, PCM_MONITOR_DEVICE_DATA Monitor,
                PINTERFACE_TYPE Interface, PULONG BusNumber)
{
    FirmwareQueries++;
    return STATUS_DEVICE_DOES_NOT_EXIST;
}

BOOLEAN NTAPI
BootTranslateBusAddress(INTERFACE_TYPE Interface, ULONG BusNumber, PHYSICAL_ADDRESS BusAddress, PULONG AddressSpace,
                        PPHYSICAL_ADDRESS TranslatedAddress)
{
    FirmwareTranslations++;
    return FALSE;
}

BOOLEAN NTAPI
VidInitialize(BOOLEAN SetMode)
{
    CM_FRAMEBUF_DEVICE_DATA Video;
    CM_MONITOR_DEVICE_DATA Monitor;
    PHYSICAL_ADDRESS Address, Translated;
    INTERFACE_TYPE Interface;
    ULONG Size, BusNumber, AddressSpace = 0;

    Starts++;
    RtlFillMemory(&Video, sizeof(Video), 0xCC);
    RtlFillMemory(&Monitor, sizeof(Monitor), 0xCC);
    HOST_CHECK(!SetMode);
    HOST_CHECK(VidpFindDisplay(&Address, &Size, &Video, &Monitor, &Interface, &BusNumber) == STATUS_SUCCESS);
    HOST_CHECK(Size == sizeof(Surface) && Video.FrameBufferOffset == 0 && Video.BitsPerPixel == 32);
    HOST_CHECK(Video.ScreenHeight * Video.PixelsPerScanLine * sizeof(ULONG) == Size);
    HOST_CHECK(Video.ScreenWidth == Video.LogicalWidth && Video.ScreenHeight == Video.LogicalHeight);
    HOST_CHECK(Video.PixelMasks.RedMask == 0 && Monitor.VerticalScreenSize == 0);
    HOST_CHECK(VidpTranslateDisplayAddress(Interface, BusNumber, Address, &AddressSpace, &Translated));
    HOST_CHECK_MSG(AddressSpace != 0, "a memory surface is mapped as device memory");
    HOST_CHECK((PVOID)(ULONG_PTR)Translated.QuadPart == Surface);
    VidpFrameBufferInfo.FrameBufferBase = Translated;
    return StartResult;
}

int
main(void)
{
    CM_FRAMEBUF_DEVICE_DATA Video;
    CM_MONITOR_DEVICE_DATA Monitor;
    PHYSICAL_ADDRESS Address, Translated;
    INTERFACE_TYPE Interface;
    ULONG Size, BusNumber, AddressSpace = 0, Pass;

    Address.QuadPart = 0;
    HOST_CHECK(VidpStartMemoryDisplay(NULL) == STATUS_INVALID_PARAMETER && Starts == 0);
    for (Pass = 1; Pass <= 2; Pass++)
    {
        HOST_CHECK(VidpFindDisplay(&Address, &Size, &Video, &Monitor, &Interface, &BusNumber) == STATUS_DEVICE_DOES_NOT_EXIST);
        HOST_CHECK(!VidpTranslateDisplayAddress(Internal, 0, Address, &AddressSpace, &Translated));
        HOST_CHECK_MSG(FirmwareQueries == Pass && FirmwareTranslations == Pass, "the firmware screen is not asked for on pass %u", Pass);
        if (Pass == 1)
            HOST_CHECK(VidpStartMemoryDisplay(Surface) == STATUS_UNSUCCESSFUL);
    }

    StartResult = TRUE;
    HOST_CHECK(VidpStartMemoryDisplay(Surface) == STATUS_SUCCESS && Starts == 2);
    HOST_CHECK_MSG(VidpFrameBufferInfo.FrameBufferBase.QuadPart == 0, "the memory surface passes for a firmware screen");
    HOST_CHECK(FirmwareQueries == 2 && FirmwareTranslations == 2);
    return HOST_CHECK_DONE();
}
