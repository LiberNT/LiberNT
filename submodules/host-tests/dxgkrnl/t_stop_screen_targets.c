/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The stop screen finds the output that has a monitor, fits displays of any size and stays off adapters that cannot draw it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/adapter_map_core.c"
#include <hostrt.h>
#include <setjmp.h>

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
static ULONG RoutineWidth, RoutineHeight;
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

NTSTATUS NTAPI InbvSetDisplayWriteRoutine(PVID_DISPLAY_WRITE_ROUTINE Routine, ULONG ShownWidth, ULONG ShownHeight)
{
    if (!BootDriverInstalled)
        return STATUS_DEVICE_NOT_READY;
    WriteRoutine = Routine;
    RoutineWidth = ShownWidth;
    RoutineHeight = ShownHeight;
    return STATUS_SUCCESS;
}

static ULONG QueuedDpcs, QueuedItems, Repaints;

VOID DxgkDisplayRepaintDesktop(PDXGKRNL_ADAPTER Target)
{
    HOST_CHECK(Target == g_PostDisplayOwnerAdapter);
    Repaints++;
}

BOOLEAN NTAPI KeInsertQueueDpc(PKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
{
    HOST_CHECK(Dpc == &g_DxgkRestoreDisplayDpc);
    QueuedDpcs++;
    return TRUE;
}

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    QueuedItems++;
}

static VOID RunRestoreDpc(VOID)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    DxgkpRestoreDisplayDpcRoutine(&g_DxgkRestoreDisplayDpc, NULL, NULL, NULL);
    KeLowerIrql(OldIrql);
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
    g_DxgkStopScreenAdapter = NULL;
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

    Reset(FALSE, 4, 800, 600);
    SetUpAdapter(&Adapter, &Device, &Context, Targets, RTL_NUMBER_OF(Targets));
    DxgkpSetPostDisplayOwner(&Adapter);
    DxgkpBugCheckCallback(NULL, 0);
    HOST_CHECK_MSG(WriteRoutine == DxgkpStopScreenWrite, "an 800x600 display shows no stop screen");
    if (WriteRoutine == NULL)
        return;

    HOST_CHECK_MSG(RoutineWidth == 800 && RoutineHeight == 600, "an 800x600 display is said to show %ux%u", RoutineWidth, RoutineHeight);
    WriteSurfaceRow(0);
    HOST_CHECK_MSG(Writes == 1 && WrittenX == 0 && WrittenY == 0 && WrittenWidth == 800,
                   "the top row of the surface was written %u times on an 800x600 display, at %u,%u, %u wide", Writes, WrittenX, WrittenY, WrittenWidth);
    HOST_CHECK_MSG(WrittenPixel == 0, "the top row of an 800x600 display starts with surface pixel %u, so the start of each line is lost", WrittenPixel);

    WriteSurfaceRow(600);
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

/* The kernel calls the restore routine once the processors run, and its DPC asks for the reset */
static VOID DebuggerStopGivesBack(VOID)
{
    static const ULONG Targets[] = { 4 };
    ULONG Stop;

    Reset(TRUE, 4, 1920, 1080);
    SetUpAdapter(&Adapter, &Device, &Context, Targets, RTL_NUMBER_OF(Targets));
    ExInitializeRundownProtection(&Adapter.RundownRef);
    Adapter.TdrTimerActive = 1;
    DxgkpSetPostDisplayOwner(&Adapter);

    /* The driver was not asked for the display, so its mode still runs and only the picture has to come back */
    for (Stop = 1; Stop <= 2; Stop++)
    {
        QueuedItems = Repaints = 0;
        DxgkpInbvRestoreDisplay();
        RunRestoreDpc();
        RunRestoreDpc();
        HOST_CHECK_MSG(QueuedItems == 1 && Adapter.TdrResetRequested == 0, "text drawn over a running mode queued %u items, reset %ld",
                       QueuedItems, (long)Adapter.TdrResetRequested);
        DxgkpRepaintWorker(NULL);
        HOST_CHECK_MSG(Repaints == 1, "the desktop was painted %u times", Repaints);
    }

    for (Stop = 1; Stop <= 8; Stop++)
    {
        QueuedDpcs = QueuedItems = 0;
        DxgkpEnableSystemDisplay();
        HOST_CHECK_MSG(EnableCalls == Stop && g_DxgkStopScreenAdapter == &Adapter, "stop %u did not take the display", Stop);
        HOST_CHECK_MSG(Adapter.TdrResetRequested == 0 && QueuedItems == 0, "stop %u asked for a reset while the machine was stopped", Stop);
        DxgkpInbvRestoreDisplay();
        HOST_CHECK_MSG(QueuedDpcs == 1, "after stop %u %u DPCs were queued", Stop, QueuedDpcs);
        RunRestoreDpc();
        HOST_CHECK_MSG(Adapter.TdrResetRequested == 1 && Adapter.TdrStopScreenReset == 1 && QueuedItems == 1,
                       "after stop %u the adapter reset was not asked for", Stop);
        HOST_CHECK_MSG(WriteRoutine == NULL, "after stop %u the console still writes to the driver", Stop);
        HOST_CHECK_MSG(g_DxgkStopScreenAdapter == NULL, "after stop %u the display counts as taken", Stop);
        Adapter.TdrResetRequested = Adapter.TdrStopScreenReset = Adapter.TdrWorkQueued = 0;
        ExReleaseRundownProtection(&Adapter.RundownRef);
    }

    /* The adapter the stop took is gone from the display by the time the DPC runs */
    QueuedDpcs = QueuedItems = 0;
    DxgkpEnableSystemDisplay();
    DxgkpInbvRestoreDisplay();
    g_PostDisplayOwnerAdapter = NULL;
    RunRestoreDpc();
    HOST_CHECK_MSG(QueuedItems == 0 && Adapter.TdrResetRequested == 0, "an adapter that lost the display was reset");
}

static sigjmp_buf Decided;
static ULONG BugChecks, Resets, LostLinks, Commits;
static BOOLEAN WholeReset;

VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    HOST_CHECK(Code == 0x116);
    BugChecks++;
    siglongjmp(Decided, 1);
}

VOID VidSchDumpEngineDiagnostics(PDXGKRNL_ADAPTER Target, BOOLEAN Full) { }
VOID DxgkGpuVaDumpRecentEvents(VOID) { }
VOID DxgkPresentSubmissionsOpened(PDXGKRNL_ADAPTER Target) { }

/* The first step of an adapter reset, after everything that can refuse one */
VOID DxgkPresentBeginReset(PDXGKRNL_ADAPTER Target)
{
    Resets++;
    if (!WholeReset)
        siglongjmp(Decided, 1);
}

NTSTATUS VidSchPrepareAdapterReset(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
VOID VidSchCompleteAdapterReset(PDXGKRNL_ADAPTER Target, BOOLEAN ResetSucceeded) { HOST_CHECK(ResetSucceeded); }
NTSTATUS VidSchResumeScheduler(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
VOID DxgkVidMmQuiesceAdapter(PDXGKRNL_ADAPTER Target) { }
NTSTATUS DxgkVidMmRecoverFromTimeout(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmRestoreHostApertures(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
VOID DxgkVidMmReapRetiredBackings(PDXGKRNL_ADAPTER Target, BOOLEAN Force) { }
VOID DxgkVidMmKickDeferredDestroyBatches(PDXGKRNL_ADAPTER Target) { }
VOID DxgkVidMmResumeAdapter(PDXGKRNL_ADAPTER Target) { }
NTSTATUS DxgkGpuVaRestorePagingProcess(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
VOID DxgkMarkAdapterProcessTablesLost(PDXGKRNL_ADAPTER Target) { }
VOID NTAPI DxgkTdrResetAdapterSynchronizationObjects(PDXGKRNL_ADAPTER Target) { }
VOID DxgkPresentRetireScanout(PDXGKRNL_ADAPTER Target) { }
VOID DxgkPresentCompleteReset(PDXGKRNL_ADAPTER Target) { }
NTSTATUS DxgkDisplayPresentRect(PDXGKRNL_ADAPTER Target, const RECT *DirtyRect) { return STATUS_SUCCESS; }
VOID DxgkRequestCompositionRefresh(VOID) { }

static NTSTATUS APIENTRY ResetFromTimeout(IN_CONST_HANDLE Context) { return STATUS_SUCCESS; }
static NTSTATUS APIENTRY RestartFromTimeout(IN_CONST_HANDLE Context) { return STATUS_SUCCESS; }

VOID DxgkDisplayMarkLinksLost(PDXGKRNL_ADAPTER Target)
{
    HOST_CHECK(Target == &Adapter && Commits == 0);
    LostLinks++;
}

NTSTATUS DxgkDisplayCommitVidPn(PDXGKRNL_ADAPTER Target)
{
    HOST_CHECK_MSG(LostLinks == 1, "the mode is set again with the links taken for up");
    HOST_CHECK_MSG(Target->LinkRetrainAttempts == 0, "%d failures from before the reset still count", Target->LinkRetrainAttempts);
    Commits++;
    return STATUS_SUCCESS;
}

static VOID RunWorker(BOOLEAN StopScreen)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    KeInitializeMutex(&Adapter.Level3TransitionMutex, 0);
    KeInitializeSpinLock(&Adapter.TdrHistoryLock);
    KeInitializeTimer(&Adapter.TdrDdiTimer);
    KeInitializeDpc(&Adapter.TdrDdiDpc, DxgkpTdrDdiDpcRoutine, &Adapter);
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportContext = &Context;
    Adapter.TdrTimerActive = 1;
    Adapter.TdrConfig.TdrLevel = DXGKP_TDR_LEVEL_RECOVER;
    Adapter.TdrConfig.TdrDebugMode = DXGKP_TDR_DEBUG_RECOVER_NO_PROMPT;
    Adapter.TdrConfig.TdrDdiDelay = 5;
    Adapter.TdrConfig.TdrLimitCount = 0;
    Adapter.TdrResetRequested = 1;
    Adapter.TdrStopScreenReset = StopScreen;
    Adapter.MiniportDeviceContext = &Adapter;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.LinkRetrainAttempts = 4;
    KeInitializeMutex(&Adapter.AdapterMutex, 0);
    KeInitializeMutex(&Adapter.KmdExclusiveMutex, 0);
    KeInitializeMutex(&Adapter.MiniportCallbackMutex, 0);
    KeInitializeSpinLock(&Adapter.SubmitDmaLock);
    KeInitializeSpinLock(&Adapter.DmaBufferCacheLock);
    InitializeListHead(&Adapter.SubmitDmaListHead);
    InitializeListHead(&Adapter.SubmitDmaRetireListHead);
    KeInitializeEvent(&Adapter.SubmitDmaRetireDrainedEvent, NotificationEvent, TRUE);
    Adapter.MiniportContext->IsDisplayOnlyDriver = FALSE;
    Context.InitData.s.DxgkDdiResetFromTimeout = ResetFromTimeout;
    Context.InitData.s.DxgkDdiRestartFromTimeout = RestartFromTimeout;
    ExInitializeRundownProtection(&Adapter.RundownRef);
    HOST_CHECK(ExAcquireRundownProtection(&Adapter.RundownRef));
    BugChecks = Resets = LostLinks = Commits = 0;
    if (sigsetjmp(Decided, 0) == 0)
        DxgkpTdrWorker(&Adapter);
}

static VOID StopIsNoTimeout(VOID)
{
    RunWorker(FALSE);
    HOST_CHECK_MSG(BugChecks == 1 && Resets == 0, "a GPU failure past the limit made %u bug checks, %u resets", BugChecks, Resets);
    RunWorker(TRUE);
    HOST_CHECK_MSG(BugChecks == 0 && Resets == 1, "going on from the debugger made %u bug checks, %u resets", BugChecks, Resets);
    HOST_CHECK_MSG(Adapter.TdrStopScreenReset == 0, "the next GPU failure passes for a debugger stop");
    WholeReset = TRUE;
    RunWorker(TRUE);
    WholeReset = FALSE;
    HOST_CHECK_MSG(BugChecks == 0 && Resets == 1 && LostLinks == 1 && Commits == 1, "%u bug checks, %u resets, %u links lost, %u modes set",
                   BugChecks, Resets, LostLinks, Commits);
    HOST_CHECK_MSG(Adapter.TdrRecoveryEntryCount == 0, "a debugger stop counts as a GPU failure");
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
    DebuggerStopGivesBack();
    StopIsNoTimeout();
    return HOST_CHECK_DONE();
}
