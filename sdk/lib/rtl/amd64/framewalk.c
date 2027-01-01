/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Walking the return addresses of an x64 stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define WALK_USER_STACK 0x01
#define WALK_SKIP_SHIFT 8
#define WALK_SKIP_MASK 0xFF00
#define WALK_SKIP_LIMIT 0xFE

/* The walk needs a CONTEXT here, one in the unwinder and room for a fault on the way */
#define WALK_MINIMUM_STACK (2 * PAGE_SIZE)

/* RtlpWalkFrames and RtlWalkFrameChain, which are not reported */
#define WALK_OWN_FRAMES 2

static
DECLSPEC_NOINLINE
ULONG
RtlpWalkFrames(
    _Out_ PVOID *Callers,
    _In_ ULONG Count,
    _In_ ULONG Skip,
    _In_ BOOLEAN UserStack,
    _In_ ULONG_PTR StackHigh)
{
    const BOOLEAN KernelWalk = RtlpGetMode() == KernelMode;
    CONTEXT Context;
    UNWIND_HISTORY_TABLE History;
    PRUNTIME_FUNCTION Entry;
    ULONG64 ImageBase, EstablisherFrame, StackLow;
    PVOID HandlerData;
    volatile ULONG Found = 0;
    ULONG Own = WALK_OWN_FRAMES;

    History.Count = 0;
    History.LowAddress = 0;
    History.HighAddress = 0;
    RtlCaptureContext(&Context);

    /* This frame can be below the limit of a user stack that its caller read, it may have used the guard page */
    StackLow = Context.Rsp;

    _SEH2_TRY
    {
        while (Found < Count)
        {
            if (Context.Rsp < StackLow || Context.Rsp > StackHigh - sizeof(ULONG64) ||
                (Context.Rsp & (sizeof(ULONG64) - 1)))
            {
                break;
            }
            StackLow = Context.Rsp;

            ImageBase = 0;
            Entry = RtlLookupFunctionEntry(Context.Rip, &ImageBase, &History);
            if (Entry != NULL)
            {
                RtlVirtualUnwind(UNW_FLAG_NHANDLER,
                                 ImageBase,
                                 Context.Rip,
                                 Entry,
                                 &Context,
                                 &HandlerData,
                                 &EstablisherFrame,
                                 NULL);
            }
            else
            {
                Context.Rip = *(PULONG64)Context.Rsp;
                Context.Rsp += sizeof(ULONG64);
            }

            if (Context.Rip == 0)
                break;
            if (Own != 0 && --Own != 0)
                continue;

            if (KernelWalk && Context.Rip <= (ULONG_PTR)MI_HIGHEST_USER_ADDRESS)
            {
                /* TODO: walk the user stack below the frame that entered the kernel */
                if (UserStack)
                {
                    if (Found >= Skip)
                        Callers[Found - Skip] = (PVOID)Context.Rip;
                    Found++;
                }
                break;
            }
            if (UserStack)
                continue;

            if (Found >= Skip)
                Callers[Found - Skip] = (PVOID)Context.Rip;
            Found++;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        DPRINT1("Fault after %lu frames\n", Found);
    }
    _SEH2_END;

    return Found;
}

DECLSPEC_NOINLINE
ULONG
NTAPI
RtlWalkFrameChain(
    _Out_writes_(Count - (Flags >> WALK_SKIP_SHIFT)) PVOID *Callers,
    _In_ ULONG Count,
    _In_ ULONG Flags)
{
    ULONG_PTR StackLow, StackHigh;
    const ULONG_PTR StackPointer = (ULONG_PTR)&StackLow;
    volatile ULONG Found;

    if (Callers == NULL || Count == 0)
        return 0;
    if (RtlpGetMode() == UserMode && ((Flags & ~WALK_SKIP_MASK) || (Flags >> WALK_SKIP_SHIFT) > WALK_SKIP_LIMIT))
        return 0;

    RtlpGetStackLimits(&StackLow, &StackHigh);
    if (StackPointer < StackLow || StackPointer >= StackHigh)
    {
        if (!RtlpHandleDpcStackException((PEXCEPTION_REGISTRATION_RECORD)StackPointer,
                                         StackPointer,
                                         &StackLow,
                                         &StackHigh))
        {
            return 0;
        }
    }

    /* A walk for diagnosis must not exhaust the committed kernel stack */
    if (RtlpGetMode() == KernelMode && StackPointer - StackLow < WALK_MINIMUM_STACK)
        return 0;

    Found = RtlpWalkFrames(Callers,
                           Count,
                           Flags >> WALK_SKIP_SHIFT,
                           (Flags & WALK_USER_STACK) != 0,
                           StackHigh);
    return Found;
}
