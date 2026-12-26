/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starting Basic Render leaves the boot screen on the display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/adapter_map_core.c"
#include <hostrt.h>

BOOLEAN NTAPI InbvHasValidGopFrameBuffer(VOID)
{
    return TRUE;
}

BOOLEAN NTAPI InbvGetGopFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer)
{
    RtlZeroMemory(FrameBuffer, sizeof(*FrameBuffer));
    FrameBuffer->FrameBufferBase.QuadPart = 0x13C620000ULL;
    FrameBuffer->PixelFormat = 1;
    FrameBuffer->PixelsPerScanLine = 1370;
    FrameBuffer->VerticalResolution = 860;
    return TRUE;
}

BOOLEAN NTAPI InbvGetGopPciLocation(PULONG Segment, PULONG Bus, PULONG Address)
{
    *Segment = *Bus = *Address = 0;
    return FALSE;
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT DeviceObject, DEVICE_REGISTRY_PROPERTY DeviceProperty,
                                   ULONG BufferLength, PVOID PropertyBuffer, PULONG ResultLength)
{
    *ResultLength = 0;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context,
                                      PVOID Environment)
{
    return STATUS_SUCCESS;
}

int main(void)
{
    static DEVICE_OBJECT RootDevice;
    static DXGKRNL_MINIPORT_CONTEXT RenderContext, DisplayContext, FallbackContext;
    static DXGKRNL_ADAPTER Render, RootDisplay, Fallback;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Resource = {0};
    BOOLEAN RenderIsPost;

    RenderContext.IsBasicRenderAdapter = TRUE;
    FallbackContext.IsBasicDisplayFallback = TRUE;
    FallbackContext.IsDisplayOnlyDriver = TRUE;
    Render.MiniportContext = &RenderContext;
    Render.PhysicalDeviceObject = &RootDevice;
    RootDisplay.MiniportContext = &DisplayContext;
    RootDisplay.PhysicalDeviceObject = &RootDevice;
    Fallback.MiniportContext = &FallbackContext;
    Fallback.IsBasicDisplayFallback = TRUE;
    Fallback.PhysicalDeviceObject = &RootDevice;

    Resource.Type = CmResourceTypeInterrupt;
    Resource.u.Interrupt.Vector = 28;
    Resource.u.Interrupt.Level = 5;
    HOST_CHECK_MSG(!DxgkpIsMiniportInterrupt(&FallbackContext, &Resource),
                   "PCI Basic Display claimed the firmware display interrupt");
    HOST_CHECK_MSG(DxgkpIsMiniportInterrupt(&DisplayContext, &Resource),
                   "a hardware miniport lost its line interrupt");
    Resource.Flags = CM_RESOURCE_INTERRUPT_MESSAGE;
    HOST_CHECK_MSG(!DxgkpIsMiniportInterrupt(&RenderContext, &Resource),
                   "Basic Render claimed a PCI message interrupt");
    HOST_CHECK_MSG(DxgkpIsMiniportInterrupt(&DisplayContext, &Resource),
                   "a hardware miniport lost its message interrupt");
    Resource.Type = CmResourceTypeMemory;
    HOST_CHECK_MSG(!DxgkpIsMiniportInterrupt(&DisplayContext, &Resource),
                   "a memory BAR was treated as an interrupt");

    RenderIsPost = DxgkpIsPostDisplayDevice(&Render);
    HOST_CHECK_MSG(!RenderIsPost, "the render-only Basic Render adapter was taken for the firmware display device");
    HOST_CHECK_MSG(DxgkPostDisplayCoreBootScreenAction(Render.IsBasicDisplayFallback, RenderIsPost, FALSE) == DxgkBootScreenKeep,
                   "starting Basic Render took the boot screen off the display");
    HOST_CHECK_MSG(DxgkPostDisplayCoreBootScreenAction(Render.IsBasicDisplayFallback, RenderIsPost, TRUE) == DxgkBootScreenKeep,
                   "starting Basic Render with a screen log took the boot screen off the display");
    HOST_CHECK_MSG(DxgkpIsPostDisplayDevice(&RootDisplay),
                   "a root-enumerated display adapter no longer inherits the boot framebuffer");
    HOST_CHECK_MSG(DxgkPostDisplayCoreBootScreenAction(FALSE, DxgkpIsPostDisplayDevice(&RootDisplay), FALSE) ==
                   DxgkBootScreenRelease, "a root-enumerated display adapter did not take the display from the boot screen");
    HOST_CHECK_MSG(DxgkpIsPostDisplayDevice(&Fallback), "the Basic Display fallback is not the firmware display device");
    HOST_CHECK_MSG(DxgkPostDisplayCoreBootScreenAction(TRUE, DxgkpIsPostDisplayDevice(&Fallback), FALSE) == DxgkBootScreenKeep,
                   "the Basic Display fallback took the boot screen off the display");
    return HOST_CHECK_DONE();
}
