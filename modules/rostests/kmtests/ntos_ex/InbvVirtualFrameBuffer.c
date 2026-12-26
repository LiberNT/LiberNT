/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Boot video virtual frame-buffer handoff tests
 * COPYRIGHT:       Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <libernt/arc/arc.h>

NTSTATUS
NTAPI
InbvSetVirtualFrameBuffer(
    _In_opt_ PVOID VirtualFrameBuffer);

typedef VOID (NTAPI *PDISPLAY_WRITE_ROUTINE)(
    _In_ PVOID Pixels,
    _In_ ULONG Stride,
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height);

typedef NTSTATUS (NTAPI *PINBV_SET_DISPLAY_WRITE_ROUTINE)(
    _In_opt_ PDISPLAY_WRITE_ROUTINE Routine,
    _In_ ULONG ShownWidth,
    _In_ ULONG ShownHeight);

typedef BOOLEAN (NTAPI *PINBV_GET_GOP_FRAME_BUFFER_INFO)(
    _Out_ PLOADER_PARAMETER_FRAMEBUFFER FrameBufferInfo);

BOOLEAN
NTAPI
InbvIsBootDriverInstalled(VOID);

BOOLEAN
NTAPI
InbvCheckDisplayOwnership(VOID);

VOID
NTAPI
InbvNotifyDisplayOwnershipChange(
    _In_ BOOLEAN DisplayOwned);

VOID
NTAPI
InbvSolidColorFill(
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Right,
    _In_ ULONG Bottom,
    _In_ ULONG Color);

#define FILL_FIRST 16
#define FILL_SIZE  32
#define COLOR_MASK 0x00FFFFFF

static ULONGLONG FrameBufferFirst, FrameBufferEnd;
static ULONG WriteCalls, WritesFromFrameBuffer, PixelsWritten, PixelsDifferent, FirstPixel;

static
VOID
NTAPI
RecordDisplayWrite(
    _In_ PVOID Pixels,
    _In_ ULONG Stride,
    _In_ ULONG Left,
    _In_ ULONG Top,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    ULONGLONG Address = (ULONGLONG)MmGetPhysicalAddress(Pixels).QuadPart;
    ULONG x, y;

    UNREFERENCED_PARAMETER(Left);
    UNREFERENCED_PARAMETER(Top);

    WriteCalls++;
    if (Address >= FrameBufferFirst && Address < FrameBufferEnd)
        WritesFromFrameBuffer++;

    for (y = 0; y < Height; y++)
    {
        const ULONG *Row = (const ULONG *)((PUCHAR)Pixels + (SIZE_T)y * Stride);

        for (x = 0; x < Width; x++)
        {
            if (PixelsWritten++ == 0)
                FirstPixel = Row[x] & COLOR_MASK;
            if ((Row[x] & COLOR_MASK) != FirstPixel)
                PixelsDifferent++;
        }
    }
}

static
VOID
StartRecording(VOID)
{
    WriteCalls = 0;
    WritesFromFrameBuffer = 0;
    PixelsWritten = 0;
    PixelsDifferent = 0;
    FirstPixel = 0;
}

static
VOID
TestDisplayWriteRoutine(VOID)
{
    PINBV_SET_DISPLAY_WRITE_ROUTINE pInbvSetDisplayWriteRoutine;
    PINBV_GET_GOP_FRAME_BUFFER_INFO pInbvGetGopFrameBufferInfo;
    LOADER_PARAMETER_FRAMEBUFFER Info;
    BOOLEAN Owned;
    ULONG Black, Pixels;

    pInbvSetDisplayWriteRoutine = KmtGetSystemRoutineAddress(L"InbvSetDisplayWriteRoutine");
    pInbvGetGopFrameBufferInfo = KmtGetSystemRoutineAddress(L"InbvGetGopFrameBufferInfo");
    if (skip(pInbvSetDisplayWriteRoutine && pInbvGetGopFrameBufferInfo, "No display write routine\n"))
        return;

    if (!InbvIsBootDriverInstalled() || !pInbvGetGopFrameBufferInfo(&Info) || Info.FrameBufferSize == 0)
    {
        skip(FALSE, "No boot frame buffer\n");
        return;
    }
    FrameBufferFirst = (ULONGLONG)Info.FrameBufferBase.QuadPart;
    FrameBufferEnd = FrameBufferFirst + Info.FrameBufferSize;

    Owned = InbvCheckDisplayOwnership();
    StartRecording();
    ok_eq_hex(pInbvSetDisplayWriteRoutine(RecordDisplayWrite, 0, 0), STATUS_SUCCESS);
    InbvNotifyDisplayOwnershipChange(TRUE);

    /* The first drawing call resets the display, which covers all of it */
    InbvSolidColorFill(FILL_FIRST, FILL_FIRST, FILL_FIRST, FILL_FIRST, 0);
    ok(WriteCalls != 0, "The reset did not reach the routine\n");
    ok(PixelsWritten >= Info.HorizontalResolution * Info.VerticalResolution, "Only %lu pixels were reset\n", PixelsWritten);
    ok_eq_ulong(PixelsDifferent, 0UL);
    ok_eq_ulong(WritesFromFrameBuffer, 0UL);
    Black = FirstPixel;

    StartRecording();
    InbvSolidColorFill(FILL_FIRST, FILL_FIRST, FILL_FIRST + FILL_SIZE - 1, FILL_FIRST + FILL_SIZE - 1, 15);
    Pixels = PixelsWritten;
    ok(Pixels >= FILL_SIZE * FILL_SIZE, "Only %lu pixels were filled\n", Pixels);
    ok_eq_ulong(PixelsDifferent, 0UL);
    ok(FirstPixel != Black, "The fill has the color of the reset: 0x%lx\n", FirstPixel);
    ok_eq_ulong(WritesFromFrameBuffer, 0UL);

    StartRecording();
    InbvSolidColorFill(FILL_FIRST, FILL_FIRST, FILL_FIRST + FILL_SIZE - 1, FILL_FIRST + FILL_SIZE - 1, 0);
    ok_eq_ulong(PixelsWritten, Pixels);
    ok_eq_ulong(PixelsDifferent, 0UL);
    ok_eq_hex(FirstPixel, Black);
    ok_eq_ulong(WritesFromFrameBuffer, 0UL);

    InbvNotifyDisplayOwnershipChange(Owned);
    ok_eq_hex(pInbvSetDisplayWriteRoutine(NULL, 0, 0), STATUS_SUCCESS);
}

START_TEST(InbvVirtualFrameBuffer)
{
    NTSTATUS Status;

    Status = InbvSetVirtualFrameBuffer(NULL);
    trace("InbvSetVirtualFrameBuffer(NULL) returned 0x%08lx\n", Status);
    ok_eq_hex(Status, InbvIsBootDriverInstalled() ? STATUS_SUCCESS : STATUS_NOT_IMPLEMENTED);

    TestDisplayWriteRoutine();
}
