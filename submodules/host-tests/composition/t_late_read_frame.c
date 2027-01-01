/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The compositor draws the whole desktop again when a read of a window finds its picture late,
 *              and tells win32k when it has finished with a frame
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "base/system/dwm/dwm.c"
#include <hostcheck.h>

#define STOP_EVENT ((HANDLE)0x10)
#define WAKE_EVENT ((HANDLE)0x20)
#define READ_WINDOW 0x30
#define READ_REQUEST 0x40

enum { Width = 64, Height = 48, MaxFetches = 32 };

static ULONG BackdropPixels[Width * Height];
static BYTE FrameBuffer[DWM_FRAME_BYTES];
static int LateReads, Fetches, IdleWaits, Reads, Frames, FullFrames;
static BOOL ReadPending, Stopped;
static ULONG IdleRetry;
static char Steps[64];

static void Step(char Name)
{
    size_t Length = strlen(Steps);

    if (IdleWaits == 0 && Length < sizeof(Steps) - 1)
        Steps[Length] = Name;
}

DPT_BANK g_DwmPresentTrace;

ULONG_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine)
{
    PDWM_FRAME_HEADER Header = (PDWM_FRAME_HEADER)Param;
    PDWM_WIN Window;

    if (Routine == DWM_ROUTINE_ATTACH)
    {
        ((DWM_ATTACH *)Param)->hWake = WAKE_EVENT;
        return STATUS_SUCCESS;
    }
    if (Routine == DWM_ROUTINE_PRESENTED)
        Step((char)('0' + Param));
    if (Routine != DWM_ROUTINE_GETFRAME)
        return STATUS_SUCCESS;
    Step('G');

    Stopped |= ++Fetches >= MaxFetches;
    memset(Header, 0, sizeof(*Header));
    Header->Magic = DWM_FRAME_MAGIC;
    Header->WinArrayBase = DWM_WINARRAY_BASE;
    Header->BlurRectArrayBase = DWM_BLURRECTARRAY_BASE;
    Header->ShapeRectArrayBase = DWM_SHAPERECTARRAY_BASE;
    Header->ScreenW = Width;
    Header->ScreenH = Height;
    Header->Displays = 1;
    Header->Count = 1;
    Header->IdleRetryMs = IdleRetry;
    Header->ChromeRequest = ReadPending ? READ_REQUEST : 0;
    Header->ChromeWindow = READ_WINDOW;
    Header->ChromeContent = DWM_READ_CLIENT;
    Window = (PDWM_WIN)((BYTE *)Header + DWM_WINARRAY_BASE);
    memset(Window, 0, sizeof(*Window));
    Window->WindowHandle = READ_WINDOW;
    Window->cx = Width / 2;
    Window->cy = Height / 2;
    return STATUS_SUCCESS;
}

BOOL DwmGpuComposeReadChrome(const DWM_WIN *Window, ULONGLONG Request, ULONG Content, LONG OriginX, LONG OriginY)
{
    HOST_CHECK(Window != NULL && Window->WindowHandle == READ_WINDOW);
    HOST_CHECK(Request == READ_REQUEST && Content == DWM_READ_CLIENT);
    if (Reads++ < LateReads)
        return FALSE;
    ReadPending = FALSE;
    return TRUE;
}

BOOL DwmGpuComposeBegin(ULONG Color, const BYTE *Backdrop, BOOL Refresh, const RECT *Damage, ULONG Count)
{
    Step('D');
    Frames++;
    FullFrames += Damage == NULL;
    return TRUE;
}

/* The loop waits here only when it has nothing to draw: the first time the read arrives, the second time the test ends */
DWORD WINAPI MsgWaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Milliseconds, DWORD Mask)
{
    HOST_CHECK(Count == 2 && Handles[0] == STOP_EVENT && Handles[1] == WAKE_EVENT);
    if (++IdleWaits > 1)
        return WAIT_OBJECT_0;
    Frames = FullFrames = 0;
    ReadPending = TRUE;
    return WAIT_OBJECT_0 + 1;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds)
{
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
    *Bits = BackdropPixels;
    return (HBITMAP)1;
}

LPVOID WINAPI VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD Type, DWORD Protect)
{
    HOST_CHECK(Size == sizeof(FrameBuffer));
    return FrameBuffer;
}

DWM_GPU_INITIALIZE_RESULT DwmGpuComposeInitialize(LONG W, LONG H) { return DWM_GPU_INITIALIZE_READY; }
DWM_GPU_RESULT DwmGpuComposeEnd(void) { Step('E'); return DWM_GPU_COMPLETE; }
void DwmGpuComposeDirectOutput(const RECT *Output) { }

ULONG_PTR Zero(void) { return 0; }
ULONG_PTR One(void) { return 1; }
#pragma GCC diagnostic ignored "-Wattribute-alias"
#define RETURNS_ZERO(Name) HOST_ALIAS(Name, Zero)
#define RETURNS_ONE(Name) HOST_ALIAS(Name, One)

/* What the loop calls besides the functions above, which has no part in the test */
RETURNS_ZERO(DwmGpuComposeNeedsSurfacePixels); RETURNS_ZERO(DwmGpuComposeSupportsPointer);
RETURNS_ZERO(DwmSettingsUpdateRemote); RETURNS_ZERO(GetMonitorInfoW); RETURNS_ZERO(GetPixel);
RETURNS_ZERO(GetProcAddress); RETURNS_ZERO(PeekMessageW); RETURNS_ZERO(QueryPerformanceCounter);
RETURNS_ZERO(QueryPerformanceFrequency);
RETURNS_ONE(CloseHandle); RETURNS_ONE(CreateCompatibleDC); RETURNS_ONE(DeleteDC); RETURNS_ONE(DeleteObject);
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

int main(void)
{
    for (LateReads = 0; LateReads <= 2; LateReads++)
    {
        Fetches = IdleWaits = Reads = 0;
        ReadPending = Stopped = FALSE;
        DwmComposeLoop(STOP_EVENT);
        HOST_CHECK_MSG(!Stopped, "%d late: the loop never went idle", LateReads);
        HOST_CHECK_MSG(Frames == LateReads && FullFrames == LateReads, "%d late: %d frames, %d of the whole desktop", LateReads,
                       Frames, FullFrames);
        HOST_CHECK_MSG(Reads == LateReads + 1 && !ReadPending, "%d late: the read was tried %d times", LateReads, Reads);
    }
    for (IdleRetry = 0; IdleRetry <= 200; IdleRetry += 200)
    {
        LateReads = Fetches = IdleWaits = Reads = 0;
        ReadPending = Stopped = FALSE;
        memset(Steps, 0, sizeof(Steps));
        DwmComposeLoop(STOP_EVENT);
        HOST_CHECK_MSG(strcmp(Steps, IdleRetry ? "GDE0G2" : "GDE0G") == 0, "retry after %u ms: the steps are %s", IdleRetry,
                       Steps);
    }
    return HOST_CHECK_DONE();
}
