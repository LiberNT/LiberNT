/*
 * PROJECT:     LiberNT USB Audio Class 1 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps the frames of a program until the device has taken them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio.h"

/* Stands in the context of a clone; a clone that nobody lists any more belongs to whoever took it off */
typedef struct _HELD_FRAME
{
    LIST_ENTRY Entry;
    PKSSTREAM_POINTER Clone;
    PKSPIN_LOCK Lock;
} HELD_FRAME, *PHELD_FRAME;

static
VOID
NTAPI
FrameCancelled(
    _In_ PKSSTREAM_POINTER Pointer)
{
    PHELD_FRAME Frame = Pointer->Context;
    BOOLEAN Listed;
    KIRQL OldIrql;

    /* The request of a frame can be cancelled before the frame is in a list */
    if (Frame->Lock == NULL)
        return;
    KeAcquireSpinLock(Frame->Lock, &OldIrql);
    Listed = !IsListEmpty(&Frame->Entry);
    if (Listed)
    {
        RemoveEntryList(&Frame->Entry);
        InitializeListHead(&Frame->Entry);
    }
    KeReleaseSpinLock(Frame->Lock, OldIrql);
    if (Listed)
        KsStreamPointerDelete(Pointer);
}

VOID
HoldFrame(
    _Inout_ PLIST_ENTRY Frames,
    _In_ PKSPIN_LOCK Lock,
    _In_ PKSSTREAM_POINTER Pointer)
{
    PKSSTREAM_POINTER Clone;
    PHELD_FRAME Frame;
    KIRQL OldIrql;

    /* Without memory the frame goes back to the program a little early */
    if (!NT_SUCCESS(KsStreamPointerClone(Pointer, FrameCancelled, sizeof(*Frame), &Clone)))
        return;

    /* The clone is locked like its original, and so its request cannot be cancelled before it is in the list */
    Frame = Clone->Context;
    Frame->Clone = Clone;
    KeAcquireSpinLock(Lock, &OldIrql);
    Frame->Lock = Lock;
    InsertTailList(Frames, &Frame->Entry);
    KeReleaseSpinLock(Lock, OldIrql);
    KsStreamPointerUnlock(Clone, FALSE);
}

VOID
ReleaseFrames(
    _Inout_ PLIST_ENTRY Frames,
    _In_ PKSPIN_LOCK Lock)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    /* Each frame leaves the list under the lock, because its request may be cancelled at any time */
    for (;;)
    {
        KeAcquireSpinLock(Lock, &OldIrql);
        Entry = IsListEmpty(Frames) ? NULL : RemoveHeadList(Frames);
        if (Entry != NULL)
            InitializeListHead(Entry);
        KeReleaseSpinLock(Lock, OldIrql);
        if (Entry == NULL)
            return;
        KsStreamPointerDelete(CONTAINING_RECORD(Entry, HELD_FRAME, Entry)->Clone);
    }
}

VOID
RefuseFrames(
    _In_ PKSPIN Pin,
    _In_ NTSTATUS Status)
{
    PKSSTREAM_POINTER Pointer = KsPinGetLeadingEdgeStreamPointer(Pin, KSSTREAM_POINTER_STATE_LOCKED);

    while (Pointer != NULL)
    {
        KsStreamPointerSetStatusCode(Pointer, Status);
        if (!NT_SUCCESS(KsStreamPointerAdvance(Pointer)))
            break;
    }
}
