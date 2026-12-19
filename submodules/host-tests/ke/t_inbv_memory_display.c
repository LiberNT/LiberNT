/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Without a firmware screen, the boot video driver can still start on memory for a display driver to show
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ntos/inbv/display.c"
#include <hostrt.h>

static BOOLEAN VideoInitializes = TRUE;
static ULONG VideoStarts, VideoWidth, VideoHeight;
static PVID_DISPLAY_WRITE_ROUTINE VideoWriteRoutine;

BOOLEAN NTAPI VidInitializeMemory(ULONG Width, ULONG Height)
{
    VideoStarts++;
    VideoWidth = Width;
    VideoHeight = Height;
    return VideoInitializes;
}

BOOLEAN NTAPI VidQueryFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer)
{
    return FALSE;
}

NTSTATUS NTAPI VidSetDisplayWriteRoutine(PVID_DISPLAY_WRITE_ROUTINE Routine)
{
    VideoWriteRoutine = Routine;
    return STATUS_SUCCESS;
}

static VOID NTAPI Write(PVOID Pixels, ULONG Stride, ULONG Left, ULONG Top, ULONG Width, ULONG Height)
{
}

int main(void)
{
    LOADER_PARAMETER_FRAMEBUFFER FrameBuffer;
    NTSTATUS Status;

    HOST_CHECK_MSG(InbvSetDisplayWriteRoutine(Write) == STATUS_DEVICE_NOT_READY, "a write routine was taken with no boot video driver");

    Status = InbvStartMemoryDisplay(0, 768);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER && VideoStarts == 0, "an empty memory display was started: 0x%08x", Status);

    VideoInitializes = FALSE;
    Status = InbvStartMemoryDisplay(1024, 768);
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL, "a failed memory display was reported as 0x%08x", Status);
    HOST_CHECK_MSG(!InbvIsBootDriverInstalled(), "a failed memory display counts as a boot video driver");

    VideoInitializes = TRUE;
    VideoStarts = 0;
    Status = InbvStartMemoryDisplay(1024, 768);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the memory display did not start after a failure: 0x%08x", Status);
    HOST_CHECK_MSG(VideoStarts == 1 && VideoWidth == 1024 && VideoHeight == 768,
                   "the boot video driver started %u times at %ux%u", VideoStarts, VideoWidth, VideoHeight);
    HOST_CHECK_MSG(InbvIsBootDriverInstalled(), "the memory display is not a boot video driver");
    HOST_CHECK_MSG(!InbvCheckDisplayOwnership(), "the memory display took the screen from the display driver");
    HOST_CHECK_MSG(!InbvGetGopFrameBufferInfo(&FrameBuffer), "the memory display passes for a firmware screen");

    Status = InbvStartMemoryDisplay(1024, 768);
    HOST_CHECK_MSG(Status == STATUS_ALREADY_INITIALIZED && VideoStarts == 1, "a second memory display was started: 0x%08x", Status);

    HOST_CHECK_MSG(InbvSetDisplayWriteRoutine(Write) == STATUS_SUCCESS && VideoWriteRoutine == Write,
                   "the memory display takes no write routine");
    return HOST_CHECK_DONE();
}
