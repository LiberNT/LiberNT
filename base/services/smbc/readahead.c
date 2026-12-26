/*
 * PROJECT:     LiberNT SMB engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read-ahead: the sequential detector and the window of prefetched chunks
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The state machine of readahead.h: no system calls and no locks; pipeline.c serializes its
 * callers. A window follows one stream of one open in chunks of Chunk bytes in offset order:
 * the slot of chunk k is k % SMBC_RA_SLOTS, so a slot is asked into again once the stream has
 * passed it (the window wraps). A request made for an earlier stream of the same window (the
 * reader seeked while chunks were on their way) is recognized by its generation and released
 * when it lands; one made for the current stream is recognized by its serial.
 */
#include <string.h>

#include "readahead.h"

#define SMBC_RA_END_OF_FILE 0xC0000011          /* SMB2_STATUS_END_OF_FILE as libsmb2 reports it */

int
SmbcRaObserve(SMBC_RA_DETECTOR *Detector, uint64_t Offset, uint32_t Length)
{
    int Contiguous = Detector->Primed && Offset == Detector->NextOffset;

    /* the run is capped so it cannot wrap; the rule reads it as "at least SMBC_RA_RUN" */
    Detector->Run = Contiguous ? Detector->Run + 1 : 1;
    if (Detector->Run > SMBC_RA_RUN)
        Detector->Run = SMBC_RA_RUN;
    Detector->Streaming = Detector->Run >= SMBC_RA_RUN;
    Detector->NextOffset = Offset + Length;
    Detector->Primed = 1;
    return Contiguous;
}

void
SmbcRaWindowInit(SMBC_RA_WINDOW *Window)
{
    uint8_t *Buffers[SMBC_RA_SLOTS];
    size_t i;

    for (i = 0; i < SMBC_RA_SLOTS; i++)
        Buffers[i] = Window->Slots[i].Buffer;
    memset(Window, 0, sizeof(*Window));
    for (i = 0; i < SMBC_RA_SLOTS; i++)
        Window->Slots[i].Buffer = Buffers[i];
    Window->EofOffset = UINT64_MAX;
    Window->Chunk = SMBC_RA_MAX_CHUNK;
}

void
SmbcRaWindowArm(SMBC_RA_WINDOW *Window, uint64_t OpenId, uint32_t Chunk, uint64_t Offset)
{
    size_t i;

    Window->OpenId = OpenId;
    Window->Chunk = Chunk;
    Window->ChunkIndex = Offset / Chunk;
    Window->EofOffset = UINT64_MAX;
    Window->BytesServed = 0;
    Window->BytesRead = 0;
    Window->Hits = 0;
    Window->Misses = 0;
    Window->MaxInFlight = 0;
    Window->Chunks = 0;
    Window->Ended = 0;
    Window->Failed = 0;
    Window->Generation++;
    for (i = 0; i < SMBC_RA_SLOTS; i++)
        if (Window->Slots[i].State != SMBC_RA_SLOT_IN_FLIGHT)
            Window->Slots[i].State = SMBC_RA_SLOT_EMPTY;
}

void
SmbcRaWindowReset(SMBC_RA_WINDOW *Window)
{
    size_t i;

    Window->Generation++;
    Window->Ended = 0;
    Window->Failed = 0;
    for (i = 0; i < SMBC_RA_SLOTS; i++)
        if (Window->Slots[i].State != SMBC_RA_SLOT_IN_FLIGHT)
            Window->Slots[i].State = SMBC_RA_SLOT_EMPTY;
}

int
SmbcRaWindowNext(SMBC_RA_WINDOW *Window, SMBC_RA_SLOT **Slot, uint64_t *Offset, uint32_t *Length)
{
    SMBC_RA_SLOT *S;

    if (Window->Failed || Window->Ended || Window->InFlight >= SMBC_RA_SLOTS)
        return 0;
    S = &Window->Slots[Window->ChunkIndex % SMBC_RA_SLOTS];
    if (S->State != SMBC_RA_SLOT_EMPTY)
        return 0;
    *Offset = Window->ChunkIndex * Window->Chunk;
    *Length = Window->Chunk;
    S->Offset = *Offset;
    S->Requested = *Length;
    S->DataLength = 0;
    S->Serial++;
    S->Generation = Window->Generation;
    S->State = SMBC_RA_SLOT_IN_FLIGHT;
    Window->InFlight++;
    if (Window->InFlight > Window->MaxInFlight)
        Window->MaxInFlight = Window->InFlight;
    Window->ChunkIndex++;
    *Slot = S;
    return 1;
}

void
SmbcRaWindowUnissued(SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot)
{
    if (Slot->State != SMBC_RA_SLOT_IN_FLIGHT)
        return;
    Slot->State = SMBC_RA_SLOT_EMPTY;
    Window->InFlight--;
    Window->Failed = 1;
}

void
SmbcRaWindowDone(SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot, uint32_t Serial,
                 int Status, uint32_t DataLength)
{
    if (Slot->State != SMBC_RA_SLOT_IN_FLIGHT || Slot->Serial != Serial)
        return; /* the slot holds a later request: this answer is of one the slot no longer knows */
    Window->InFlight--;
    if (Status == 0)
    {
        if (DataLength > Slot->Requested)
            DataLength = Slot->Requested;
        Slot->DataLength = DataLength;
        Slot->State = SMBC_RA_SLOT_DONE;
        Window->Chunks++;
        Window->BytesRead += DataLength;
    }
    else if ((uint32_t)Status == SMBC_RA_END_OF_FILE)
    {
        /* a read at or past the end of the file: the server says so for the whole chunk */
        Slot->DataLength = 0;
        Slot->State = SMBC_RA_SLOT_DONE;
        Window->Ended = 1;
        if (Slot->Offset < Window->EofOffset)
            Window->EofOffset = Slot->Offset;
    }
    else
        Slot->State = SMBC_RA_SLOT_FAILED;
    if (Slot->Generation != Window->Generation)
        Slot->State = SMBC_RA_SLOT_EMPTY; /* it was asked for a stream that is over */
}

void
SmbcRaWindowRelease(SMBC_RA_WINDOW *Window, uint64_t Before)
{
    size_t i;

    for (i = 0; i < SMBC_RA_SLOTS; i++)
    {
        SMBC_RA_SLOT *S = &Window->Slots[i];

        if (S->State == SMBC_RA_SLOT_DONE && S->Offset + S->DataLength <= Before)
            S->State = SMBC_RA_SLOT_EMPTY;
        else if (S->State == SMBC_RA_SLOT_FAILED && S->Offset + S->Requested <= Before)
            S->State = SMBC_RA_SLOT_EMPTY;
    }
}

/* how far [Offset, End) is answered by the chunks in the window; *InFlight is set when the
 * first chunk the answer lacks has been asked of the server */
static uint64_t
SmbcRaWindowWalk(SMBC_RA_WINDOW *Window, uint64_t Offset, uint64_t End, int *InFlight)
{
    size_t i;

    *InFlight = 0;
    while (Offset < End)
    {
        int Found = 0;

        for (i = 0; i < SMBC_RA_SLOTS; i++)
        {
            SMBC_RA_SLOT *S = &Window->Slots[i];

            if (S->State == SMBC_RA_SLOT_DONE && S->Offset <= Offset &&
                Offset < S->Offset + S->DataLength)
            {
                Offset = S->Offset + S->DataLength;
                Found = 1;
                break;
            }
        }
        if (Found)
            continue;
        for (i = 0; i < SMBC_RA_SLOTS; i++)
        {
            SMBC_RA_SLOT *S = &Window->Slots[i];

            if (S->State == SMBC_RA_SLOT_IN_FLIGHT && S->Offset <= Offset &&
                Offset < S->Offset + S->Requested)
            {
                *InFlight = 1;
                break;
            }
        }
        break;
    }
    return Offset;
}

static uint64_t
SmbcRaWindowEnd(SMBC_RA_WINDOW *Window, uint64_t Offset, uint32_t Length)
{
    uint64_t End = Offset + Length;

    if (Offset >= Window->EofOffset)
        return Offset; /* at or past the end of the file: an empty read */
    if (End > Window->EofOffset)
        End = Window->EofOffset;
    return End;
}

/* the ask came back smaller than wanted: the library's maximum for this session. Every ask is cut
 * the same way and the cut divides the chunk, so the chunks on their way stay where they are and
 * the stream goes on in pieces of the smaller size. A cut that does not divide the chunk cannot
 * keep the grid: no more is asked until the window is armed again */
static void
SmbcRaWindowCut(SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot, uint32_t Asked)
{
    if (Asked == 0 || Window->Chunk % Asked != 0)
    {
        Window->Failed = 1;
        return;
    }
    Window->Chunk = Asked;
    Window->ChunkIndex = Slot->Offset / Asked + 1;
}

void
SmbcRaWindowFill(SMBC_RA_WINDOW *Window, uint64_t Before, SMBC_RA_ISSUE Issue, void *Context)
{
    SmbcRaWindowRelease(Window, Before);
    for (;;)
    {
        SMBC_RA_SLOT *Slot;
        uint64_t Offset;
        uint32_t Length, Asked;

        if (!SmbcRaWindowNext(Window, &Slot, &Offset, &Length))
            return;
        Asked = Issue(Context, Window, Slot, Offset, Length, Slot->Buffer);
        if (Asked == 0)
        {
            SmbcRaWindowUnissued(Window, Slot);
            return;
        }
        Slot->Requested = Asked;
        if (Asked != Length)
            SmbcRaWindowCut(Window, Slot, Asked);
    }
}

int
SmbcRaWindowCovered(SMBC_RA_WINDOW *Window, uint64_t Offset, uint32_t Length, int *InFlight)
{
    uint64_t End = SmbcRaWindowEnd(Window, Offset, Length);

    return SmbcRaWindowWalk(Window, Offset, End, InFlight) >= End;
}

int
SmbcRaWindowAnswer(SMBC_RA_WINDOW *Window, uint64_t Offset, uint32_t Length,
                   uint8_t *Out, uint32_t *Served, int *InFlight)
{
    uint64_t End, Pos = Offset;
    size_t i;

    *Served = 0;
    if (!SmbcRaWindowCovered(Window, Offset, Length, InFlight))
        return 0;
    End = SmbcRaWindowEnd(Window, Offset, Length);
    while (Pos < End)
    {
        for (i = 0; i < SMBC_RA_SLOTS; i++)
        {
            SMBC_RA_SLOT *S = &Window->Slots[i];
            uint64_t Until;

            if (S->State != SMBC_RA_SLOT_DONE || !(S->Offset <= Pos && Pos < S->Offset + S->DataLength))
                continue;
            Until = S->Offset + S->DataLength;
            if (Until > End)
                Until = End;
            memcpy(Out + (Pos - Offset), S->Buffer + (Pos - S->Offset), (size_t)(Until - Pos));
            Pos = Until;
            break;
        }
    }
    *Served = (uint32_t)(Pos - Offset);
    Window->BytesServed += *Served;
    return 1;
}
