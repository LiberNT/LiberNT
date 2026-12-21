/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The stop screen finds the output that has a monitor, fits displays of any size and stays off adapters that cannot draw it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/adapter_map_core.c"
#include <hostrt.h>

#define SURFACE_WIDTH 1024
#define SURFACE_HEIGHT 768
#define MAX_CALLS 8

static BOOLEAN BootDriverInstalled;
static ULONG MemoryDisplayStarts;
static PVID_DISPLAY_WRITE_ROUTINE WriteRoutine;
static ULONG EnabledTargets[MAX_CALLS];
static ULONG EnableCalls;
static ULONG ConnectedTarget;
static UINT DisplayWidth, DisplayHeight;
static ULONG Writes, WrittenX, WrittenY, WrittenWidth, WrittenPixel;
static ULONG WrittenRight, WrittenBottom;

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
    MemoryDisplayStarts++;
    BootDriverInstalled = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI InbvSetDisplayWriteRoutine(PVID_DISPLAY_WRITE_ROUTINE Routine)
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
    if (EnableCalls < MAX_CALLS)
        EnabledTargets[EnableCalls] = TargetId;
    EnableCalls++;
    if (TargetId != ConnectedTarget)
        return STATUS_NOT_SUPPORTED;
    *Width = DisplayWidth;
    *Height = DisplayHeight;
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
    WrittenRight = max(WrittenRight, PositionX + SourceWidth);
    WrittenBottom = max(WrittenBottom, PositionY + SourceHeight);
}

static DEVICE_OBJECT Device, SecondDevice;
static DXGKRNL_MINIPORT_CONTEXT Context, NoWriteContext;
static DXGKRNL_ADAPTER Adapter, SecondAdapter;

static VOID Reset(BOOLEAN FirmwareScreen, ULONG Connected, UINT Width, UINT Height)
{
    g_PostDisplayOwnerAdapter = NULL;
    g_StopScreenInMemory = 0;
    g_DxgkStopScreenWrite = NULL;
    BootDriverInstalled = FirmwareScreen;
    MemoryDisplayStarts = 0;
    WriteRoutine = NULL;
    RtlZeroMemory(EnabledTargets, sizeof(EnabledTargets));
    EnableCalls = 0;
    ConnectedTarget = Connected;
    DisplayWidth = Width;
    DisplayHeight = Height;
    Writes = WrittenX = WrittenY = WrittenWidth = WrittenPixel = 0;
    WrittenRight = WrittenBottom = 0;
}

static VOID SetUpAdapter(PDXGKRNL_ADAPTER Target, PDEVICE_OBJECT TargetDevice, DXGKRNL_MINIPORT_CONTEXT *MiniportContext,
                         const ULONG *TargetIds, ULONG Count)
{
    ULONG Index;

    RtlZeroMemory(Target, sizeof(*Target));
    Target->MiniportContext = MiniportContext;
    Target->MiniportDeviceContext = Target;
    Target->FunctionalDeviceObject = TargetDevice;
    Target->State = DxgkAdapterStateStarted;
    for (Index = 0; Index < Count; Index++)
        Target->CommittedTargetIds[Index] = TargetIds[Index];
    Target->CommittedTargetCount = Count;
}

static VOID WriteSurfaceRow(ULONG Top)
{
    static ULONG Row[SURFACE_WIDTH];
    ULONG Index;

    for (Index = 0; Index < SURFACE_WIDTH; Index++)
        Row[Index] = Index;
    WriteRoutine(Row, sizeof(Row), 0, Top, SURFACE_WIDTH, 1);
}

static VOID MonitorOnSecondOutput(VOID)
{
    static const ULONG Targets[] = { 7, 9 };

    Reset(FALSE, 9, 1920, 1080);
    SetUpAdapter(&Adapter, &Device, &Context, Targets, RTL_NUMBER_OF(Targets));
    DxgkpSetPostDisplayOwner(&Adapter);
    DxgkpBugCheckCallback(NULL, 0);
    HOST_CHECK_MSG(EnableCalls == 2 && EnabledTargets[0] == 7 && EnabledTargets[1] == 9,
                   "with the monitor on the second output the stop screen tried %u targets: %u, %u",
                   EnableCalls, EnabledTargets[0], EnabledTargets[1]);
    HOST_CHECK_MSG(WriteRoutine == DxgkpStopScreenWrite, "the stop screen did not take the output with the monitor");
    if (WriteRoutine == NULL)
        return;
    WriteSurfaceRow(0);
    HOST_CHECK_MSG(Writes == 1 && WrittenX == (1920 - SURFACE_WIDTH) / 2 && WrittenY == (1080 - SURFACE_HEIGHT) / 2,
                   "the first stop screen row made %u writes at %u,%u", Writes, WrittenX, WrittenY);
}

static VOID FirstOutputStops(VOID)
{
    static const ULONG Targets[] = { 3, 5, 6 };

    Reset(FALSE, 3, 1920, 1080);
    SetUpAdapter(&Adapter, &Device, &Context, Targets, RTL_NUMBER_OF(Targets));
    DxgkpSetPostDisplayOwner(&Adapter);
    DxgkpBugCheckCallback(NULL, 0);
    HOST_CHECK_MSG(EnableCalls == 1 && EnabledTargets[0] == 3,
                   "the stop screen kept enabling outputs after the first one took it: %u calls", EnableCalls);
}

static VOID NoCommittedOutput(VOID)
{
    Reset(FALSE, 0, 1920, 1080);
    SetUpAdapter(&Adapter, &Device, &Context, NULL, 0);
    DxgkpSetPostDisplayOwner(&Adapter);
    DxgkpBugCheckCallback(NULL, 0);
    HOST_CHECK_MSG(EnableCalls == 1 && EnabledTargets[0] == 0,
                   "an adapter with no committed output was asked for %u targets, first %u", EnableCalls, EnabledTargets[0]);
    HOST_CHECK_MSG(WriteRoutine == DxgkpStopScreenWrite, "an adapter with no committed output shows no stop screen");
}

static VOID NoMonitor(VOID)
{
    static const ULONG Targets[] = { 1, 2 };

    Reset(FALSE, 77, 1920, 1080);
    SetUpAdapter(&Adapter, &Device, &Context, Targets, RTL_NUMBER_OF(Targets));
    DxgkpSetPostDisplayOwner(&Adapter);
    DxgkpBugCheckCallback(NULL, 0);
    HOST_CHECK_MSG(EnableCalls == 2, "with no monitor the stop screen tried %u targets", EnableCalls);
    HOST_CHECK_MSG(WriteRoutine == NULL, "the stop screen writes to an adapter that refused every output");
}

static VOID SmallDisplay(VOID)
{
    static const ULONG Targets[] = { 4 };
    const ULONG OffsetX = (SURFACE_WIDTH - 800) / 2;
    const ULONG OffsetY = (SURFACE_HEIGHT - 600) / 2;

    Reset(FALSE, 4, 800, 600);
    SetUpAdapter(&Adapter, &Device, &Context, Targets, RTL_NUMBER_OF(Targets));
    DxgkpSetPostDisplayOwner(&Adapter);
    DxgkpBugCheckCallback(NULL, 0);
    HOST_CHECK_MSG(WriteRoutine == DxgkpStopScreenWrite, "an 800x600 display shows no stop screen");
    if (WriteRoutine == NULL)
        return;

    WriteSurfaceRow(OffsetY - 1);
    HOST_CHECK_MSG(Writes == 0, "a row above an 800x600 display was written %u times", Writes);

    WriteSurfaceRow(OffsetY);
    HOST_CHECK_MSG(Writes == 1 && WrittenX == 0 && WrittenY == 0 && WrittenWidth == 800,
                   "the top row of an 800x600 display was written %u times at %u,%u, %u wide", Writes, WrittenX, WrittenY, WrittenWidth);
    HOST_CHECK_MSG(WrittenPixel == OffsetX, "the top row of an 800x600 display starts with surface pixel %u", WrittenPixel);

    WriteSurfaceRow(OffsetY + 600);
    HOST_CHECK_MSG(Writes == 1 && WrittenRight <= 800 && WrittenBottom <= 600,
                   "the stop screen was written past an 800x600 display, to %u,%u", WrittenRight, WrittenBottom);
}

static VOID AdapterCannotWrite(VOID)
{
    static const ULONG Targets[] = { 4 };

    Reset(FALSE, 4, 1920, 1080);
    SetUpAdapter(&Adapter, &Device, &NoWriteContext, Targets, RTL_NUMBER_OF(Targets));
    DxgkpSetPostDisplayOwner(&Adapter);
    HOST_CHECK_MSG(MemoryDisplayStarts == 0, "an adapter that cannot write a stop screen took the boot screen");
    DxgkpBugCheckCallback(NULL, 0);
    HOST_CHECK_MSG(WriteRoutine == NULL, "the stop screen goes to an adapter without a write routine");
}

static VOID FirmwareScreenStays(VOID)
{
    static const ULONG Targets[] = { 4 };

    Reset(TRUE, 4, 1920, 1080);
    SetUpAdapter(&Adapter, &Device, &Context, Targets, RTL_NUMBER_OF(Targets));
    DxgkpSetPostDisplayOwner(&Adapter);
    HOST_CHECK_MSG(MemoryDisplayStarts == 0, "a memory display replaced the boot video driver");
    HOST_CHECK_MSG(g_StopScreenInMemory == 0, "the stop screen is drawn in memory next to a boot video driver");
}

static VOID OwnerChanges(VOID)
{
    static const ULONG FirstTargets[] = { 4 };
    static const ULONG SecondTargets[] = { 8 };

    Reset(FALSE, 8, 2560, 1440);
    SetUpAdapter(&Adapter, &Device, &Context, FirstTargets, RTL_NUMBER_OF(FirstTargets));
    SetUpAdapter(&SecondAdapter, &SecondDevice, &Context, SecondTargets, RTL_NUMBER_OF(SecondTargets));
    DxgkpSetPostDisplayOwner(&Adapter);
    DxgkpSetPostDisplayOwner(&SecondAdapter);
    HOST_CHECK_MSG(MemoryDisplayStarts == 1, "the memory display was started %u times for two adapters", MemoryDisplayStarts);
    DxgkpBugCheckCallback(NULL, 0);
    HOST_CHECK_MSG(EnableCalls == 1 && EnabledTargets[0] == 8,
                   "after the display moved the stop screen enabled %u targets, first %u", EnableCalls, EnabledTargets[0]);
    HOST_CHECK_MSG(WriteRoutine == DxgkpStopScreenWrite && g_DxgkStopScreenDevice == &SecondAdapter,
                   "the stop screen does not go to the adapter that owns the display now");
}

int main(void)
{
    KeInitializeSpinLock(&g_PostDisplayOwnerLock);
    Context.InitData.s.DxgkDdiSystemDisplayEnable = SystemDisplayEnable;
    Context.InitData.s.DxgkDdiSystemDisplayWrite = SystemDisplayWrite;
    NoWriteContext.InitData.s.DxgkDdiSystemDisplayEnable = SystemDisplayEnable;

    MonitorOnSecondOutput();
    FirstOutputStops();
    NoCommittedOutput();
    NoMonitor();
    SmallDisplay();
    AdapterCannotWrite();
    FirmwareScreenStays();
    OwnerChanges();
    return HOST_CHECK_DONE();
}
