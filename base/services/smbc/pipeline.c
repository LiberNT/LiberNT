/*
 * PROJECT:     LiberNT SMB engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Read-ahead pipeline: the window's chunks on the wire and the READ hook
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * readahead.c decides what to ask and what to answer; this file asks the server through the
 * session's libsmb2 context and drives the completions. There is no pipeline thread: a context
 * serves one thread at a time under Session->Lock, and that thread is every READ upcall through
 * the hook below and every other command through the engine's own loop, so chunks land in
 * between whoever holds the lock. Each hook call drains what arrived, asks what the window
 * wants, flushes it, and answers the upcall from the window when it can; an upcall whose chunk
 * is on its way waits SMBC_RA_WAIT_MS for it once, then goes the plain way.
 *
 * At most SMBC_RA_MAX_FILES opens have a window, the least recently used one evicted. A window
 * whose chunks are still on their way keeps them and their landing buffers until they land
 * (readahead.c knows them by their generation), so a buffer is never freed or reused under a
 * request; only chunks of a context that is gone for good are let go, their buffers left to the
 * answer that never comes. Lock order: Session->Lock, then g_PipelineLock, never the reverse.
 */
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* winioctl.h (through windows.h) defines these two as well, with the same values */
#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>

#include "smbc.h"
#include "readahead.h"
#include "pipeline.h"

#define SMBC_PIPE_IDLE_MS   2000     /* a stream silent this long is over; the next read is a new transfer */
#define SMBC_PIPE_STALE_MS  60000    /* chunks of another context, unlanded this long, never land */

typedef struct _SMBC_PIPE SMBC_PIPE;

typedef struct _SMBC_PIPE_REQUEST {  /* a chunk on the wire: the callback's private data */
    SMBC_PIPE *Pipe;
    SMBC_RA_SLOT *Slot;
    uint32_t Serial;
} SMBC_PIPE_REQUEST;

typedef struct _SMBC_PIPE {
    SMBC_RA_WINDOW Window;
    SMBC_PIPE_REQUEST Requests[SMBC_RA_SLOTS];   /* the request of slot k, for its whole life */
    uint8_t *Orphans[SMBC_RA_SLOTS];              /* buffers let go to answers that never come */
    uint32_t OrphanSerials[SMBC_RA_SLOTS];
    struct smb2_context *Ctx;        /* the context the window's chunks go through */
    ULONGLONG SessionId;
    UINT32 TreeId;
    UCHAR FileId[16];
    ULONG LastTick;
    ULONG NoMemoryTick;               /* when a landing buffer could not be allocated */
    ULONG Completions;                /* chunks that landed in this window, ever: the wait's wake-up signal */
    ULONG MaxChunk;                  /* the server's maximum read as seen: never more than this is asked */
    BOOLEAN Armed;                   /* the window follows the stream */
    BOOLEAN Logged;                  /* the transfer's line was written */
    BOOLEAN NoMemory;                /* a landing buffer could not be allocated: no window until idle */
    BOOLEAN InUse;
} SMBC_PIPE;

static SMBC_PIPE g_Pipes[SMBC_RA_MAX_FILES];
static CRITICAL_SECTION g_PipelineLock;
static volatile LONG g_PipelineLockState;        /* 0: not made, 1: being made, 2: ready */

static VOID
PipeLockInit(VOID)
{
    ULONG i;

    if (InterlockedCompareExchange(&g_PipelineLockState, 2, 2) == 2)
        return;
    if (InterlockedCompareExchange(&g_PipelineLockState, 1, 0) == 0)
    {
        InitializeCriticalSection(&g_PipelineLock);
        for (i = 0; i < SMBC_RA_MAX_FILES; i++)
            SmbcRaWindowInit(&g_Pipes[i].Window);
        InterlockedExchange(&g_PipelineLockState, 2);
        return;
    }
    while (InterlockedCompareExchange(&g_PipelineLockState, 2, 2) != 2)
        Sleep(0);
}

/* the transfer's line: what the window did since the stream was armed */
static VOID
PipeLogTransfer(SMBC_PIPE *Pipe, const char *How)
{
    DWORD Elapsed = Pipe->Window.LastTick - Pipe->Window.StartTick;
    ULONGLONG MiB100, Rate100;

    Pipe->Logged = TRUE;
    if (Pipe->Window.Hits + Pipe->Window.Misses == 0 && Pipe->Window.BytesRead == 0)
        return; /* nothing happened worth a line */
    if (Elapsed == 0)
        Elapsed = 1;
    MiB100 = Pipe->Window.BytesServed * 100 / SMBC_RA_MAX_CHUNK;
    Rate100 = MiB100 * 1000 / Elapsed;
    SmbcLog("smbc: readahead handle %I64u %s: %I64u bytes from the window, %lu upcalls the plain way, "
            "%lu ms, %lu.%02lu MB/s, %lu chunks (%I64u bytes) answered, max %lu in flight, hits %lu\n",
            Pipe->Window.OpenId, How, Pipe->Window.BytesServed, (ULONG)Pipe->Window.Misses, Elapsed,
            (ULONG)(Rate100 / 100), (ULONG)(Rate100 % 100), (ULONG)Pipe->Window.Chunks, Pipe->Window.BytesRead,
            (ULONG)Pipe->Window.MaxInFlight, (ULONG)Pipe->Window.Hits);
}

/* the window lets go of its open: chunks on their way stay marked until they land, and the
 * generation keeps counting so they are never taken for the next open's chunks */
static VOID
PipeClear(SMBC_PIPE *Pipe)
{
    SMBC_RA_SLOT Saved[SMBC_RA_SLOTS];
    ULONG i, InFlight = 0;
    uint32_t Generation = Pipe->Window.Generation;

    for (i = 0; i < SMBC_RA_SLOTS; i++)
        Saved[i] = Pipe->Window.Slots[i];
    SmbcRaWindowInit(&Pipe->Window);
    Pipe->Window.Generation = Generation;
    for (i = 0; i < SMBC_RA_SLOTS; i++)
        if (Saved[i].State == SMBC_RA_SLOT_IN_FLIGHT)
        {
            Pipe->Window.Slots[i] = Saved[i];
            InFlight++;
        }
        else if (Saved[i].Buffer != NULL)
        {
            VirtualFree(Saved[i].Buffer, 0, MEM_RELEASE);
            Pipe->Window.Slots[i].Buffer = NULL;
        }
    Pipe->Window.InFlight = InFlight;
    Pipe->Ctx = NULL;
    Pipe->SessionId = 0;
    Pipe->MaxChunk = SMBC_RA_MAX_CHUNK;
    Pipe->Armed = FALSE;
    Pipe->Logged = FALSE;
    Pipe->NoMemory = FALSE;
    Pipe->InUse = FALSE;
}

static VOID
PipeTake(SMBC_PIPE *Pipe, PSMBC_OPEN Open, PSMBC_SESSION Session, ULONG Tick)
{
    PipeClear(Pipe);
    Pipe->InUse = TRUE;
    Pipe->Window.OpenId = Open->Id;
    Pipe->Ctx = Session->Ctx;
    Pipe->SessionId = Session->Id;
    Pipe->LastTick = Tick;
}

/* chunks on their way that will never land through this window: their slots are let go and their
 * buffers are left to the answer that never comes (freed if it does come) */
static VOID
PipeOrphanInFlight(SMBC_PIPE *Pipe, const char *Why)
{
    ULONG k, Count = 0;

    for (k = 0; k < SMBC_RA_SLOTS; k++)
        if (Pipe->Window.Slots[k].State == SMBC_RA_SLOT_IN_FLIGHT)
        {
            Pipe->Orphans[k] = Pipe->Window.Slots[k].Buffer;
            Pipe->OrphanSerials[k] = Pipe->Window.Slots[k].Serial;
            Pipe->Window.Slots[k].Buffer = NULL;
            Pipe->Window.Slots[k].State = SMBC_RA_SLOT_EMPTY;
            Count++;
        }
    Pipe->Window.InFlight = 0;
    SmbcLog("smbc: readahead handle %I64u: %lu chunks on their way %s\n", Pipe->Window.OpenId, Count, Why);
}

/* the window of this open: found, or a free one, or the least recently used (one without chunks
 * on their way first). Chunks of another context unlanded for a minute never land: their slots
 * are let go and their buffers are left to the answer that never comes */
static SMBC_PIPE *
PipeFind(PSMBC_OPEN Open, PSMBC_SESSION Session)
{
    ULONG i, Tick = GetTickCount();
    SMBC_PIPE *Best = NULL;

    for (i = 0; i < SMBC_RA_MAX_FILES; i++)
    {
        SMBC_PIPE *Pipe = &g_Pipes[i];

        if (Pipe->InUse && Pipe->Window.OpenId == Open->Id)
        {
            if (Pipe->Ctx == Session->Ctx && Pipe->SessionId == Session->Id)
                return Pipe;
            PipeLogTransfer(Pipe, "context changed");
            PipeClear(Pipe); /* the open's session has another context: what was on the way is gone */
            PipeOrphanInFlight(Pipe, "let go: the open's context changed");
            break;
        }
    }
    for (i = 0; i < SMBC_RA_MAX_FILES; i++)
    {
        SMBC_PIPE *Pipe = &g_Pipes[i];

        if (Pipe->Ctx != NULL && Pipe->Ctx != Session->Ctx && Pipe->Window.InFlight != 0 &&
            Tick - Pipe->LastTick > SMBC_PIPE_STALE_MS)
            PipeOrphanInFlight(Pipe, "of another context never landed");
        if (!Pipe->InUse)
        {
            PipeTake(Pipe, Open, Session, Tick);
            return Pipe;
        }
        if (Best == NULL ||
            (Best->Window.InFlight != 0 && Pipe->Window.InFlight == 0) ||
            ((Best->Window.InFlight != 0) == (Pipe->Window.InFlight != 0) && Pipe->LastTick < Best->LastTick))
            Best = Pipe;
    }
    PipeLogTransfer(Best, "evicted");
    PipeTake(Best, Open, Session, Tick);
    return Best;
}

static void
PipeCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    SMBC_PIPE_REQUEST *Request = PrivateData;
    SMBC_PIPE *Pipe = Request->Pipe;
    SMBC_RA_SLOT *Slot = Request->Slot;
    struct smb2_read_reply *Reply = CommandData;
    ULONG k = (ULONG)(Slot - Pipe->Window.Slots);
    uint32_t Length = 0;

    UNREFERENCED_PARAMETER(Ctx);
    if (Status == 0 && Reply != NULL)
        Length = Reply->data_length;
    PipeLockInit();
    EnterCriticalSection(&g_PipelineLock);
    if (Pipe->Orphans[k] != NULL && Pipe->OrphanSerials[k] == Request->Serial)
    {
        VirtualFree(Pipe->Orphans[k], 0, MEM_RELEASE); /* the answer that never came, came */
        Pipe->Orphans[k] = NULL;
    }
    SmbcRaWindowDone(&Pipe->Window, Slot, Request->Serial, Status, Length);
    Pipe->Completions++;
    LeaveCriticalSection(&g_PipelineLock);
}

/* one chunk on the wire: a raw READ of Length bytes at Offset landing in Buffer */
static uint32_t
PipeIssue(void *Context, SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot, uint64_t Offset,
          uint32_t Length, uint8_t *Buffer)
{
    SMBC_PIPE *Pipe = Context;
    SMBC_PIPE_REQUEST *Request = &Pipe->Requests[Slot - Window->Slots];
    struct smb2_read_request Read;
    struct smb2_pdu *Pdu;

    if (Pipe->Ctx == NULL || Buffer == NULL || smb2_select_tree_id(Pipe->Ctx, Pipe->TreeId) != 0)
        return 0;
    RtlZeroMemory(&Read, sizeof(Read));
    Read.length = Length;
    Read.offset = Offset;
    Read.buf = Buffer;
    memcpy(Read.file_id, Pipe->FileId, 16);
    Pdu = smb2_cmd_read_async(Pipe->Ctx, &Read, PipeCallback, Request);
    if (Pdu == NULL)
    {
        SmbcLog("smbc: readahead handle %I64u: chunk at %I64u not asked: %s\n", Window->OpenId, Offset,
                smb2_get_error(Pipe->Ctx));
        return 0;
    }
    Request->Pipe = Pipe;
    Request->Slot = Slot;
    Request->Serial = Slot->Serial;
    smb2_queue_pdu(Pipe->Ctx, Pdu);
    return Read.length; /* the library clamps it to the server's maximum */
}

/* service the context: what landed is completed, what is queued and affordable is sent. With a
 * window, returns as soon as one of its chunks lands; otherwise polls for up to WaitMs. FALSE when
 * the context failed */
static BOOLEAN
PipeDrain(PSMBC_SESSION Session, ULONG WaitMs, SMBC_PIPE *Pipe, ULONG Completions)
{
    ULONGLONG Deadline = GetTickCount64() + WaitMs;

    for (;;)
    {
        const t_socket *Sockets;
        WSAPOLLFD PollFds[8];
        size_t Count = 0, i;
        int Fallback, Wait, Ready;
        ULONGLONG Now;

        Sockets = smb2_get_fds(Session->Ctx, &Count, &Fallback);
        if (Count == 0 || Count > ARRAYSIZE(PollFds))
            return FALSE;
        for (i = 0; i < Count; i++)
        {
            PollFds[i].fd = Sockets[i];
            PollFds[i].events = (short)smb2_which_events(Session->Ctx);
            PollFds[i].revents = 0;
        }
        Now = GetTickCount64();
        Wait = Now >= Deadline ? 0 : (int)(Deadline - Now);
        if (Wait > 1000)
            Wait = 1000;
        Ready = WSAPoll(PollFds, (ULONG)Count, Wait);
        if (Ready == SOCKET_ERROR)
            return FALSE;
        if (Ready == 0)
        {
            if (Wait == 0)
                return TRUE; /* nothing more now */
            continue;
        }
        for (i = 0; i < Count; i++)
            if (PollFds[i].revents != 0)
            {
                if (smb2_service_fd(Session->Ctx, PollFds[i].fd, PollFds[i].revents) < 0)
                    return FALSE;
                break; /* servicing one socket can replace the other pending ones */
            }
        if (Pipe != NULL && Pipe->Completions != Completions)
            return TRUE; /* a chunk landed: the answer is looked at again */
    }
}

/* the window's chunk smaller than the one it was armed with: the library cut the ask to what the
 * session may carry, and the stream went on in such chunks (readahead.c). No later stream asks more */
static VOID
PipeSawMaximum(SMBC_PIPE *Pipe)
{
    if (Pipe->Window.Chunk >= Pipe->MaxChunk)
        return;
    Pipe->MaxChunk = Pipe->Window.Chunk;
    SmbcLog("smbc: readahead handle %I64u: the ask was cut to %lu bytes: the stream goes on in such chunks, "
            "and so do the later ones\n", Pipe->Window.OpenId, (ULONG)Pipe->Window.Chunk);
}

static VOID
PipeArm(SMBC_PIPE *Pipe, PSMBC_OPEN Open, PSMBC_SESSION Session, uint64_t Offset, ULONG Tick)
{
    ULONG Chunk = SMBC_RA_CHUNK;
    ULONG i, Missing = 0;

    if (Session->MaxReadSize < Chunk)
        Chunk = Session->MaxReadSize & ~(SMBC_RA_MIN_CHUNK - 1);
    if (Chunk < SMBC_RA_MIN_CHUNK)
        Chunk = SMBC_RA_MIN_CHUNK;
    if (Chunk > Pipe->MaxChunk)
        Chunk = Pipe->MaxChunk;
    Pipe->MaxChunk = Chunk;
    SmbcRaWindowArm(&Pipe->Window, Open->Id, Chunk, Offset);
    Pipe->Ctx = Session->Ctx;
    Pipe->SessionId = Session->Id;
    Pipe->TreeId = Open->TreeId;
    memcpy(Pipe->FileId, Open->FileId, 16);
    Pipe->Window.StartTick = Tick;
    Pipe->Window.LastTick = Tick;
    Pipe->Logged = FALSE;
    for (i = 0; i < SMBC_RA_SLOTS; i++)
        if (Pipe->Window.Slots[i].Buffer == NULL)
            Pipe->Window.Slots[i].Buffer = VirtualAlloc(NULL, SMBC_RA_MAX_CHUNK, MEM_RESERVE | MEM_COMMIT,
                                                        PAGE_READWRITE);
    for (i = 0; i < SMBC_RA_SLOTS; i++)
        if (Pipe->Window.Slots[i].Buffer == NULL)
            Missing++;
    if (Missing != 0)
    {
        /* the stream goes the plain way; the window is tried again after the idle time */
        if (!Pipe->NoMemory)
            SmbcLog("smbc: readahead handle %I64u: %lu landing buffers could not be allocated\n", Open->Id, Missing);
        Pipe->NoMemory = TRUE;
        Pipe->NoMemoryTick = Tick;
        SmbcRaWindowReset(&Pipe->Window);
        return;
    }
    Pipe->NoMemory = FALSE;
    Pipe->Armed = TRUE;
}

BOOLEAN
SmbcReadAheadServe(PSMB2_UPCALL_HEADER Upcall, PSMBC_OPEN Open, PSMBC_SESSION Session,
                   const SMB2_READ_PARAMS *Params, PUCHAR Buffer, ULONG Capacity, PULONG Returned)
{
    SMBC_PIPE *Pipe;
    uint64_t Offset = (uint64_t)Params->ByteOffset.QuadPart;
    uint32_t Length = Params->Length, Served = 0;
    int Contiguous, InFlight = 0;
    BOOLEAN ServedFromWindow = FALSE, Healthy;
    ULONG Tick;

    UNREFERENCED_PARAMETER(Upcall);
    *Returned = 0;
    if (Open->IsDirectory || Session->Ctx == NULL || Buffer == NULL || Length == 0 || Length > Capacity ||
        Params->ByteOffset.QuadPart < 0)
        return FALSE;
    PipeLockInit();
    EnterCriticalSection(&Session->Lock);
    EnterCriticalSection(&g_PipelineLock);
    Pipe = PipeFind(Open, Session);
    if (Pipe != NULL)
    {
        Tick = GetTickCount();
        Contiguous = SmbcRaObserve(&Pipe->Window.Detector, Offset, Length);
        if (Pipe->Window.Detector.Streaming)
        {
            if (Pipe->Armed && !Contiguous)
            {
                /* a seek: the transfer is over and the rule starts over (the read goes the plain way) */
                PipeLogTransfer(Pipe, "seek");
                SmbcRaWindowReset(&Pipe->Window);
                Pipe->Armed = FALSE;
            }
            else if (Pipe->Armed && Tick - Pipe->Window.LastTick > SMBC_PIPE_IDLE_MS)
            {
                /* silence: the transfer is over; this read starts one around its own chunk */
                PipeLogTransfer(Pipe, "idle");
                SmbcRaWindowReset(&Pipe->Window);
                Pipe->Armed = FALSE;
            }
            if (!Pipe->Armed && (!Pipe->NoMemory || Tick - Pipe->NoMemoryTick > SMBC_PIPE_IDLE_MS))
                PipeArm(Pipe, Open, Session, Offset, Tick);
            if (Pipe->Armed)
            {
                Healthy = PipeDrain(Session, 0, NULL, 0);
                if (Healthy)
                {
                    SmbcRaWindowFill(&Pipe->Window, Offset, PipeIssue, Pipe);
                    Healthy = PipeDrain(Session, 0, NULL, 0);
                }
                if (Healthy)
                {
                    PipeSawMaximum(Pipe);
                    ServedFromWindow = SmbcRaWindowAnswer(&Pipe->Window, Offset, Length, Buffer, &Served,
                                                          &InFlight) != 0;
                    if (!ServedFromWindow && InFlight && PipeDrain(Session, SMBC_RA_WAIT_MS, Pipe, Pipe->Completions))
                    {
                        /* the chunk is on its way: give it SMBC_RA_WAIT_MS before the plain read's round trip */
                        SmbcRaWindowFill(&Pipe->Window, Offset, PipeIssue, Pipe);
                        PipeDrain(Session, 0, NULL, 0);
                        ServedFromWindow = SmbcRaWindowAnswer(&Pipe->Window, Offset, Length, Buffer, &Served,
                                                              &InFlight) != 0;
                    }
                    if (ServedFromWindow)
                        Pipe->Window.Hits++;
                    else
                        Pipe->Window.Misses++;
                    Pipe->Window.LastTick = Tick;
                    if ((Pipe->Window.Hits + Pipe->Window.Misses) % 256 == 0)
                        SmbcLog("smbc: readahead handle %I64u: so far %I64u bytes served, %lu hits %lu misses, "
                                "%lu in flight (max %lu), %lu chunks (%I64u bytes) answered, chunk %lu\n",
                                Pipe->Window.OpenId, Pipe->Window.BytesServed, (ULONG)Pipe->Window.Hits,
                                (ULONG)Pipe->Window.Misses, (ULONG)Pipe->Window.InFlight,
                                (ULONG)Pipe->Window.MaxInFlight, (ULONG)Pipe->Window.Chunks, Pipe->Window.BytesRead,
                                (ULONG)Pipe->Window.Chunk);
                    if (ServedFromWindow && Served < Length && !Pipe->Logged)
                        PipeLogTransfer(Pipe, "end of file"); /* the window answers the rest empty */
                }
            }
        }
        Pipe->LastTick = Tick;
    }
    LeaveCriticalSection(&g_PipelineLock);
    LeaveCriticalSection(&Session->Lock);
    if (ServedFromWindow)
        *Returned = Served;
    return ServedFromWindow;
}
