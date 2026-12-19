/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The size of the boot screen is answered without copying it, and the kept copy is the finished screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/inbv/inbvgop.c"
#include <hostrt.h>

static ULONG ScreenPixel = 0xA;
static int Copies;

BOOLEAN NTAPI InbvIsBootDriverInstalled(VOID)
{
    return TRUE;
}

INBV_DISPLAY_STATE NTAPI InbvGetDisplayState(VOID)
{
    return INBV_DISPLAY_STATE_OWNED;
}

BOOLEAN NTAPI InbvGetGopFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer)
{
    RtlZeroMemory(FrameBuffer, sizeof(*FrameBuffer));
    FrameBuffer->RedMask = 0x00FF0000;
    FrameBuffer->GreenMask = 0x0000FF00;
    FrameBuffer->BlueMask = 0x000000FF;
    return TRUE;
}

BOOLEAN NTAPI InbvQueryDisplayInfo(PVID_DISPLAY_INFO DisplayInfo)
{
    RtlZeroMemory(DisplayInfo, sizeof(*DisplayInfo));
    DisplayInfo->PhysicalWidth = 4;
    DisplayInfo->PhysicalHeight = 2;
    return TRUE;
}

VOID NTAPI VidScreenToBufferBlt(PUCHAR Buffer, ULONG Left, ULONG Top, ULONG Width, ULONG Height, ULONG Delta)
{
    ULONG x, y;

    Copies++;
    for (y = 0; y < Height; y++)
        for (x = 0; x < Width; x++)
            ((PULONG)(Buffer + y * Delta))[x] = ScreenPixel;
}

int main(void)
{
    ULONG Width = 0, Height = 0;
    ULONG Bits[8];
    NTSTATUS Status;

    Status = InbvQueryBootScreen(NULL, 0, &Width, &Height);
    HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL && Width == 4 && Height == 2, "the size of the boot screen was not answered");
    HOST_CHECK_MSG(Copies == 0, "asking the size read the screen");
    ScreenPixel = 0xB;
    HOST_CHECK_MSG(InbvGopCaptureScreen(), "the finished boot screen was not kept");
    HOST_CHECK_MSG(Copies == 1, "the finished boot screen was not read from the screen");
    RtlZeroMemory(Bits, sizeof(Bits));
    Width = 4;
    Height = 2;
    Status = InbvQueryBootScreen(Bits, 4 * sizeof(ULONG), &Width, &Height);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the kept boot screen was not handed out");
    HOST_CHECK_MSG(Bits[0] == 0xB && Bits[7] == 0xB, "the copy handed out is not the finished boot screen");
    HOST_CHECK_MSG(InbvQueryBootScreen(NULL, 0, &Width, &Height) == STATUS_BUFFER_TOO_SMALL && Copies == 1,
                   "asking the size again read the screen again");
    return HOST_CHECK_DONE();
}
