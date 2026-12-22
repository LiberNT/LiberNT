/*
 * PROJECT:     LiberNT SMB engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read-ahead: the sequential detector and the window of prefetched chunks
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The engine answers the redirector's READ upcalls (at most SMB2_RDR_MAX_DATA, 64 KiB) one
 * libsmb2 read each, so every chunk pays a server round trip. Read-ahead pipelines them: after
 * SMBC_RA_RUN contiguous forward reads of one open, the next chunks of the file are asked of
 * the server before they are requested, up to SMBC_RA_SLOTS at a time, and land in a window
 * buffer; an upcall the window covers is answered from memory. A read that is not the next
 * byte of the stream gets nothing and goes the plain way, and the detector starts over.
 *
 * readahead.c is this state machine alone, with no system calls, so it builds and is tested on
 * the host (readahead-test.c). pipeline.c drives it from the engine: the table of windows, the
 * asynchronous reads, the event loop and the per-transfer log line. Plan B4, milestone M1g.
 */
#ifndef SMBC_READAHEAD_H
#define SMBC_READAHEAD_H

#include <stdint.h>

#define SMBC_RA_SLOTS         8                 /* chunks of one file asked of the server at most */
#define SMBC_RA_MAX_CHUNK     (1024 * 1024)     /* a chunk at most: eight are the 8 MB window */
#define SMBC_RA_MIN_CHUNK     (64 * 1024)       /* a chunk is a multiple of the redirector's upcall */
#define SMBC_RA_CHUNK         (256 * 1024)      /* what a stream is armed with: eight in flight keep the wire
                                                 * busy at a round trip's delay, for 32 of the 128 credits */
#define SMBC_RA_RUN           3                 /* contiguous forward reads before a file streams */
#define SMBC_RA_MAX_FILES     4                 /* opens with a window at the same time */
#define SMBC_RA_WAIT_MS       50                /* an upcall waits this long for a chunk in flight */

#define SMBC_RA_SLOT_EMPTY    0                 /* free, or its bytes were served */
#define SMBC_RA_SLOT_IN_FLIGHT 1                /* asked of the server */
#define SMBC_RA_SLOT_DONE     2                 /* the bytes are in the buffer */
#define SMBC_RA_SLOT_FAILED   3                 /* the server did not answer it: never served */

typedef struct _SMBC_RA_SLOT {
    uint8_t State;                              /* SMBC_RA_SLOT_* */
    uint8_t *Buffer;                            /* the reply's landing buffer, Chunk bytes, or NULL */
    uint64_t Offset;                            /* where the chunk starts in the file */
    uint32_t Requested;                         /* the length asked of the server */
    uint32_t DataLength;                        /* DONE: the length that arrived */
    uint32_t Serial;                            /* bumps with every request: the completion's tag */
    uint32_t Generation;                        /* the stream (Window->Generation) the request was made for */
} SMBC_RA_SLOT;

typedef struct _SMBC_RA_DETECTOR {
    uint64_t NextOffset;                        /* where the stream expects its next read */
    uint32_t Run;                               /* contiguous forward reads so far */
    uint8_t Primed;                             /* a read was seen */
    uint8_t Streaming;                          /* SMBC_RA_RUN of them in a row: the window is armed */
} SMBC_RA_DETECTOR;

typedef struct _SMBC_RA_WINDOW {
    uint64_t OpenId;                            /* the engine's handle, 0: no open owns the window */
    uint64_t ChunkIndex;                        /* the next chunk to ask of the server, from the file start */
    uint64_t EofOffset;                         /* the first byte past the file, UINT64_MAX until known */
    uint64_t BytesServed;                       /* the transfer so far: bytes given to the redirector */
    uint64_t BytesRead;                         /* the transfer so far: bytes the server sent */
    uint32_t Chunk;                             /* the chunk size, a multiple of SMBC_RA_MIN_CHUNK */
    uint32_t InFlight;
    uint32_t Hits;                              /* the transfer so far: upcalls answered from the window */
    uint32_t Misses;                            /* the transfer so far: upcalls the window could not answer */
    uint32_t MaxInFlight;
    uint32_t Chunks;                            /* the transfer so far: chunks the server answered */
    uint32_t StartTick;                         /* GetTickCount, kept by pipeline.c */
    uint32_t LastTick;
    uint32_t Generation;                        /* bumps when a stream starts or breaks */
    uint8_t Ended;                              /* the window saw the end of the file */
    uint8_t Failed;                             /* a request could not be made: no more are, until re-armed */
    SMBC_RA_DETECTOR Detector;
    SMBC_RA_SLOT Slots[SMBC_RA_SLOTS];
} SMBC_RA_WINDOW;

/* the sequential detector: 1 when the read is the next bytes of the stream (forward, no gap),
 * 0 when it seeks; the run and the streaming flag follow the SMBC_RA_RUN rule */
int SmbcRaObserve(SMBC_RA_DETECTOR *Detector, uint64_t Offset, uint32_t Length);

void SmbcRaWindowInit(SMBC_RA_WINDOW *Window);
/* the detector fired: the window follows the stream from the chunk that holds Offset */
void SmbcRaWindowArm(SMBC_RA_WINDOW *Window, uint64_t OpenId, uint32_t Chunk, uint64_t Offset);
/* the stream broke: the chunks that are not in flight are released; the ones in flight finish
 * into an unowned window and are released by their completion */
void SmbcRaWindowReset(SMBC_RA_WINDOW *Window);
/* the next chunk to ask of the server, in offset order; 0 when there is none to ask now.
 * The slot is in flight from here until SmbcRaWindowUnissued or its completion */
int SmbcRaWindowNext(SMBC_RA_WINDOW *Window, SMBC_RA_SLOT **Slot, uint64_t *Offset, uint32_t *Length);
void SmbcRaWindowUnissued(SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot);
/* the server's answer: Status is the SMB2 status (0, or an NTSTATUS as libsmb2 reports it) */
void SmbcRaWindowDone(SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot, uint32_t Serial,
                      int Status, uint32_t DataLength);
/* the chunks entirely before Before (the read about to be answered) are released, so the
 * window slides; the ones in flight stay until they land */
void SmbcRaWindowRelease(SMBC_RA_WINDOW *Window, uint64_t Before);

/* asks the server for every chunk it can, in offset order, into the slots freed before Before.
 * Issue makes one request for Length bytes at Offset into Buffer and returns the length it
 * asked (the server's maximum may be smaller) or 0 when it could not; a smaller length or
 * a failure stops the asking for this stream (the detector re-arms it) */
typedef uint32_t (*SMBC_RA_ISSUE)(void *Context, SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot,
                                  uint64_t Offset, uint32_t Length, uint8_t *Buffer);
void SmbcRaWindowFill(SMBC_RA_WINDOW *Window, uint64_t Before, SMBC_RA_ISSUE Issue, void *Context);

/* 1 when the window answers [Offset, Offset + Length) in full (nothing past the end of the
 * file); InFlight tells whether a chunk that overlaps it is on its way */
int SmbcRaWindowCovered(SMBC_RA_WINDOW *Window, uint64_t Offset, uint32_t Length, int *InFlight);

/* answers a read of the stream: 1 and Served bytes in Out (0 at and past the end of the file),
 * 0 and nothing copied when the window does not cover it; InFlight as above */
int SmbcRaWindowAnswer(SMBC_RA_WINDOW *Window, uint64_t Offset, uint32_t Length,
                       uint8_t *Out, uint32_t *Served, int *InFlight);

#endif
