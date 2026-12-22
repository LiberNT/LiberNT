/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Without a firmware screen, the boot video driver can still start on memory for a display driver to show
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ntos/inbv/display.c"
#include <hostrt.h>

static NTSTATUS VideoStatus = STATUS_SUCCESS;
static ULONG VideoStarts;
static PVOID VideoSurface;
static PVID_DISPLAY_WRITE_ROUTINE VideoWriteRoutine;

NTSTATUS NTAPI VidSetVirtualFrameBuffer(PVOID Buffer)
{
    VideoStarts++;
    VideoSurface = Buffer;
    return VideoStatus;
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
    static UCHAR Buffer[VID_MEMORY_DISPLAY_SIZE], OtherBuffer[VID_MEMORY_DISPLAY_SIZE];
    INBV_VIRTUAL_FRAME_BUFFER Surface = { Buffer, sizeof(Buffer) };
    INBV_VIRTUAL_FRAME_BUFFER Other = { OtherBuffer, sizeof(OtherBuffer) };
    INBV_VIRTUAL_FRAME_BUFFER Small = { Buffer, sizeof(Buffer) - 1 };
    INBV_VIRTUAL_FRAME_BUFFER Empty = { NULL, sizeof(Buffer) };
    LOADER_PARAMETER_FRAMEBUFFER FrameBuffer;
    NTSTATUS Status;

    HOST_CHECK_MSG(InbvSetDisplayWriteRoutine(Write, 0, 0) == STATUS_DEVICE_NOT_READY, "a write routine was taken with no boot video driver");

    Status = InbvSetVirtualFrameBuffer(NULL);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_READY && VideoStarts == 0, "no surface started a memory display: 0x%08x", Status);
    Status = InbvSetVirtualFrameBuffer(&Empty);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER && VideoStarts == 0, "an empty surface started a memory display: 0x%08x", Status);
    Status = InbvSetVirtualFrameBuffer(&Small);
    HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL && VideoStarts == 0, "a small surface started a memory display: 0x%08x", Status);

    InbvGopFrameBufferValid = TRUE;
    Status = InbvSetVirtualFrameBuffer(&Surface);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_READY && VideoStarts == 0, "a memory display replaced a firmware screen: 0x%08x", Status);
    InbvGopFrameBufferValid = FALSE;

    VideoStatus = STATUS_UNSUCCESSFUL;
    Status = InbvSetVirtualFrameBuffer(&Surface);
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL, "a failed memory display was reported as 0x%08x", Status);
    HOST_CHECK_MSG(!InbvIsBootDriverInstalled(), "a failed memory display counts as a boot video driver");

    VideoStatus = STATUS_SUCCESS;
    VideoStarts = 0;
    Status = InbvSetVirtualFrameBuffer(&Surface);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the memory display did not start after a failure: 0x%08x", Status);
    HOST_CHECK_MSG(VideoStarts == 1 && VideoSurface == Buffer, "the boot video driver started %u times", VideoStarts);
    HOST_CHECK_MSG(InbvIsBootDriverInstalled(), "the memory display is not a boot video driver");
    HOST_CHECK_MSG(!InbvCheckDisplayOwnership(), "the memory display took the screen from the display driver");
    HOST_CHECK_MSG(!InbvGetGopFrameBufferInfo(&FrameBuffer), "the memory display passes for a firmware screen");
    HOST_CHECK_MSG(InbvSetDisplayWriteRoutine(Write, 0, 0) == STATUS_SUCCESS && VideoWriteRoutine == Write,
                   "the memory display takes no write routine");

    Status = InbvSetVirtualFrameBuffer(&Other);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && VideoStarts == 2 && VideoSurface == OtherBuffer,
                   "a running boot video driver did not take another frame buffer: 0x%08x", Status);
    return HOST_CHECK_DONE();
}
