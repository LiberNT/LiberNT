/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify DWM prunes closed, resized, and DX-promoted GDI redirection views on the frame they leave
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/system/dwm/dwm.c"
#include <hostcheck.h>

#define STOP_EVENT ((HANDLE)0x10)
#define WAKE_EVENT ((HANDLE)0x20)
#define SEC_BASE   ((ULONG_PTR)0x1000)

enum { Width = 64, Height = 48 };

static ULONG BackdropPixels[Width * Height];
static BYTE FrameBuffer[DWM_FRAME_BYTES];
static int Fetches, UnmapCalls, ClosedSections;
static BOOL Stopped;

DPT_BANK g_DwmPresentTrace;

BOOL WINAPI UnmapViewOfFile(LPCVOID BaseAddress)
{
    if (BaseAddress != NULL)
        UnmapCalls++;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Object)
{
    if ((ULONG_PTR)Object >= SEC_BASE && (ULONG_PTR)Object < SEC_BASE + 0x100)
        ClosedSections++;
    return TRUE;
}

ULONG_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine)
{
    PDWM_FRAME_HEADER Header = (PDWM_FRAME_HEADER)Param;
    PDWM_WIN Wins;

    if (Routine == DWM_ROUTINE_ATTACH)
    {
        ((DWM_ATTACH *)Param)->hWake = WAKE_EVENT;
        return STATUS_SUCCESS;
    }
    if (Routine != DWM_ROUTINE_GETFRAME)
        return STATUS_SUCCESS;

    Fetches++;
    memset(Header, 0, sizeof(*Header));
    Header->Magic = DWM_FRAME_MAGIC;
    Header->WinArrayBase = DWM_WINARRAY_BASE;
    Header->BlurRectArrayBase = DWM_BLURRECTARRAY_BASE;
    Header->ShapeRectArrayBase = DWM_SHAPERECTARRAY_BASE;
    Header->ScreenW = Width;
    Header->ScreenH = Height;
    Header->Displays = 1;
    Header->Count = 3;
    Wins = (PDWM_WIN)((BYTE *)Header + DWM_WINARRAY_BASE);
    memset(Wins, 0, 3 * sizeof(DWM_WIN));

    /* 10/1 stays live */
    Wins[0].WindowHandle = 0x100;
    Wins[0].SurfaceId = 10;
    Wins[0].Generation = 1;
    Wins[0].BaseGlobalShare = 0;
    Wins[0].cx = 16;
    Wins[0].cy = 16;

    /* 30 resized to gen 2 */
    Wins[1].WindowHandle = 0x300;
    Wins[1].SurfaceId = 30;
    Wins[1].Generation = 2;
    Wins[1].BaseGlobalShare = 0;
    Wins[1].cx = 20;
    Wins[1].cy = 20;

    /* 40/1 promoted to DX shared surface */
    Wins[2].WindowHandle = 0x400;
    Wins[2].SurfaceId = 40;
    Wins[2].Generation = 1;
    Wins[2].BaseGlobalShare = 0x777;
    Wins[2].cx = 16;
    Wins[2].cy = 16;

    Stopped = TRUE;
    return STATUS_SUCCESS;
}

static BOOL LoopChecksDone;
static BOOL LiveStillUsed, ClosedDropped, ResizedDropped, DxDropped, PinnedKept;
static int UnmapAtFrame, ClosedAtFrame;

BOOL DwmGpuComposeBegin(ULONG Color, const BYTE *Backdrop, BOOL Refresh, const RECT *Damage, ULONG Count, BOOL Capture)
{
    (void)Color; (void)Backdrop; (void)Refresh; (void)Damage; (void)Count; (void)Capture;
    if (!LoopChecksDone)
    {
        LoopChecksDone = TRUE;
        LiveStillUsed  = g_views[0].Used;
        ClosedDropped  = !g_views[1].Used;
        ResizedDropped = !g_views[2].Used;
        DxDropped      = !g_views[3].Used;
        PinnedKept     = g_views[4].Used;
        UnmapAtFrame   = UnmapCalls;
        ClosedAtFrame  = ClosedSections;
    }
    return TRUE;
}

DWORD WINAPI MsgWaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Milliseconds, DWORD Mask)
{
    (void)Count; (void)Handles; (void)All; (void)Milliseconds; (void)Mask;
    return WAIT_OBJECT_0;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds)
{
    (void)Handle; (void)Milliseconds;
    return Stopped ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

int WINAPI GetSystemMetrics(int Index)
{
    switch (Index)
    {
        case SM_CXSCREEN: case SM_CXVIRTUALSCREEN: return Width;
        case SM_CYSCREEN: case SM_CYVIRTUALSCREEN: return Height;
    }
    return 0;
}

HBITMAP WINAPI CreateDIBSection(HDC Dc, const BITMAPINFO *Info, UINT Usage, void **Bits, HANDLE Section, DWORD Offset)
{
    (void)Dc; (void)Info; (void)Usage; (void)Section; (void)Offset;
    *Bits = BackdropPixels;
    return (HBITMAP)1;
}

LPVOID WINAPI VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD Type, DWORD Protect)
{
    (void)Address; (void)Type; (void)Protect;
    HOST_CHECK(Size == sizeof(FrameBuffer));
    return FrameBuffer;
}

DWM_GPU_INITIALIZE_RESULT DwmGpuComposeInitialize(LONG W, LONG H) { (void)W; (void)H; return DWM_GPU_INITIALIZE_READY; }
static int DirectOutputs, DirectOutputsCleared;

void DwmGpuComposeDirectOutput(const RECT *Output)
{
    if (Output)
        DirectOutputs++;
    else
        DirectOutputsCleared++;
}

DWM_GPU_RESULT DwmGpuComposeEnd(void) { return DWM_GPU_COMPLETE; }

ULONG_PTR Zero(void) { return 0; }
ULONG_PTR One(void) { return 1; }
#pragma GCC diagnostic ignored "-Wattribute-alias"
#define RETURNS_ZERO(Name) extern __typeof__(Name) Name __attribute__((alias("Zero")))
#define RETURNS_ONE(Name) extern __typeof__(Name) Name __attribute__((alias("One")))

RETURNS_ZERO(DwmGpuComposeNeedsSurfacePixels); RETURNS_ZERO(DwmGpuComposeSupportsPointer);
RETURNS_ZERO(DwmSettingsUpdateRemote); RETURNS_ZERO(GetMonitorInfoW); RETURNS_ZERO(GetPixel);
RETURNS_ZERO(GetProcAddress); RETURNS_ZERO(PeekMessageW); RETURNS_ZERO(QueryPerformanceCounter);
RETURNS_ZERO(QueryPerformanceFrequency); RETURNS_ZERO(DwmGpuComposeReadChrome);
RETURNS_ONE(CreateCompatibleDC); RETURNS_ONE(DeleteDC); RETURNS_ONE(DeleteObject);
RETURNS_ONE(DwmDxAcknowledgeSurface); RETURNS_ONE(DwmDxCleanupSurfaces); RETURNS_ONE(DwmDxHoldFrames);
RETURNS_ONE(DwmDxIdleFrames); RETURNS_ONE(DwmDxReleaseRedirectionMappings); RETURNS_ONE(DwmDxScanoutStopped);
RETURNS_ONE(DwmDxSweepSurfaces);
RETURNS_ONE(DwmFrameOutlineColor); RETURNS_ONE(DwmGpuComposeBlurWindow); RETURNS_ONE(DwmGpuComposeCaptureBackdrop);
RETURNS_ONE(DwmGpuComposeClientCopiesRetired); RETURNS_ONE(DwmGpuComposeCommitStableWindow);
RETURNS_ONE(DwmGpuComposeHasPointerImage); RETURNS_ONE(DwmGpuComposeIsActive); RETURNS_ONE(DwmGpuComposeOutline);
RETURNS_ONE(DwmGpuComposePrepare); RETURNS_ONE(DwmGpuComposePrepareWindow); RETURNS_ONE(DwmGpuComposeResize);
RETURNS_ONE(DwmGpuComposeScene); RETURNS_ONE(DwmGpuComposeShutdown); RETURNS_ONE(DwmGpuComposeVisualTree);
RETURNS_ONE(DwmGpuComposeWaitPrepared); RETURNS_ONE(DwmGpuComposeWindow); RETURNS_ONE(DwmGpuComposeWindowChrome);
RETURNS_ONE(DwmGpuComposeWindowExtendedButtons); RETURNS_ONE(DwmPresentTraceFrame);
RETURNS_ONE(DwmSettingsApplyWindow); RETURNS_ONE(DwmSettingsRead); RETURNS_ONE(DwmSettingsUpdateBlurScale);
RETURNS_ONE(DwmVisualTreeAcknowledge); RETURNS_ONE(DwmVisualTreePull); RETURNS_ONE(DwmVisualTreeShutdown);
RETURNS_ONE(DwmWindowThreadCreate); RETURNS_ONE(DwmWindowThreadDestroy); RETURNS_ONE(ExtEscape);
RETURNS_ONE(GetCurrentThread); RETURNS_ONE(GetCurrentThreadId); RETURNS_ONE(GetDC); RETURNS_ONE(GetDeviceCaps);
RETURNS_ONE(GetEnvironmentVariableW); RETURNS_ONE(GetSysColor); RETURNS_ONE(GetTickCount); RETURNS_ONE(LoadLibraryW);
RETURNS_ONE(MonitorFromPoint); RETURNS_ONE(MulDiv); RETURNS_ONE(NtDCompositionCreateConnection);
RETURNS_ONE(NtDCompositionDestroyConnection); RETURNS_ONE(PaintDesktop); RETURNS_ONE(ReleaseDC);
RETURNS_ONE(SelectObject); RETURNS_ONE(SetThreadDescription); RETURNS_ONE(SetThreadPriority);
RETURNS_ONE(SetViewportOrgEx);

static void SeedView(ULONG Slot, ULONG Id, ULONG Gen, BOOL Pinned)
{
    g_views[Slot].Used = TRUE;
    g_views[Slot].Id = Id;
    g_views[Slot].Generation = Gen;
    g_views[Slot].Pinned = Pinned;
    g_views[Slot].LastSeenFrame = 1;
    g_views[Slot].hSection = (HANDLE)(SEC_BASE + Slot);
    g_views[Slot].View = (void *)(ULONG_PTR)(0x2000 + Slot * 0x100);
}



int main(void)
{
    memset(g_views, 0, sizeof(g_views));
    g_frameSeq = 1;
    SeedView(0, 10, 1, FALSE); /* stays live */
    SeedView(1, 20, 1, FALSE); /* closed window */
    SeedView(2, 30, 1, FALSE); /* superseded generation */
    SeedView(3, 40, 1, FALSE); /* promoted to DX */
    SeedView(4, 50, 1, TRUE);  /* pinned close-ghost */

    /* Hook via DwmGpuComposeBegin to snapshot g_views right after DwmPruneViews in the same frame */
    Fetches = UnmapCalls = ClosedSections = 0;
    Stopped = FALSE;
    LoopChecksDone = FALSE;
    DwmComposeLoop(STOP_EVENT);

    HOST_CHECK_MSG(Fetches == 1, "expected 1 composed frame, got %d", Fetches);
    HOST_CHECK_MSG(LoopChecksDone, "frame snapshot did not run");
    HOST_CHECK_MSG(LiveStillUsed, "live GDI view 10/1 must remain cached");
    HOST_CHECK_MSG(ClosedDropped, "closed GDI view 20/1 must be pruned immediately");
    HOST_CHECK_MSG(ResizedDropped, "superseded resize view 30/1 must be pruned immediately");
    HOST_CHECK_MSG(DxDropped, "DX-promoted view 40/1 must be pruned immediately");
    HOST_CHECK_MSG(PinnedKept, "pinned close-ghost view 50/1 must remain cached");
    HOST_CHECK_MSG(UnmapAtFrame == 3, "expected 3 unmapped views at frame time, got %d", UnmapAtFrame);
    HOST_CHECK_MSG(ClosedAtFrame == 3, "expected 3 closed section handles at frame time, got %d", ClosedAtFrame);
    HOST_CHECK_MSG(DirectOutputs == 0 && DirectOutputsCleared == Fetches, "%d frames without a direct window, cleared %d times, set %d times",
                   Fetches, DirectOutputsCleared, DirectOutputs);
    return HOST_CHECK_DONE();
}
