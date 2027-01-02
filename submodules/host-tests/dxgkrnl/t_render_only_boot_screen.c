/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starting Basic Render leaves the boot screen on the display, and a Basic Display fallback that starts late
 *              leaves the desktop to an adapter that never announced itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/adapter_map_core.c"
#include <hostrt.h>

const GUID GUID_BUS_TYPE_INTERNAL = {1};
const GUID GUID_BUS_TYPE_ACPI = {2};
const GUID GUID_BUS_TYPE_PCI = {3};
static BOOLEAN FirmwareScreen = TRUE, ScreenOnPciDevice;
static DEVICE_OBJECT PciDevices[3];
static LONG OwnershipDepth;
static PDXGKRNL_ADAPTER Starting;
static BOOLEAN FailRegistration;
static ULONG StartWaits;

BOOLEAN NTAPI InbvIsBootDriverInstalled(VOID)
{
    return TRUE;
}

BOOLEAN NTAPI InbvHasValidGopFrameBuffer(VOID)
{
    return FirmwareScreen;
}

BOOLEAN NTAPI InbvGetGopFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer)
{
    RtlZeroMemory(FrameBuffer, sizeof(*FrameBuffer));
    FrameBuffer->FrameBufferBase.QuadPart = 0x13C620000ULL;
    FrameBuffer->PixelFormat = 1;
    FrameBuffer->PixelsPerScanLine = 1370;
    FrameBuffer->VerticalResolution = 860;
    return FirmwareScreen;
}

/* The screen of a PCI device is on 0:00:02.0, the device of the second adapter */
BOOLEAN NTAPI InbvGetGopPciLocation(PULONG Segment, PULONG Bus, PULONG Address)
{
    *Segment = *Bus = 0;
    *Address = ScreenOnPciDevice ? 2 << 16 : 0;
    return ScreenOnPciDevice;
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT DeviceObject, DEVICE_REGISTRY_PROPERTY DeviceProperty,
                                   ULONG BufferLength, PVOID PropertyBuffer, PULONG ResultLength)
{
    *ResultLength = 0;
    if (DeviceObject < PciDevices || DeviceObject >= PciDevices + RTL_NUMBER_OF(PciDevices))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (DeviceProperty == DevicePropertyBusTypeGuid)
    {
        HOST_CHECK(BufferLength == sizeof(GUID));
        *(GUID *)PropertyBuffer = GUID_BUS_TYPE_PCI;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(BufferLength == sizeof(ULONG));
    if (DeviceProperty == DevicePropertyBusNumber)
        *(PULONG)PropertyBuffer = DeviceObject == &PciDevices[0] ? 1 : 0;
    else
        *(PULONG)PropertyBuffer = DeviceObject == &PciDevices[0] ? 0 : 2 << 16;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context,
                                      PVOID Environment)
{
    return STATUS_SUCCESS;
}

/* A restartable failed start drops ownership before publishing completion. */
static VOID FinishStart(VOID)
{
    if (FailRegistration)
        DxgkpClearPostDisplayOwner(Starting);
    KeSetEvent(&Starting->AdapterStartCompletedEvent, IO_NO_INCREMENT, FALSE);
    Starting = NULL;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    if (Starting && Object == &Starting->AdapterStartCompletedEvent)
    {
        HOST_CHECK(!OwnershipDepth && !Timeout && !Alertable && WaitMode == KernelMode);
        HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && HostObjectReferences == 2);
        StartWaits++;
        FinishStart();
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Object == &g_PostDisplayOwnershipMutex && Timeout == NULL);
    OwnershipDepth++;
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &g_PostDisplayOwnershipMutex && OwnershipDepth > 0);
    OwnershipDepth--;
    return 0;
}

static VOID TestLateFallback(VOID)
{
    static DXGKRNL_MINIPORT_CONTEXT FullContext, FallbackContext;
    static DXGKRNL_ADAPTER First, Second, Fallback;
    PDXGKRNL_ADAPTER Adapters[] = { &First, &Second, &Fallback };
    ULONG i;

    FirmwareScreen = FALSE;
    KeInitializeSpinLock(&g_PostDisplayOwnerLock);
    for (i = 0; i < RTL_NUMBER_OF(Adapters); i++)
    {
        KeInitializeEvent(&Adapters[i]->AdapterStartCompletedEvent, NotificationEvent, TRUE);
        Adapters[i]->MiniportContext = &FullContext;
        Adapters[i]->PhysicalDeviceObject = &PciDevices[i];
        Adapters[i]->FunctionalDeviceObject = &PciDevices[i];
    }
    FallbackContext.IsBasicDisplayFallback = TRUE;
    FallbackContext.IsDisplayOnlyDriver = TRUE;
    Fallback.MiniportContext = &FallbackContext;
    Fallback.IsBasicDisplayFallback = TRUE;

    HOST_CHECK_MSG(!DxgkpFallbackYieldsDisplay(&Fallback), "the fallback gave the display away with no other adapter");

    HOST_CHECK_MSG(DxgkpShouldRegisterDisplayBridge(&First), "the first adapter did not get the desktop");
    HOST_CHECK_MSG(DxgkpFallbackYieldsDisplay(&Fallback), "a late fallback takes the desktop from the adapter that has it");
    HOST_CHECK_MSG(DxgkpIsPostDisplayOwner(&First), "the adapter with the desktop is not the owner of the boot display");
    HOST_CHECK_MSG(DxgkpShouldRegisterDisplayBridge(&First), "the owner lost the desktop when it asked again");
    HOST_CHECK_MSG(!DxgkpShouldRegisterDisplayBridge(&Second), "a second adapter took the desktop from the first");
    HOST_CHECK_MSG(DxgkpIsPostDisplayOwner(&First), "a second adapter became the owner of the boot display");

    DxgkpClearPostDisplayOwner(&First);
    HOST_CHECK_MSG(!DxgkpFallbackYieldsDisplay(&Fallback), "the fallback stays retired for an adapter that stopped");

    /* The fallback arrives after the GPU claimed the bridge but before
     * DxgkDisplayRegister returned. It only gets one start request. */
    for (i = 0; i < 2; ++i)
    {
        BOOLEAN Yields;

        Starting = &First;
        FailRegistration = i == 0;
        StartWaits = 0;
        KeResetEvent(&First.AdapterStartCompletedEvent);
        HOST_CHECK(DxgkpShouldRegisterDisplayBridge(&First));
        Yields = DxgkpFallbackYieldsDisplay(&Fallback);
        if (Starting)
            FinishStart();
        HOST_CHECK_MSG(Yields == !FailRegistration, "the fallback retired before display registration failed");
        HOST_CHECK(StartWaits == 1 && !OwnershipDepth);
        HOST_CHECK(DxgkpIsPostDisplayOwner(&First) == !FailRegistration);
        DxgkpClearPostDisplayOwner(&First);
        HOST_CHECK(HostObjectReferences == 0);
    }

    FirmwareScreen = ScreenOnPciDevice = TRUE;
    HOST_CHECK_MSG(DxgkpShouldRegisterDisplayBridge(&First), "an adapter beside the firmware's screen did not get a desktop");
    HOST_CHECK_MSG(!DxgkpIsPostDisplayOwner(&First), "an adapter owns a firmware screen that another device shows");
    HOST_CHECK_MSG(!DxgkpFallbackYieldsDisplay(&Fallback), "the fallback gave up the firmware's screen to an adapter that does not show it");
    HOST_CHECK_MSG(DxgkpShouldRegisterDisplayBridge(&Second), "the device of the firmware's screen did not get the desktop");
    HOST_CHECK_MSG(DxgkpIsPostDisplayOwner(&Second), "the device of the firmware's screen is not its owner");
    HOST_CHECK_MSG(DxgkpFallbackYieldsDisplay(&Fallback), "a late fallback takes the firmware's screen from its own adapter");

    DxgkpClearPostDisplayOwner(&Second);
    HOST_CHECK(HostObjectReferences == 0);
    HOST_CHECK(OwnershipDepth == 0);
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

    TestLateFallback();
    return HOST_CHECK_DONE();
}
