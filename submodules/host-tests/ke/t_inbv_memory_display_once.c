/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only one memory display is ever started
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ntos/inbv/display.c"
#include <hostrt.h>

static ULONG VideoStarts;
static BOOLEAN StartAgainInside;
static NTSTATUS InsideStatus;

static UCHAR Buffer[VID_MEMORY_DISPLAY_SIZE];
static INBV_VIRTUAL_FRAME_BUFFER Surface = { Buffer, sizeof(Buffer) };

NTSTATUS NTAPI VidSetVirtualFrameBuffer(PVOID VirtualFrameBuffer)
{
    VideoStarts++;
    if (StartAgainInside)
    {
        StartAgainInside = FALSE;
        InsideStatus = InbvSetVirtualFrameBuffer(&Surface);
    }
    return STATUS_SUCCESS;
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

    StartAgainInside = TRUE;
    Status = InbvSetVirtualFrameBuffer(&Surface);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the first memory display failed: 0x%08x", Status);
    HOST_CHECK_MSG(InsideStatus == STATUS_ALREADY_INITIALIZED,
                   "a memory display started while the first was starting returned 0x%08x", InsideStatus);
    HOST_CHECK_MSG(VideoStarts == 1, "the boot video driver started %u memory displays", VideoStarts);
    HOST_CHECK_MSG(InbvIsBootDriverInstalled() && InbvDisplayStringEnabled, "the memory display shows no text");
    return HOST_CHECK_DONE();
}
