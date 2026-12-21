/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only one memory display is ever started, and never next to a boot video driver
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ntos/inbv/display.c"
#include <hostrt.h>

static ULONG VideoStarts;
static BOOLEAN StartAgainInside;
static NTSTATUS InsideStatus;

BOOLEAN NTAPI VidInitializeMemory(ULONG Width, ULONG Height)
{
    VideoStarts++;
    if (StartAgainInside)
    {
        StartAgainInside = FALSE;
        InsideStatus = InbvStartMemoryDisplay(Width, Height);
    }
    return TRUE;
}

BOOLEAN NTAPI VidQueryFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer)
{
    return FALSE;
}

NTSTATUS NTAPI VidSetDisplayWriteRoutine(PVID_DISPLAY_WRITE_ROUTINE Routine)
{
    return STATUS_SUCCESS;
}

int main(void)
{
    NTSTATUS Status;

    InbvBootDriverInstalled = TRUE;
    Status = InbvStartMemoryDisplay(1024, 768);
    HOST_CHECK_MSG(Status == STATUS_ALREADY_INITIALIZED && VideoStarts == 0,
                   "a memory display was started over a boot video driver: 0x%08x, %u starts", Status, VideoStarts);
    InbvBootDriverInstalled = FALSE;

    Status = InbvStartMemoryDisplay(1024, 0);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER && VideoStarts == 0, "a memory display without rows was started: 0x%08x", Status);

    StartAgainInside = TRUE;
    Status = InbvStartMemoryDisplay(1024, 768);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the first memory display failed: 0x%08x", Status);
    HOST_CHECK_MSG(InsideStatus == STATUS_ALREADY_INITIALIZED,
                   "a memory display started while the first was starting returned 0x%08x", InsideStatus);
    HOST_CHECK_MSG(VideoStarts == 1, "the boot video driver started %u memory displays", VideoStarts);
    HOST_CHECK_MSG(InbvIsBootDriverInstalled() && InbvDisplayStringEnabled, "the memory display shows no text");
    return HOST_CHECK_DONE();
}
