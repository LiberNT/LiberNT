/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Giving up the display finishes the boot screen and keeps a copy of it, outside the display lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/inbv/display.c"
#include <hostrt.h>

static int Step, LogoStopStep, StatusClearStep, CaptureStep, Captures, CaptureState = -1, LockedAtFinish;

VOID NTAPI InbvGopLogoStop(VOID)
{
    LogoStopStep = ++Step;
    LockedAtFinish |= InbvLock != 0;
}

VOID NTAPI InbvGopClearStatus(VOID)
{
    StatusClearStep = ++Step;
    LockedAtFinish |= InbvLock != 0;
}

BOOLEAN NTAPI InbvGopCaptureScreen(VOID)
{
    CaptureStep = ++Step;
    Captures++;
    CaptureState = InbvDisplayState;
    LockedAtFinish |= InbvLock != 0;
    return InbvDisplayState == INBV_DISPLAY_STATE_OWNED;
}

static VOID Reset(INBV_DISPLAY_STATE State)
{
    InbvDisplayState = State;
    Step = LogoStopStep = StatusClearStep = CaptureStep = Captures = LockedAtFinish = 0;
    CaptureState = -1;
}

int main(void)
{
    Reset(INBV_DISPLAY_STATE_OWNED);
    InbvNotifyDisplayOwnershipChange(FALSE);
    HOST_CHECK_MSG(LogoStopStep != 0, "giving up the display did not stop the boot logo");
    HOST_CHECK_MSG(StatusClearStep != 0, "giving up the display did not clear the boot status line");
    HOST_CHECK_MSG(Captures == 1, "giving up the display kept no copy of the boot screen");
    HOST_CHECK_MSG(CaptureState == INBV_DISPLAY_STATE_OWNED, "the copy was taken after the boot driver gave up the display");
    HOST_CHECK_MSG(LogoStopStep < CaptureStep && StatusClearStep < CaptureStep, "the copy does not hold the finished boot screen");
    HOST_CHECK_MSG(!LockedAtFinish, "the boot screen was finished under the display lock");
    HOST_CHECK_MSG(InbvDisplayState == INBV_DISPLAY_STATE_LOST, "the boot driver still owns the display");

    Reset(INBV_DISPLAY_STATE_LOST);
    InbvNotifyDisplayOwnershipChange(TRUE);
    HOST_CHECK_MSG(Captures == 0 && LogoStopStep == 0 && StatusClearStep == 0, "taking the display back changed the screen");
    HOST_CHECK_MSG(InbvDisplayState == INBV_DISPLAY_STATE_OWNED, "the boot driver did not get the display back");

    Reset(INBV_DISPLAY_STATE_OWNED);
    HostIrql = DISPATCH_LEVEL;
    InbvNotifyDisplayOwnershipChange(FALSE);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK_MSG(Captures == 0 && LogoStopStep == 0, "above passive level the screen was touched");
    HOST_CHECK_MSG(InbvDisplayState == INBV_DISPLAY_STATE_LOST, "above passive level the display was not given up");
    return HOST_CHECK_DONE();
}
