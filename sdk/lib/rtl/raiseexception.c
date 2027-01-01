/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Raising exceptions and capturing stack back traces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define MAXIMUM_SKIPPED_FRAMES (sizeof(PVOID) == sizeof(ULONG64) ? 0xFE : 0xFF)

#ifndef RTLP_RAISE_STATUS_FLAGS
#define RTLP_RAISE_STATUS_FLAGS (EXCEPTION_NONCONTINUABLE | EXCEPTION_SOFTWARE_ORIGINATE)
#endif

#ifndef RTLP_RAISE_STATUS_ADDRESS
#define RTLP_RAISE_STATUS_ADDRESS(Context) _ReturnAddress()
#endif

static
DECLSPEC_NORETURN
VOID
RtlpGiveUpRaise(
    _In_ NTSTATUS Status)
{
    RtlRaiseStatus(Status);
    for (;;)
        YieldProcessor();
}

static
NTSTATUS
RtlpDispatchRaisedException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT Context)
{
    if (RtlpCheckForActiveDebugger())
        return ZwRaiseException(ExceptionRecord, Context, TRUE);

    if (!RtlDispatchException(ExceptionRecord, Context))
        return ZwRaiseException(ExceptionRecord, Context, FALSE);

#ifdef RTLP_RAISE_USES_RESTORE_CONTEXT
    RtlRestoreContext(Context, NULL);
    return STATUS_INVALID_PARAMETER;
#else
    return ZwContinue(Context, FALSE);
#endif
}

#ifdef RTLP_RAISE_EXCEPTION_NEEDS_CALLER_CONTEXT
VOID
NTAPI
RtlRaiseException(
    _In_ PEXCEPTION_RECORD ExceptionRecord)
{
    CONTEXT Context;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlCaptureContext(&Context);
    RtlpStepContextToCaller(&Context);
    Context.ContextFlags = RTLP_RAISE_CONTEXT_FLAGS;

    ExceptionRecord->ExceptionAddress = _ReturnAddress();
    ExceptionRecord->ExceptionFlags |= EXCEPTION_SOFTWARE_ORIGINATE;
    RtlpGiveUpRaise(RtlpDispatchRaisedException(ExceptionRecord, &Context));
}
#endif

VOID
NTAPI
RtlRaiseStatus(
    _In_ NTSTATUS Status)
{
    EXCEPTION_RECORD ExceptionRecord;
    CONTEXT Context;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlCaptureContext(&Context);
#ifdef RTLP_RAISE_STATUS_NEEDS_CALLER_CONTEXT
    RtlpStepContextToCaller(&Context);
#endif
    Context.ContextFlags = CONTEXT_FULL;

    RtlZeroMemory(&ExceptionRecord, sizeof(ExceptionRecord));
    ExceptionRecord.ExceptionCode = Status;
    ExceptionRecord.ExceptionFlags = RTLP_RAISE_STATUS_FLAGS;
    ExceptionRecord.ExceptionAddress = RTLP_RAISE_STATUS_ADDRESS(&Context);
    RtlpGiveUpRaise(RtlpDispatchRaisedException(&ExceptionRecord, &Context));
}

/* These run in the frame of their caller, which they count among the frames to skip */
#ifdef RTLP_FRAME_WALK_COUNTS_SKIPPED_FRAMES
FORCEINLINE
ULONG
RtlpCaptureFrames(
    _In_ ULONG FramesToSkip,
    _In_ ULONG FramesToCapture,
    _Out_writes_(FramesToCapture) PVOID *Frames)
{
    const ULONG Skip = FramesToSkip + 1;
    ULONG Captured;

    FramesToCapture = min(FramesToCapture, MAXUSHORT);
    Captured = RtlWalkFrameChain(Frames,
                                 Skip + FramesToCapture,
                                 Skip << RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT);
    return Captured > Skip ? Captured - Skip : 0;
}
#else
FORCEINLINE
ULONG
RtlpCaptureFrames(
    _In_ ULONG FramesToSkip,
    _In_ ULONG FramesToCapture,
    _Out_writes_(FramesToCapture) PVOID *Frames)
{
    const ULONG Skip = FramesToSkip + 1;
    PVOID Walked[128];
    ULONG Captured;

    if (Skip >= RTL_NUMBER_OF(Walked))
        return 0;
    FramesToCapture = min(FramesToCapture, RTL_NUMBER_OF(Walked) - Skip);
    Captured = RtlWalkFrameChain(Walked, Skip + FramesToCapture, 0);
    if (Captured <= Skip)
        return 0;
    RtlCopyMemory(Frames, &Walked[Skip], (Captured - Skip) * sizeof(PVOID));
    return Captured - Skip;
}
#endif

DECLSPEC_NOINLINE
USHORT
NTAPI
RtlCaptureStackBackTrace(
    _In_ ULONG FramesToSkip,
    _In_ ULONG FramesToCapture,
    _Out_writes_to_(FramesToCapture, return) PVOID *BackTrace,
    _Out_opt_ PULONG BackTraceHash)
{
    ULONG Captured, Index, Hash = 0;

    if (FramesToSkip >= MAXIMUM_SKIPPED_FRAMES || FramesToCapture == 0 || BackTrace == NULL)
        return 0;

    Captured = RtlpCaptureFrames(FramesToSkip, FramesToCapture, BackTrace);
    ASSERT(Captured <= FramesToCapture);
    ASSERT(Captured <= MAXUSHORT);
    if (Captured == 0)
        return 0;

    for (Index = 0; Index < Captured; Index++)
        Hash += PtrToUlong(BackTrace[Index]);
    if (BackTraceHash != NULL)
        *BackTraceHash = Hash;
    return (USHORT)Captured;
}
