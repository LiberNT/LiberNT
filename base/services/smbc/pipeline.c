/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read-ahead of the opens that are read from start to end
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>

#include "smbc.h"
#include "readahead.h"
#include "pipeline.h"
#include "cache.h"

#define SMBC_PIPE_IDLE_MS 2000

/* Pipe is NULL once the window gave the chunk up: its answer then only frees it */
typedef struct _SMBC_PIPE_REQUEST {
    struct _SMBC_PIPE *Pipe;
    SMBC_RA_SLOT *Slot;
    uint32_t Serial;
    uint8_t Data[ANYSIZE_ARRAY];
} SMBC_PIPE_REQUEST;

typedef struct _SMBC_PIPE {
    LIST_ENTRY Link;
    PSMBC_OPEN Open;
    BOOL Armed;
    ULONGLONG LastRead;
    SMBC_PIPE_REQUEST *Requests[SMBC_RA_SLOTS];
    SMBC_RA_WINDOW Window;
} SMBC_PIPE;

static VOID
PipeDisarm(SMBC_PIPE *Pipe)
{
    SMBC_RA_DETECTOR Detector = Pipe->Window.Detector;
    ULONG k;

    if (!Pipe->Armed)
        return;
    for (k = 0; k < SMBC_RA_SLOTS; k++)
    {
        if (Pipe->Requests[k] == NULL)
            continue;
        if (Pipe->Window.Slots[k].State == SMBC_RA_SLOT_IN_FLIGHT)
            Pipe->Requests[k]->Pipe = NULL;
        else
            free(Pipe->Requests[k]);
        Pipe->Requests[k] = NULL;
        Pipe->Window.Slots[k].Buffer = NULL;
    }
    SmbcRaWindowInit(&Pipe->Window);
    Pipe->Window.Detector = Detector;
    Pipe->Armed = FALSE;
    Pipe->Link.Flink->Blink = Pipe->Link.Blink;
    Pipe->Link.Blink->Flink = Pipe->Link.Flink;
    WakeAllConditionVariable(&Pipe->Open->Landed);
}

static VOID
PipeArm(SMBC_PIPE *Pipe, ULONGLONG Offset)
{
    PSMBC_SESSION Session = Pipe->Open->Session;
    ULONG Chunk = min(Session->MaxReadSize, SMBC_RA_CHUNK) & ~(SMBC_RA_MIN_CHUNK - 1), Count = 0;
    ULONGLONG Now = GetTickCount64();
    PLIST_ENTRY Entry, Next;

    if (Chunk == 0)
        return;
    for (Entry = Session->ReadAheads.Flink; Entry != &Session->ReadAheads; Entry = Next)
    {
        SMBC_PIPE *Other = CONTAINING_RECORD(Entry, SMBC_PIPE, Link);

        assert(Other->Armed && Other != Pipe);
        Next = Entry->Flink;
        if (Now - Other->LastRead > SMBC_PIPE_IDLE_MS)
            PipeDisarm(Other);
        else
            Count++;
    }
    if (Count >= SMBC_RA_MAX_FILES)
        return;
    SmbcRaWindowArm(&Pipe->Window, Pipe->Open->Id, Chunk, Offset);
    Pipe->Armed = TRUE;
    Pipe->Link.Flink = &Session->ReadAheads;
    Pipe->Link.Blink = Session->ReadAheads.Blink;
    Session->ReadAheads.Blink->Flink = &Pipe->Link;
    Session->ReadAheads.Blink = &Pipe->Link;
}

static void
PipeCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    const struct smb2_read_reply *Reply = CommandData;
    SMBC_PIPE_REQUEST *Request = PrivateData;
    SMBC_PIPE *Pipe = Request->Pipe;
    ULONG Length;

    UNREFERENCED_PARAMETER(Ctx);
    if (Pipe == NULL)
    {
        free(Request);
        return;
    }
    assert(Pipe->Requests[Request->Slot - Pipe->Window.Slots] == Request);
    SmbcRaWindowDone(&Pipe->Window, Request->Slot, Request->Serial, Status,
                     Status == 0 && Reply != NULL ? Reply->data_length : 0);
    if (Status == 0 && Reply != NULL && Pipe->Open->Create.EndOfFile.QuadPart <= SMBC_DATA_STREAM)
    {
        Length = min(Reply->data_length, Request->Slot->Requested);
        SmbcDataKeep(Pipe->Open, Request->Slot->Offset, Request->Data,
                     SmbcOpenEndsAt(Pipe->Open, Request->Slot->Offset + Length) ? Request->Slot->Requested : Length, Length);
    }
    WakeAllConditionVariable(&Pipe->Open->Landed);
}

static uint32_t
PipeIssue(void *Context, SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot, uint64_t Offset, uint32_t Length, uint8_t *Buffer)
{
    SMBC_PIPE *Pipe = Context;
    struct smb2_context *Ctx = Pipe->Open->Session->Ctx;
    ULONG k = (ULONG)(Slot - Window->Slots);
    struct smb2_read_request Read;
    struct smb2_pdu *Pdu;

    UNREFERENCED_PARAMETER(Buffer);
    free(Pipe->Requests[k]);
    Slot->Buffer = NULL;
    Pipe->Requests[k] = malloc(FIELD_OFFSET(SMBC_PIPE_REQUEST, Data) + Length);
    if (Pipe->Requests[k] == NULL)
        return 0;
    RtlZeroMemory(&Read, sizeof(Read));
    Read.length = Length;
    Read.offset = Offset;
    Read.buf = Pipe->Requests[k]->Data;
    memcpy(Read.file_id, Pipe->Open->FileId, sizeof(Read.file_id));
    Pdu = smb2_cmd_read_async(Ctx, &Read, PipeCallback, Pipe->Requests[k]);
    if (Pdu == NULL)
    {
        free(Pipe->Requests[k]);
        Pipe->Requests[k] = NULL;
        return 0;
    }
    Pipe->Requests[k]->Pipe = Pipe;
    Pipe->Requests[k]->Slot = Slot;
    Pipe->Requests[k]->Serial = Slot->Serial;
    Slot->Buffer = Pipe->Requests[k]->Data;
    smb2_queue_pdu(Ctx, Pdu);
    return Read.length;
}

static SMBC_PIPE *
SmbcReadAheadOf(PSMBC_OPEN Open)
{
    SMBC_PIPE *Pipe = Open->ReadAhead;

    if (Pipe == NULL)
    {
        Pipe = calloc(1, sizeof(*Pipe));
        if (Pipe == NULL)
            return NULL;
        Pipe->Open = Open;
        SmbcRaWindowInit(&Pipe->Window);
        Open->ReadAhead = Pipe;
    }
    return Pipe;
}

VOID
SmbcReadAheadSeen(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length)
{
    SMBC_PIPE *Pipe = SmbcReadAheadOf(Open);

    if (Pipe == NULL)
        return;
    SmbcRaObserve(&Pipe->Window.Detector, Offset, Length);
    Pipe->LastRead = GetTickCount64();
    if (!Pipe->Window.Detector.Streaming)
        PipeDisarm(Pipe);
    if (Pipe->Armed && SmbcConnectionSelect(Open) == SMBC_STATUS_SUCCESS)
    {
        SmbcRaWindowFill(&Pipe->Window, Offset, PipeIssue, Pipe);
        SmbcConnectionFlush(Open->Session);
    }
}

BOOL
SmbcReadAheadServe(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length, PUCHAR Buffer, DWORD TimeoutMs)
{
    PSMBC_SESSION Session = Open->Session;
    ULONGLONG Now = GetTickCount64();
    SMBC_PIPE *Pipe = SmbcReadAheadOf(Open);
    ULONGLONG Until = Now + TimeoutMs;
    uint32_t Served;
    int InFlight;

    if (Pipe == NULL)
        return FALSE;
    SmbcRaObserve(&Pipe->Window.Detector, Offset, Length);
    if (!Pipe->Window.Detector.Streaming || Now - Pipe->LastRead > SMBC_PIPE_IDLE_MS)
        PipeDisarm(Pipe);
    Pipe->LastRead = Now;
    if (!Pipe->Window.Detector.Streaming)
        return FALSE;
    if (!Pipe->Armed && Open->ReadCaching)
        PipeArm(Pipe, Offset);
    while (Pipe->Armed)
    {
        SmbcRaWindowFill(&Pipe->Window, Offset, PipeIssue, Pipe);
        if (!SmbcConnectionFlush(Session))
            break;
        if (SmbcRaWindowCovered(&Pipe->Window, Offset, Length, &InFlight))
        {
            /* what the file's end was is no answer to what it is */
            if (Offset + Length > Pipe->Window.EofOffset)
                break;
            /* the time the read took is not time that nobody read */
            Pipe->LastRead = GetTickCount64();
            return SmbcRaWindowAnswer(&Pipe->Window, Offset, Length, Buffer, &Served, &InFlight) && Served == Length;
        }
        Now = GetTickCount64();
        if (!InFlight || Now >= Until ||
            !SleepConditionVariableCS(&Open->Landed, &Session->Lock, (DWORD)(Until - Now)))
            break;
        if (SmbcConnectionSelect(Open) != SMBC_STATUS_SUCCESS)
            break;
    }
    PipeDisarm(Pipe);
    return FALSE;
}

VOID
SmbcReadAheadForget(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path)
{
    PLIST_ENTRY Entry, Next;

    for (Entry = Session->ReadAheads.Flink; Entry != &Session->ReadAheads; Entry = Next)
    {
        SMBC_PIPE *Pipe = CONTAINING_RECORD(Entry, SMBC_PIPE, Link);

        Next = Entry->Flink;
        if (_wcsicmp(Pipe->Open->Share, Share) == 0 && _stricmp(Pipe->Open->Path, Path) == 0)
            PipeDisarm(Pipe);
    }
}

VOID
SmbcReadAheadStop(PSMBC_OPEN Open)
{
    if (Open->ReadAhead != NULL)
        PipeDisarm(Open->ReadAhead);
}

VOID
SmbcReadAheadFree(PSMBC_OPEN Open)
{
    if (Open->ReadAhead == NULL)
        return;
    EnterCriticalSection(&Open->Session->Lock);
    PipeDisarm(Open->ReadAhead);
    LeaveCriticalSection(&Open->Session->Lock);
    free(Open->ReadAhead);
    Open->ReadAhead = NULL;
}
