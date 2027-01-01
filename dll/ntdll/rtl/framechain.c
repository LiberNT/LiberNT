/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stack walks along the chain of saved frame pointers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#define WALK_SKIP_MASK (0xFF << RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT)

typedef struct _FRAME_LINK
{
    struct _FRAME_LINK *Next;
    PVOID ReturnAddress;
} FRAME_LINK, *PFRAME_LINK;

C_ASSERT(sizeof(FRAME_LINK) == 2 * sizeof(PVOID));

#ifdef _MSC_VER
#define CURRENT_FRAME_LINK() ((PFRAME_LINK)((PVOID *)_AddressOfReturnAddress() - 1))
#else
#define CURRENT_FRAME_LINK() ((PFRAME_LINK)__builtin_frame_address(0))
#endif

DECLSPEC_NOINLINE
ULONG
NTAPI
RtlWalkFrameChain(
    _Out_writes_(Count - (Flags >> RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT)) PVOID *Callers,
    _In_ ULONG Count,
    _In_ ULONG Flags)
{
    const ULONG Skip = Flags >> RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT;
    const ULONG_PTR StackLow = (ULONG_PTR)NtCurrentTeb()->NtTib.StackLimit;
    const ULONG_PTR StackHigh = (ULONG_PTR)NtCurrentTeb()->NtTib.StackBase;
    ULONG Walked = 0;
    PFRAME_LINK Frame;

    if (Callers == NULL || (Flags & ~WALK_SKIP_MASK) || (sizeof(PVOID) == sizeof(ULONG64) && Skip > 0xFE))
        return 0;

    for (Frame = CURRENT_FRAME_LINK(); Walked < Count; Frame = Frame->Next)
    {
        if ((ULONG_PTR)Frame < StackLow ||
            (ULONG_PTR)Frame > StackHigh - sizeof(*Frame) ||
            (ULONG_PTR)Frame % sizeof(PVOID) != 0 ||
            Frame->ReturnAddress == NULL)
        {
            break;
        }

        if (Walked >= Skip)
            Callers[Walked - Skip] = Frame->ReturnAddress;
        Walked++;

        if (Frame->Next <= Frame)
            break;
    }
    return Walked;
}
