/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A debugger stop shows its text on a display driver's screen and has the driver put its picture back when the machine goes on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/inbv/display.c"
#include "ntos/kd/kdscreen.c"
#include <hostrt.h>

#define CELL_WIDTH 8
#define CELL_HEIGHT 16

KDP_DEBUG_MODE KdpDebugMode;
BOOLEAN KdTermSerial;
BOOLEAN KdEnteredDebugger;
ULONG KeBugCheckActive;
LIST_ENTRY KdProviders = { &KdProviders, &KdProviders };
KD_DISPATCH_TABLE DispatchTable[KdMax];

static ULONG FrameWidth, FrameHeight, OutputWidth, OutputHeight;
static ULONG DriverCalls, RestoreCalls, Fills, RegionRight, RegionBottom;

BOOLEAN NTAPI VidQueryDisplayInfo(PVID_DISPLAY_INFO DisplayInfo)
{
    RtlZeroMemory(DisplayInfo, sizeof(*DisplayInfo));
    DisplayInfo->Width = FrameWidth;
    DisplayInfo->Height = FrameHeight;
    DisplayInfo->PhysicalWidth = FrameWidth;
    DisplayInfo->PhysicalHeight = FrameHeight;
    DisplayInfo->CharacterWidth = CELL_WIDTH;
    DisplayInfo->CharacterHeight = CELL_HEIGHT;
    return TRUE;
}

BOOLEAN NTAPI VidQueryFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer)
{
    RtlZeroMemory(FrameBuffer, sizeof(*FrameBuffer));
    FrameBuffer->FrameBufferBase.QuadPart = 0x80000000;
    FrameBuffer->HorizontalResolution = FrameWidth;
    FrameBuffer->VerticalResolution = FrameHeight;
    return TRUE;
}

VOID NTAPI VidSolidColorFill(ULONG Left, ULONG Top, ULONG Right, ULONG Bottom, UCHAR Color)
{
    Fills++;
}

VOID NTAPI VidSetScrollRegion(ULONG Left, ULONG Top, ULONG Right, ULONG Bottom)
{
    HOST_CHECK_MSG(Left == 0 && Top == 0, "the console starts at %u,%u", Left, Top);
    RegionRight = Right;
    RegionBottom = Bottom;
}

NTSTATUS NTAPI VidSetDisplayWriteRoutine(PVID_DISPLAY_WRITE_ROUTINE Routine)
{
    return STATUS_SUCCESS;
}

VOID NTAPI VidResetDisplay(BOOLEAN SetMode) { }
BOOLEAN NTAPI VidUseCompactFont(VOID) { return FALSE; }
ULONG NTAPI VidSetTextColor(ULONG Color) { return Color; }
VOID NTAPI VidDisplayString(PCSTR String) { }
ULONG NTAPI KdpCopyPrintBufferTail(PCHAR Buffer, ULONG Size) { return 0; }
VOID KdpNetDisplayStatus(VOID) { }
VOID NTAPI InbvGopLogoStop(VOID) { }
VOID NTAPI InbvGopClearStatus(VOID) { }
BOOLEAN NTAPI InbvGopCaptureScreen(VOID) { return TRUE; }

static VOID NTAPI Write(PVOID Pixels, ULONG Stride, ULONG Left, ULONG Top, ULONG Width, ULONG Height)
{
}

/* What the display driver's callback does: the mode the desktop runs in is gone once this ran */
static BOOLEAN NTAPI TakeFromDriver(ULONG Columns, ULONG Rows)
{
    DriverCalls++;
    InbvSetDisplayWriteRoutine(Write, OutputWidth, OutputHeight);
    return TRUE;
}

static VOID NTAPI GiveBackToDriver(VOID)
{
    RestoreCalls++;
    HOST_CHECK_MSG(!InbvCheckDisplayOwnership(), "the driver was asked for its picture while the stop still owns the display");
}

static VOID Reset(INBV_RESET_DISPLAY_PARAMETERS Callback, ULONG Width, ULONG Height)
{
    FrameWidth = 3440;
    FrameHeight = 1440;
    OutputWidth = Width;
    OutputHeight = Height;
    InbvBootDriverInstalled = TRUE;
    InbvSetDisplayWriteRoutine(NULL, 0, 0);
    InbvResetDisplayCallback = Callback;
    InbvSetRestoreDisplayRoutine(GiveBackToDriver);
    InbvDriverDisplayTaken = FALSE;
    InbvDisplayState = INBV_DISPLAY_STATE_LOST;
    KdpScreenInitialised = KdpScreenJoinedForStop = KdpScreenStopped = FALSE;
    InitializeListHead(&KdProviders);
    KdpDebugMode.Value = 0;
    KdTermSerial = FALSE;
    KeBugCheckActive = 0;
    DriverCalls = RestoreCalls = Fills = RegionRight = RegionBottom = 0;
}

static VOID StopTakesDriverScreen(BOOLEAN Serial, BOOLEAN Net, BOOLEAN Screen, const char *Ports)
{
    BOOLEAN Acquired;
    ULONG Stop;

    Reset(TakeFromDriver, 1280, 720);
    KdTermSerial = Serial;
    KdpDebugMode.Net = Net;
    KdpDebugMode.Screen = Screen;
    for (Stop = 1; Stop <= 2; Stop++)
    {
        Fills = 0;
        Acquired = KdpScreenEnterStop(TRUE);
        HOST_CHECK_MSG(Acquired && DriverCalls == Stop, "%s: stop %u did not take the display from its driver", Ports, Stop);
        HOST_CHECK_MSG(Fills != 0 && KdpScreenCanDraw(), "%s: stop %u shows no text", Ports, Stop);
        HOST_CHECK_MSG(RegionRight == 1279 && RegionBottom == 719,
                       "%s: a 1280x720 output shows a console that ends at %u,%u", Ports, RegionRight, RegionBottom);
        KdpScreenRelease(Acquired);
        HOST_CHECK_MSG(RestoreCalls == Stop - 1, "%s: the driver was asked for its picture before the machine ran again", Ports);
        InbvRestoreDriverDisplay();
        HOST_CHECK_MSG(RestoreCalls == Stop, "%s: after stop %u the driver was asked for its picture %u times", Ports, Stop, RestoreCalls);
        InbvRestoreDriverDisplay();
        HOST_CHECK_MSG(RestoreCalls == Stop, "%s: going on without a stop asked the driver for its picture", Ports);
    }
}

int main(void)
{
    BOOLEAN Acquired;

    StopTakesDriverScreen(FALSE, TRUE, FALSE, "network");
    StopTakesDriverScreen(TRUE, FALSE, FALSE, "serial");
    StopTakesDriverScreen(FALSE, FALSE, TRUE, "screen");
    StopTakesDriverScreen(TRUE, TRUE, TRUE, "serial, network and screen");

    /* A display nobody has to be asked for is drawn on whatever the port */
    Reset(NULL, 0, 0);
    KdpDebugMode.Net = TRUE;
    Acquired = KdpScreenEnterStop(TRUE);
    HOST_CHECK_MSG(Acquired, "a stop did not show on a display without a driver to ask");
    HOST_CHECK_MSG(RegionRight == 3439 && RegionBottom == 1439,
                   "the whole 3440x1440 screen has a console that ends at %u,%u", RegionRight, RegionBottom);
    KdpScreenRelease(Acquired);
    InbvRestoreDriverDisplay();
    HOST_CHECK_MSG(RestoreCalls == 1, "text drawn over a display without a callback was left there: %u calls", RestoreCalls);

    /* A crash does not go on, so it takes the display; the driver's bug check callback ran before */
    Reset(TakeFromDriver, 1280, 720);
    KdpDebugMode.Net = TRUE;
    KeBugCheckActive = 1;
    TakeFromDriver(0, 0);
    KdpScreenEnterBugCheck(FALSE);
    HOST_CHECK_MSG(InbvCheckDisplayOwnership(), "a crash did not take the display");
    InbvRestoreDriverDisplay();
    HOST_CHECK_MSG(RestoreCalls == 0, "a crash gave the display back to the driver");
    HOST_CHECK_MSG(RegionRight == 1279 && RegionBottom == 719,
                   "a crash on a 1280x720 output shows a console that ends at %u,%u", RegionRight, RegionBottom);

    /* The boot log was on the screen already when the crash made the output smaller */
    Reset(TakeFromDriver, 1280, 720);
    InbvDisplayState = INBV_DISPLAY_STATE_OWNED;
    KdpDebugMode.Screen = TRUE;
    KdpScreenInitialised = TRUE;
    KdpScreenSetConsole(TRUE);
    KeBugCheckActive = 1;
    TakeFromDriver(0, 0);
    KdpScreenEnterBugCheck(FALSE);
    HOST_CHECK_MSG(RegionRight == 1279 && RegionBottom == 719,
                   "a crash over the boot log shows a console that ends at %u,%u", RegionRight, RegionBottom);

    /* An output larger than the frame shows all of it */
    Reset(TakeFromDriver, 3840, 2160);
    KdpScreenEnterStop(TRUE);
    HOST_CHECK_MSG(RegionRight == 3439 && RegionBottom == 1439,
                   "a larger output shows a console that ends at %u,%u", RegionRight, RegionBottom);
    return HOST_CHECK_DONE();
}
