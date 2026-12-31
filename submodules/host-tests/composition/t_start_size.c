/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The compositor starts with the size that the desktop has then, not the one from before the device was prepared
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "base/system/dwm/dwm.c"
#include <hostcheck.h>

#define STOP_EVENT ((HANDLE)0x10)
#define WAKE_EVENT ((HANDLE)0x20)
#define CONNECTION ((HANDLE)0x30)

enum { MaxFetches = 32, MaxSide = 256 };

typedef enum _CHANGE_TIME { NoChange, WhilePrepared, WhileAttached, WhileStarted } CHANGE_TIME;

typedef struct _START_CASE
{
    CHANGE_TIME Time;
    RECT Before, After;
    SIZE Primary;
} START_CASE;

static ULONG BackdropPixels[MaxSide * MaxSide];
static BYTE FrameBuffer[DWM_FRAME_BYTES];
static const START_CASE *Case;
static RECT Desktop;
static LONG StartWidth, StartHeight;
static int Fetches, Starts, Attaches, Detaches, Connects, Disconnects;
static BOOL Attached, Active, NoSurfaces, Stopped;

DPT_BANK g_DwmPresentTrace;

static void
ChangeDesktop(CHANGE_TIME Time)
{
    if (Case->Time == Time)
        Desktop = Case->After;
}

ULONG_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine)
{
    PDWM_FRAME_HEADER Header = (PDWM_FRAME_HEADER)Param;

    if (Routine == DWM_ROUTINE_ATTACH)
    {
        DWM_ATTACH *Attach = (DWM_ATTACH *)Param;

        HOST_CHECK(Attached == !Attach->Attach);
        Attached = Attach->Attach != 0;
        if (!Attached)
        {
            ++Detaches;
            return STATUS_SUCCESS;
        }
        ++Attaches;
        ChangeDesktop(WhileAttached);
        Attach->hWake = WAKE_EVENT;
        return STATUS_SUCCESS;
    }
    if (Routine != DWM_ROUTINE_GETFRAME)
        return STATUS_SUCCESS;

    HOST_CHECK(Attached);
    Stopped |= ++Fetches >= MaxFetches;
    memset(Header, 0, sizeof(*Header));
    Header->Magic = DWM_FRAME_MAGIC;
    Header->WinArrayBase = DWM_WINARRAY_BASE;
    Header->BlurRectArrayBase = DWM_BLURRECTARRAY_BASE;
    Header->ShapeRectArrayBase = DWM_SHAPERECTARRAY_BASE;
    Header->ScreenW = Desktop.right - Desktop.left;
    Header->ScreenH = Desktop.bottom - Desktop.top;
    Header->Displays = 1;
    return STATUS_SUCCESS;
}

LONG NTAPI NtDCompositionCreateConnection(BOOL ConnectionFlag, HANDLE Event, HANDLE *Connection)
{
    HOST_CHECK(Attached && Event == WAKE_EVENT);
    ++Connects;
    *Connection = CONNECTION;
    return STATUS_SUCCESS;
}

LONG NTAPI NtDCompositionDestroyConnection(HANDLE Connection)
{
    HOST_CHECK(Connection == CONNECTION);
    ++Disconnects;
    return STATUS_SUCCESS;
}

BOOL DwmGpuComposeWaitPrepared(HANDLE StopEvent)
{
    HOST_CHECK(StopEvent == STOP_EVENT && !Attached && Starts == 0);
    ChangeDesktop(WhilePrepared);
    return TRUE;
}

/* A start for another size than the desktop's has no display to show its picture on, and fails */
DWM_GPU_INITIALIZE_RESULT DwmGpuComposeInitialize(LONG W, LONG H)
{
    HOST_CHECK(Attached);
    if (Active)
        return DWM_GPU_INITIALIZE_READY;
    if (Starts++ == 0)
    {
        StartWidth = W;
        StartHeight = H;
        ChangeDesktop(WhileStarted);
    }
    Active = W == Desktop.right - Desktop.left && H == Desktop.bottom - Desktop.top;
    return Active ? DWM_GPU_INITIALIZE_READY : DWM_GPU_INITIALIZE_OUTPUT_FAILED;
}

BOOL DwmGpuComposeIsActive(void) { return Active; }

void DwmGpuComposeShutdown(void) { Active = FALSE; }

/* The loop waits here only when it has nothing to draw */
DWORD WINAPI MsgWaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Milliseconds, DWORD Mask)
{
    HOST_CHECK(Count == 2 && Handles[0] == STOP_EVENT && Handles[1] == WAKE_EVENT);
    return WAIT_OBJECT_0;
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds)
{
    return Stopped ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

int WINAPI GetSystemMetrics(int Index)
{
    switch (Index)
    {
        case SM_CXSCREEN: return Case->Primary.cx ? Case->Primary.cx : Desktop.right - Desktop.left;
        case SM_CYSCREEN: return Case->Primary.cy ? Case->Primary.cy : Desktop.bottom - Desktop.top;
        case SM_CXVIRTUALSCREEN: return Desktop.right - Desktop.left;
        case SM_CYVIRTUALSCREEN: return Desktop.bottom - Desktop.top;
        case SM_XVIRTUALSCREEN: return Desktop.left;
        case SM_YVIRTUALSCREEN: return Desktop.top;
    }
    return 0;
}

HBITMAP WINAPI CreateDIBSection(HDC Dc, const BITMAPINFO *Info, UINT Usage, void **Bits, HANDLE Section, DWORD Offset)
{
    HOST_CHECK(Info->bmiHeader.biWidth * -Info->bmiHeader.biHeight <= (LONG)RTL_NUMBER_OF(BackdropPixels));
    *Bits = NoSurfaces ? NULL : BackdropPixels;
    return NoSurfaces ? NULL : (HBITMAP)1;
}

LPVOID WINAPI VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD Type, DWORD Protect)
{
    HOST_CHECK(Size == sizeof(FrameBuffer));
    return FrameBuffer;
}

DWM_GPU_RESULT DwmGpuComposeEnd(void) { return DWM_GPU_COMPLETE; }
void DwmGpuComposeDirectOutput(const RECT *Output) { }

ULONG_PTR Zero(void) { return 0; }
ULONG_PTR One(void) { return 1; }
#pragma GCC diagnostic ignored "-Wattribute-alias"
#define RETURNS_ZERO(Name) HOST_ALIAS(Name, Zero)
#define RETURNS_ONE(Name) HOST_ALIAS(Name, One)

/* What the loop calls besides the functions above, which has no part in the test */
RETURNS_ZERO(DwmGpuComposeNeedsSurfacePixels); RETURNS_ZERO(DwmGpuComposePreparing); RETURNS_ZERO(DwmGpuComposeSupportsPointer);
RETURNS_ZERO(DwmSettingsUpdateRemote); RETURNS_ZERO(GetMonitorInfoW); RETURNS_ZERO(GetPixel);
RETURNS_ZERO(GetProcAddress); RETURNS_ZERO(PeekMessageW); RETURNS_ZERO(QueryPerformanceCounter);
RETURNS_ZERO(QueryPerformanceFrequency); RETURNS_ONE(DwmGpuComposeBegin); RETURNS_ONE(DwmGpuComposeReadChrome);
RETURNS_ONE(CloseHandle); RETURNS_ONE(CreateCompatibleDC); RETURNS_ONE(DeleteDC); RETURNS_ONE(DeleteObject);
RETURNS_ONE(DwmDxAcknowledgeSurface); RETURNS_ONE(DwmDxCleanupSurfaces); RETURNS_ONE(DwmDxHoldFrames);
RETURNS_ONE(DwmDxIdleFrames); RETURNS_ONE(DwmDxReleaseRedirectionMappings); RETURNS_ONE(DwmDxScanoutStopped);
RETURNS_ONE(DwmDxSweepSurfaces);
RETURNS_ONE(DwmFrameOutlineColor); RETURNS_ONE(DwmGpuComposeBlurWindow); RETURNS_ONE(DwmGpuComposeCaptureBackdrop);
RETURNS_ONE(DwmGpuComposeClientCopiesRetired); RETURNS_ONE(DwmGpuComposeCommitStableWindow);
RETURNS_ONE(DwmGpuComposeHasPointerImage); RETURNS_ONE(DwmGpuComposeOutline);
RETURNS_ONE(DwmGpuComposePrepare); RETURNS_ONE(DwmGpuComposePrepareWindow); RETURNS_ONE(DwmGpuComposeResize);
RETURNS_ONE(DwmGpuComposeScene); RETURNS_ONE(DwmGpuComposeVisualTree);
RETURNS_ONE(DwmGpuComposeWindow); RETURNS_ONE(DwmGpuComposeWindowChrome);
RETURNS_ONE(DwmGpuComposeWindowExtendedButtons); RETURNS_ONE(DwmPresentTraceFrame);
RETURNS_ONE(DwmSettingsApplyWindow); RETURNS_ONE(DwmSettingsRead); RETURNS_ONE(DwmSettingsUpdateBlurScale);
RETURNS_ONE(DwmVisualTreeAcknowledge); RETURNS_ONE(DwmVisualTreePull); RETURNS_ONE(DwmVisualTreeShutdown);
RETURNS_ONE(DwmWindowThreadCreate); RETURNS_ONE(DwmWindowThreadDestroy); RETURNS_ONE(ExtEscape);
RETURNS_ONE(GetCurrentThread); RETURNS_ONE(GetCurrentThreadId); RETURNS_ONE(GetDC); RETURNS_ONE(GetDeviceCaps);
RETURNS_ONE(GetEnvironmentVariableW); RETURNS_ONE(GetSysColor); RETURNS_ONE(GetTickCount); RETURNS_ONE(LoadLibraryW);
RETURNS_ONE(MonitorFromPoint); RETURNS_ONE(MulDiv); RETURNS_ONE(PaintDesktop); RETURNS_ONE(ReleaseDC);
RETURNS_ONE(SelectObject); RETURNS_ONE(SetThreadDescription); RETURNS_ONE(SetThreadPriority);
RETURNS_ONE(SetViewportOrgEx);

static void
Run(void)
{
    Desktop = Case->Before;
    Fetches = Starts = Attaches = Detaches = Connects = Disconnects = 0;
    StartWidth = StartHeight = 0;
    Attached = Active = Stopped = FALSE;
    DwmComposeLoop(STOP_EVENT);
    HOST_CHECK_MSG(Attaches == 1 && Detaches == 1, "%d attaches, %d detaches", Attaches, Detaches);
    HOST_CHECK_MSG(Connects == 1 && Disconnects == 1, "%d connections created, %d destroyed", Connects, Disconnects);
    HOST_CHECK(!Attached && !Active);
}

int main(void)
{
    static const START_CASE Cases[] = {
        {NoChange, {0, 0, 128, 40}, {0, 0, 128, 40}},
        {WhilePrepared, {0, 0, 128, 40}, {0, 0, 64, 48}},
        {WhilePrepared, {0, 0, 64, 40}, {0, 0, 72, 45}},
        {WhilePrepared, {0, 0, 64, 48}, {0, 0, 128, 48}},
        {WhilePrepared, {0, 0, 128, 40}, {-64, 0, 64, 40}},
        {WhileAttached, {0, 0, 128, 40}, {0, 0, 64, 48}},
        {WhileStarted, {0, 0, 128, 40}, {0, 0, 64, 48}},
        /* The second display leaves the desktop, and the first one keeps its size */
        {NoChange, {0, 0, 128, 40}, {0, 0, 128, 40}, {64, 40}},
        {WhilePrepared, {0, 0, 128, 40}, {0, 0, 64, 40}, {64, 40}},
        {WhileStarted, {0, 0, 128, 40}, {0, 0, 64, 40}, {64, 40}}};
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        const RECT *Expected;

        Case = &Cases[i];
        Expected = Case->Time == WhileStarted ? &Case->Before : &Case->After;
        Run();
        HOST_CHECK_MSG(!Stopped, "case %u: the loop never went idle", (unsigned)i);
        HOST_CHECK_MSG(StartWidth == Expected->right - Expected->left && StartHeight == Expected->bottom - Expected->top,
                       "case %u: started for %dx%d", (unsigned)i, (int)StartWidth, (int)StartHeight);
        /* Only a change during the start itself takes a second one */
        HOST_CHECK_MSG(Starts == (Case->Time == WhileStarted ? 2 : 1), "case %u: %d starts", (unsigned)i, Starts);
        HOST_CHECK(g_W == Desktop.right - Desktop.left && g_H == Desktop.bottom - Desktop.top);
        HOST_CHECK(g_originX == Desktop.left && g_originY == Desktop.top);
    }

    /* Without its surfaces the compositor does not start, and leaves the desktop to direct drawing */
    Case = &Cases[0];
    NoSurfaces = TRUE;
    Run();
    HOST_CHECK(Starts == 0 && Fetches == 0);
    return HOST_CHECK_DONE();
}
