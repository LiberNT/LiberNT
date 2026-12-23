/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The stop screen reaches a display adapter's own output when the firmware left no screen to draw on
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/adapter_map_core.c"
#include <hostrt.h>

#define DISPLAY_WIDTH 1920
#define DISPLAY_HEIGHT 1080

static BOOLEAN BootDriverInstalled;
static ULONG MemoryDisplayStarts;
static NTSTATUS StartStatus = STATUS_UNSUCCESSFUL;
static PVID_DISPLAY_WRITE_ROUTINE WriteRoutine;
static ULONG EnabledTarget = MAXULONG;
static ULONG Writes, WrittenX, WrittenY, WrittenWidth, WrittenPixel;

BOOLEAN NTAPI InbvIsBootDriverInstalled(VOID)
{
    return BootDriverInstalled;
}

BOOLEAN NTAPI InbvHasValidGopFrameBuffer(VOID)
{
    return FALSE;
}

BOOLEAN NTAPI InbvGetGopFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer)
{
    return FALSE;
}

BOOLEAN NTAPI InbvGetGopPciLocation(PULONG Segment, PULONG Bus, PULONG Address)
{
    return FALSE;
}

NTSTATUS NTAPI InbvSetVirtualFrameBuffer(PINBV_VIRTUAL_FRAME_BUFFER Surface)
{
    HOST_CHECK(!BootDriverInstalled && Surface != NULL && Surface->Buffer != NULL && Surface->Size == VID_MEMORY_DISPLAY_SIZE);
    if (!NT_SUCCESS(StartStatus))
        return StartStatus;
    MemoryDisplayStarts++;
    BootDriverInstalled = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI InbvSetDisplayWriteRoutine(PVID_DISPLAY_WRITE_ROUTINE Routine, ULONG ShownWidth, ULONG ShownHeight)
{
    if (!BootDriverInstalled)
        return STATUS_DEVICE_NOT_READY;
    WriteRoutine = Routine;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY SystemDisplayEnable(PVOID Context, D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
                                              PDXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS Flags, UINT *Width, UINT *Height,
                                              D3DDDIFORMAT *ColorFormat)
{
    EnabledTarget = TargetId;
    *Width = DISPLAY_WIDTH;
    *Height = DISPLAY_HEIGHT;
    *ColorFormat = D3DDDIFMT_X8R8G8B8;
    return STATUS_SUCCESS;
}

static VOID APIENTRY SystemDisplayWrite(PVOID Context, PVOID Source, UINT SourceWidth, UINT SourceHeight,
                                        UINT SourceStride, UINT PositionX, UINT PositionY)
{
    if (Writes++ == 0)
    {
        WrittenX = PositionX;
        WrittenY = PositionY;
        WrittenWidth = SourceWidth;
        WrittenPixel = *(const ULONG *)Source & 0x00FFFFFF;
    }
}

int main(void)
{
    static DEVICE_OBJECT Device;
    static DXGKRNL_MINIPORT_CONTEXT Context;
    static DXGKRNL_ADAPTER Adapter;
    static const ULONG Pixels[2] = { 0x00336699, 0x00336699 };

    KeInitializeSpinLock(&g_PostDisplayOwnerLock);
    Context.InitData.s.DxgkDdiSystemDisplayEnable = SystemDisplayEnable;
    Context.InitData.s.DxgkDdiSystemDisplayWrite = SystemDisplayWrite;
    Adapter.MiniportContext = &Context;
    Adapter.MiniportDeviceContext = &Adapter;
    Adapter.FunctionalDeviceObject = &Device;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.CommittedTargetIds[0] = 4357;
    Adapter.CommittedTargetCount = 1;

    DxgkpSetPostDisplayOwner(&Adapter);
    HOST_CHECK_MSG(g_StopScreenInMemory == 0, "a memory display that did not start counts as the stop screen surface");
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "a memory display that did not start keeps its surface");

    StartStatus = STATUS_SUCCESS;
    g_PostDisplayOwnerAdapter = NULL;
    DxgkpSetPostDisplayOwner(&Adapter);
    HOST_CHECK_MSG(MemoryDisplayStarts == 1, "taking the display without a firmware screen left the stop screen nothing to draw on");

    DxgkpBugCheckCallback(NULL, 0);
    HOST_CHECK_MSG(EnabledTarget == 4357, "the stop screen was put on target %u", EnabledTarget);
    HOST_CHECK_MSG(WriteRoutine == DxgkpStopScreenWrite, "the stop screen does not go through the display adapter");
    if (WriteRoutine == NULL)
        return HOST_CHECK_DONE();

    WriteRoutine((PVOID)Pixels, sizeof(Pixels), 0, 0, RTL_NUMBER_OF(Pixels), 1);
    HOST_CHECK_MSG(Writes == 1, "one stop screen row made %u writes", Writes);
    HOST_CHECK_MSG(WrittenX == (DISPLAY_WIDTH - VID_MEMORY_DISPLAY_WIDTH) / 2 && WrittenY == (DISPLAY_HEIGHT - VID_MEMORY_DISPLAY_HEIGHT) / 2,
                   "the stop screen starts at %u,%u", WrittenX, WrittenY);
    HOST_CHECK_MSG(WrittenWidth == RTL_NUMBER_OF(Pixels), "a row of %u pixels was written", WrittenWidth);
    HOST_CHECK_MSG(WrittenPixel == 0x00336699, "the stop screen color became %06x", WrittenPixel);

    DxgkpSetPostDisplayOwner(&Adapter);
    HOST_CHECK_MSG(MemoryDisplayStarts == 1, "the stop screen surface was made again");
    return HOST_CHECK_DONE();
}
