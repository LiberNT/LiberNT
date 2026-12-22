/*
 * PROJECT:     LiberNT SMB engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host unit test of the read-ahead detector and window (readahead.c)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Builds natively on the host, without the engine, and also as smbc-readahead-test.exe:
 *   cc -std=gnu99 -Wall -Wextra -Werror -I base/services/smbc \
 *      base/services/smbc/readahead.c base/services/smbc/readahead-test.c -o readahead-test
 * The reads below follow the engine's hook (pipeline.c, SmbcReadAheadServe) step by step
 * against a fake server that holds every chunk until Release() lands it, as a network does;
 * the bytes of the fake file are a function of their offset, so every answer is checked to
 * the byte. Retry = 1 is the hook's wait for a chunk that is on its way.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "readahead.h"

#ifdef _WIN32
#define FMT64 "I64"
#else
#define FMT64 "ll"
#endif

#define K64 (64 * 1024)
#define M1  (1024 * 1024)
#define U64(x) ((unsigned long long)(x))

static int g_Failures;
static int g_Checks;

#define CHECK(Condition, ...) \
    do { \
        g_Checks++; \
        if (!(Condition)) { \
            g_Failures++; \
            printf("FAIL %s:%d: ", __FUNCTION__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

/* ---- the fake file and server ------------------------------------------------------------------------- */

static uint64_t g_FileSize = 16 * M1;
static uint64_t g_EofStatusAt = UINT64_MAX;        /* reads at or past this offset answer END_OF_FILE */
static uint32_t g_ServerMax = SMBC_RA_MAX_CHUNK;   /* the server's maximum read */
static uint64_t g_AskedBytes;
static int g_AskedChunks;

#define PENDING_MAX 64
static struct {
    SMBC_RA_WINDOW *Window;
    SMBC_RA_SLOT *Slot;
    uint32_t Serial;
    uint64_t Offset;
    uint32_t Length;
} g_Pending[PENDING_MAX];
static int g_PendingCount;

static uint8_t Pattern(uint64_t Offset)
{
    return (uint8_t)((Offset * 131 + (Offset >> 13) * 7 + 0x5A) & 0xFF);
}

/* the server's answer to one chunk */
static void Complete(SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot, uint32_t Serial,
                     uint64_t Offset, uint32_t Length)
{
    uint32_t Got, i;

    if (Offset >= g_EofStatusAt)
    {
        SmbcRaWindowDone(Window, Slot, Serial, 0xC0000011, 0);
        return;
    }
    Got = Length;
    if (Offset + Got > g_EofStatusAt)
        Got = (uint32_t)(g_EofStatusAt - Offset);
    if (Offset + Got > g_FileSize)
        Got = (uint32_t)(g_FileSize - Offset);
    for (i = 0; i < Got; i++)
        Slot->Buffer[i] = Pattern(Offset + i);
    SmbcRaWindowDone(Window, Slot, Serial, 0, Got);
}

static uint32_t Issue(void *Context, SMBC_RA_WINDOW *Window, SMBC_RA_SLOT *Slot,
                      uint64_t Offset, uint32_t Length, uint8_t *Buffer)
{
    uint32_t Asked = Length > g_ServerMax ? g_ServerMax : Length;

    (void)Context;
    (void)Buffer;
    g_AskedChunks++;
    g_AskedBytes += Asked;
    if (g_PendingCount == PENDING_MAX)
        return 0;
    g_Pending[g_PendingCount].Window = Window;
    g_Pending[g_PendingCount].Slot = Slot;
    g_Pending[g_PendingCount].Serial = Slot->Serial;
    g_Pending[g_PendingCount].Offset = Offset;
    g_Pending[g_PendingCount].Length = Asked;
    g_PendingCount++;
    return Asked;
}

/* the held chunks land */
static void Release(void)
{
    int n = g_PendingCount, i;

    g_PendingCount = 0;
    for (i = 0; i < n; i++)
        Complete(g_Pending[i].Window, g_Pending[i].Slot, g_Pending[i].Serial, g_Pending[i].Offset,
                 g_Pending[i].Length);
}

static void ResetServer(void)
{
    g_FileSize = 16 * M1;
    g_ServerMax = SMBC_RA_MAX_CHUNK;
    g_EofStatusAt = UINT64_MAX;
    g_PendingCount = 0;
    g_AskedBytes = 0;
    g_AskedChunks = 0;
}

/* ---- the hook of pipeline.c, step by step -------------------------------------------------------------- */

typedef struct _READER {
    SMBC_RA_WINDOW Window;
    uint8_t *Buffers[SMBC_RA_SLOTS];
    uint8_t *Out;            /* the engine's upcall buffer: never one of the chunk buffers */
    int Armed;
} READER;

static void ReaderStart(READER *R)
{
    int i;

    memset(R, 0, sizeof(*R));
    SmbcRaWindowInit(&R->Window);
    R->Out = malloc(K64);
    CHECK(R->Out != NULL, "out of memory");
    for (i = 0; i < SMBC_RA_SLOTS; i++)
    {
        R->Buffers[i] = malloc(SMBC_RA_MAX_CHUNK);
        CHECK(R->Buffers[i] != NULL, "out of memory");
        R->Window.Slots[i].Buffer = R->Buffers[i];
    }
}

static void ReaderStop(READER *R)
{
    int i;

    for (i = 0; i < SMBC_RA_SLOTS; i++)
        free(R->Buffers[i]);
    free(R->Out);
}

/* 1 when the window answered (Served bytes), 0 when the plain path reads. The answer is copied
 * into the reader's own output buffer, as the engine's upcall buffer is */
static int Read(READER *R, uint64_t Offset, uint32_t Length, uint32_t *Served, int Retry)
{
    int WasStreaming = R->Window.Detector.Streaming;
    int Contiguous = SmbcRaObserve(&R->Window.Detector, Offset, Length), InFlight = 0, Answered;

    *Served = 0;
    if (WasStreaming && !Contiguous)
    {
        /* the engine logs the transfer that ended here and resets the window */
        SmbcRaWindowReset(&R->Window);
        R->Armed = 0;
    }
    if (!R->Window.Detector.Streaming)
        return 0;
    if (!R->Armed)
    {
        SmbcRaWindowArm(&R->Window, 1, SMBC_RA_MAX_CHUNK, Offset);
        R->Armed = 1;
    }
    SmbcRaWindowFill(&R->Window, Offset, Issue, NULL);
    Answered = SmbcRaWindowAnswer(&R->Window, Offset, Length, R->Out, Served, &InFlight);
    if (!Answered && InFlight && Retry)
    {
        Release(); /* the engine waits SMBC_RA_WAIT_MS for the chunk on its way */
        SmbcRaWindowFill(&R->Window, Offset, Issue, NULL);
        Answered = SmbcRaWindowAnswer(&R->Window, Offset, Length, R->Out, Served, &InFlight);
    }
    if (Answered)
        R->Window.Hits++;
    else
        R->Window.Misses++;
    return Answered;
}

static int BytesAreFile(READER *R, uint64_t Offset, uint32_t Length)
{
    uint32_t i;

    for (i = 0; i < Length; i++)
        if (R->Out[i] != Pattern(Offset + i))
            return 0;
    return 1;
}

/* a read of a stream whose chunks landed before it, as when the network keeps ahead */
static int StreamRead(READER *R, uint64_t Offset, uint32_t *Served)
{
    Release();
    return Read(R, Offset, K64, Served, 0);
}

/* ---- the cases ---------------------------------------------------------------------------------------- */

static void TestThreeReadRule(void)
{
    READER r;
    uint32_t Served;
    uint64_t Off;

    ResetServer();
    ReaderStart(&r);
    CHECK(Read(&r, 0, K64, &Served, 1) == 0, "the first read must go the plain way");
    CHECK(r.Window.Detector.Run == 1 && !r.Window.Detector.Streaming, "run %u after one read", r.Window.Detector.Run);
    CHECK(Read(&r, K64, K64, &Served, 1) == 0, "the second read must go the plain way");
    CHECK(r.Window.Detector.Run == 2 && !r.Window.Detector.Streaming, "run %u after two reads", r.Window.Detector.Run);
    CHECK(g_AskedChunks == 0, "%d chunks asked before the rule fired", g_AskedChunks);
    /* the third contiguous read fires the rule: eight chunks are asked at once, but it does not wait */
    CHECK(Read(&r, 2 * K64, K64, &Served, 0) == 0, "the third read was served before anything landed");
    CHECK(r.Window.Detector.Streaming, "the rule did not fire after three contiguous reads");
    CHECK(g_AskedChunks == SMBC_RA_SLOTS, "%d chunks asked, want %d", g_AskedChunks, SMBC_RA_SLOTS);
    CHECK(r.Window.ChunkIndex == SMBC_RA_SLOTS, "chunk index %" FMT64 "u", U64(r.Window.ChunkIndex));
    CHECK(r.Window.InFlight == SMBC_RA_SLOTS && r.Window.Misses == 1, "%lu in flight, %lu misses",
          (unsigned long)r.Window.InFlight, (unsigned long)r.Window.Misses);
    /* the same read with the engine's wait: the chunks land within it and it is served */
    ReaderStop(&r);
    ReaderStart(&r);
    Read(&r, 0, K64, &Served, 1);
    Read(&r, K64, K64, &Served, 1);
    CHECK(Read(&r, 2 * K64, K64, &Served, 1) == 1 && Served == K64 && BytesAreFile(&r, 2 * K64, K64),
          "the third read with the wait: served %lu", (unsigned long)Served);
    CHECK(r.Window.Hits == 1 && r.Window.Misses == 0, "hits %lu misses %lu", (unsigned long)r.Window.Hits, (unsigned long)r.Window.Misses);
    for (Off = 3 * K64; Off < M1; Off += K64)
    {
        CHECK(StreamRead(&r, Off, &Served) == 1, "offset %" FMT64 "u not served", U64(Off));
        CHECK(Served == K64 && BytesAreFile(&r, Off, K64), "offset %" FMT64 "u: wrong bytes", U64(Off));
    }
    CHECK(r.Window.Hits == M1 / K64 - 2, "hits %lu after the first megabyte", (unsigned long)r.Window.Hits);
    /* the read at 1 MiB releases chunk 0 and asks chunk 8 into its slot */
    CHECK(StreamRead(&r, M1, &Served) == 1 && BytesAreFile(&r, M1, K64), "the read at 1 MiB");
    CHECK(r.Window.ChunkIndex == SMBC_RA_SLOTS + 1, "chunk index %" FMT64 "u at 1 MiB", U64(r.Window.ChunkIndex));
    ReaderStop(&r);
}

static void TestBackwardsSeek(void)
{
    READER r;
    uint64_t Off;
    uint32_t Served;

    ResetServer();
    ReaderStart(&r);
    for (Off = 0; Off < M1; Off += K64)
        StreamRead(&r, Off, &Served);
    /* the read at 1 MiB is answered from chunk 1 and asks chunk 8, which is on its way when
     * the reader seeks back into bytes the window still holds: the rule says it gets nothing */
    CHECK(Read(&r, M1, K64, &Served, 0) == 1 && BytesAreFile(&r, M1, K64), "the read at 1 MiB");
    CHECK(r.Window.Detector.Streaming && r.Window.InFlight == 1 && r.Window.Hits == M1 / K64 - 2,
          "streaming %d, %lu in flight, hits %lu", r.Window.Detector.Streaming, (unsigned long)r.Window.InFlight, (unsigned long)r.Window.Hits);
    CHECK(Read(&r, K64, K64, &Served, 1) == 0, "a backwards seek must not be served from the window");
    CHECK(!r.Window.Detector.Streaming && r.Window.Detector.Run == 1, "run %u after a backwards seek", r.Window.Detector.Run);
    CHECK(Served == 0, "a backwards seek copied %lu bytes", (unsigned long)Served);
    CHECK(r.Window.Misses == 1, "the seek counted as a miss: %lu", (unsigned long)r.Window.Misses);
    /* the plain path read it: the stream continues from 128 KiB and needs three reads again */
    CHECK(Read(&r, 2 * K64, K64, &Served, 0) == 0 && Read(&r, 3 * K64, K64, &Served, 0) == 0, "served before the rule fired again");
    CHECK(Read(&r, 4 * K64, K64, &Served, 0) == 0 && r.Window.Detector.Streaming, "the third read after the seek");
    /* chunk 8 is still on its way in the slot the new stream's chunk 0 wants: until it lands nothing
     * is asked; then the chunks are asked and the next read's wait lands them */
    CHECK(StreamRead(&r, 5 * K64, &Served) == 0, "served with the old stream's chunk still on its way");
    CHECK(Read(&r, 6 * K64, K64, &Served, 1) == 1 && Served == K64 && BytesAreFile(&r, 6 * K64, K64), "the stream after the seek");
    ReaderStop(&r);
}

static void TestHole(void)
{
    READER r;
    uint64_t Off;
    uint32_t Served;

    ResetServer();
    ReaderStart(&r);
    for (Off = 0; Off < M1; Off += K64)
        StreamRead(&r, Off, &Served);
    CHECK(r.Window.Detector.Streaming, "not streaming before the hole");
    /* a forward jump of a megabyte leaves a hole: not the next byte, nothing */
    CHECK(Read(&r, 2 * M1, K64, &Served, 1) == 0, "a read over a hole must not be served");
    CHECK(Served == 0, "a read over a hole copied %lu bytes", (unsigned long)Served);
    CHECK(!r.Window.Detector.Streaming, "still streaming after a hole");
    /* the read over the hole is the first of a new run: one more read does not fire the rule,
     * the second does and is itself plain (its chunks are asked, nothing has landed) */
    CHECK(Read(&r, 2 * M1 + K64, K64, &Served, 0) == 0, "served one read after the hole");
    CHECK(!r.Window.Detector.Streaming && r.Window.Detector.Run == 2, "streaming one read after the hole");
    CHECK(Read(&r, 2 * M1 + 2 * K64, K64, &Served, 0) == 0 && r.Window.Detector.Streaming, "the third read after the hole");
    CHECK(Read(&r, 2 * M1 + 3 * K64, K64, &Served, 1) == 1 && BytesAreFile(&r, 2 * M1 + 3 * K64, K64), "the stream after the hole");
    ReaderStop(&r);
}

static void TestWindowWrap(void)
{
    READER r;
    uint64_t Off, Total = 10 * M1;
    uint32_t Served;
    int Plain = 0, i, Reused = 0;

    ResetServer();
    ReaderStart(&r);
    /* 10 MB in 64 KiB reads with the network ahead: the window of 8 chunks wraps at 8 MB and the
     * slots of the first chunks are asked into again for chunks 8 and up */
    for (Off = 0; Off < Total; Off += K64)
    {
        if (StreamRead(&r, Off, &Served))
        {
            CHECK(Served == K64, "offset %" FMT64 "u: served %lu", U64(Off), (unsigned long)Served);
            CHECK(BytesAreFile(&r, Off, Served), "offset %" FMT64 "u: the bytes are not the file's", U64(Off));
        }
        else
            Plain++;
    }
    CHECK(Plain == 3, "%d plain reads, want the three before anything landed", Plain);
    CHECK(r.Window.Hits == Total / K64 - 3, "hits %lu", (unsigned long)r.Window.Hits);
    CHECK(r.Window.BytesServed == Total - 3 * K64, "served %" FMT64 "u bytes", U64(r.Window.BytesServed));
    CHECK(r.Window.MaxInFlight == SMBC_RA_SLOTS, "max in flight %lu", (unsigned long)r.Window.MaxInFlight);
    CHECK(r.Window.InFlight == 0, "%lu still in flight", (unsigned long)r.Window.InFlight);
    for (i = 0; i < SMBC_RA_SLOTS; i++)
        if (r.Window.Slots[i].Offset >= 8 * M1)
            Reused++;
    CHECK(Reused == SMBC_RA_SLOTS, "%d slots hold chunks past 8 MB: the window did not wrap", Reused);
    /* the server was asked for the 10 MB and at most the window beyond it, once each */
    CHECK(g_AskedBytes >= Total && g_AskedBytes <= Total + SMBC_RA_SLOTS * M1, "%" FMT64 "u bytes asked for %" FMT64 "u read",
          U64(g_AskedBytes), U64(Total));
    CHECK(g_AskedChunks == (int)(g_AskedBytes / M1), "%d chunks asked", g_AskedChunks);
    ReaderStop(&r);
}

static void TestInFlightWait(void)
{
    READER r;
    uint64_t Off;
    uint32_t Served;

    ResetServer();
    ReaderStart(&r);
    /* nothing lands unless the wait does it: every read of the stream is answered through the wait */
    for (Off = 0; Off < M1; Off += K64)
    {
        int Answered = Read(&r, Off, K64, &Served, 1);

        if (Off >= 2 * K64)
            CHECK(Answered == 1 && Served == K64 && BytesAreFile(&r, Off, K64), "offset %" FMT64 "u: answered %d, %lu bytes", U64(Off), Answered, (unsigned long)Served);
    }
    CHECK(r.Window.Hits == M1 / K64 - 2 && r.Window.Misses == 0, "hits %lu misses %lu", (unsigned long)r.Window.Hits, (unsigned long)r.Window.Misses);
    Release();
    CHECK(Read(&r, M1, K64, &Served, 0) == 1 && Served == K64 && BytesAreFile(&r, M1, K64), "the read at 1 MiB after the waits");
    ReaderStop(&r);
}

static void TestEndOfFile(void)
{
    READER r;
    uint64_t Off;
    uint32_t Served;
    int Answered;

    ResetServer();
    /* a file of 2.5 MB whose server answers END_OF_FILE for a whole chunk at 3 MB and a short
     * read for the one that straddles 2.5 MB */
    g_FileSize = 5 * M1 / 2;
    g_EofStatusAt = 3 * M1;
    ReaderStart(&r);
    for (Off = 0; Off < g_FileSize; Off += K64)
    {
        Answered = StreamRead(&r, Off, &Served);
        if (Off > 2 * K64)
            CHECK(Answered == 1 && Served == K64 && BytesAreFile(&r, Off, Served), "offset %" FMT64 "u: answered %d, %lu bytes", U64(Off), Answered, (unsigned long)Served);
    }
    CHECK(r.Window.Ended, "the window did not learn the end of the file");
    CHECK(r.Window.EofOffset == 3 * M1, "end of file at %" FMT64 "u", U64(r.Window.EofOffset));
    /* the half megabyte the short chunk did not fill: a short read is not the end, the plain way reads */
    for (Off = g_FileSize; Off < 3 * M1; Off += K64)
        CHECK(StreamRead(&r, Off, &Served) == 0, "offset %" FMT64 "u past the short chunk was served", U64(Off));
    /* at and past the end the window answers an empty read: the plain path is not needed */
    Answered = StreamRead(&r, 3 * M1, &Served);
    CHECK(Answered == 1 && Served == 0, "at the end: answered %d with %lu bytes", Answered, (unsigned long)Served);
    Answered = StreamRead(&r, 3 * M1 + K64, &Served);
    CHECK(Answered == 1 && Served == 0, "past the end: answered %d with %lu bytes", Answered, (unsigned long)Served);
    ReaderStop(&r);
    /* a file of exactly 3 MB: the read that straddles the end is answered up to it by the window,
     * the rest is empty */
    ResetServer();
    g_FileSize = 3 * M1;
    g_EofStatusAt = 3 * M1;
    ReaderStart(&r);
    for (Off = 0; Off < 3 * M1 - K64; Off += K64)
        StreamRead(&r, Off, &Served);
    Answered = Read(&r, 3 * M1 - K64, K64 + K64 / 2, &Served, 1);
    CHECK(Answered == 1 && Served == K64, "straddling the end: answered %d with %lu bytes, want %lu", Answered,
          (unsigned long)Served, (unsigned long)K64);
    CHECK(BytesAreFile(&r, 3 * M1 - K64, K64), "the bytes before the end are not the file's");
    ReaderStop(&r);
}

static void TestOrphanAndSerial(void)
{
    READER r;
    SMBC_RA_SLOT *Slot;
    uint32_t Length, Served;
    int i, Empty = 0;

    ResetServer();
    ReaderStart(&r);
    Read(&r, 0, K64, &Served, 0);
    Read(&r, K64, K64, &Served, 0);
    Read(&r, 2 * K64, K64, &Served, 0); /* the rule fires: eight chunks are asked and held */
    CHECK(r.Window.Detector.Streaming && r.Window.InFlight == SMBC_RA_SLOTS && g_PendingCount == SMBC_RA_SLOTS,
          "streaming %d, %lu in flight, %d held", r.Window.Detector.Streaming, (unsigned long)r.Window.InFlight, g_PendingCount);
    Read(&r, 0, K64, &Served, 0); /* the backwards seek while they are on their way */
    CHECK(!r.Window.Detector.Streaming, "still streaming after the seek");
    Release(); /* the chunks land after the stream broke: they must not stay in the window */
    CHECK(r.Window.InFlight == 0, "%lu in flight after the orphans landed", (unsigned long)r.Window.InFlight);
    for (i = 0; i < SMBC_RA_SLOTS; i++)
        Empty += r.Window.Slots[i].State == SMBC_RA_SLOT_EMPTY;
    CHECK(Empty == SMBC_RA_SLOTS, "%d slots empty after the orphans landed", Empty);
    /* a completion of a request the slot no longer holds (an old serial) is ignored */
    Read(&r, K64, K64, &Served, 0);
    Read(&r, 2 * K64, K64, &Served, 0);
    Read(&r, 3 * K64, K64, &Served, 0); /* the rule fires again at 192 KiB: the chunk of 128 KiB is asked */
    CHECK(r.Window.Detector.Streaming && r.Window.InFlight > 0, "streaming %d in flight %lu", r.Window.Detector.Streaming, (unsigned long)r.Window.InFlight);
    Slot = &r.Window.Slots[0];
    Length = Slot->Requested;
    SmbcRaWindowDone(&r.Window, Slot, Slot->Serial - 1, 0, Length);
    CHECK(Slot->State == SMBC_RA_SLOT_IN_FLIGHT, "a stale completion finished slot 0");
    SmbcRaWindowDone(&r.Window, Slot, Slot->Serial, 0xC00000B5, 0); /* a failed chunk is never served */
    CHECK(Slot->State == SMBC_RA_SLOT_FAILED, "slot 0: state %u after a failure", Slot->State);
    SmbcRaWindowDone(&r.Window, Slot, Slot->Serial, 0, Length);
    CHECK(Slot->State == SMBC_RA_SLOT_FAILED, "a second completion changed slot 0");
    Release(); /* the server's real answers land: slot 0's is of a finished request */
    CHECK(Slot->State == SMBC_RA_SLOT_FAILED, "the held answer changed slot 0");
    g_PendingCount = 0;
    ReaderStop(&r);
}

static void TestUnalignedStream(void)
{
    READER r;
    uint64_t Off, Start = M1 - K64 / 2;
    uint32_t Served;

    ResetServer();
    ReaderStart(&r);
    /* reads that straddle every chunk boundary, started half a chunk into the file */
    for (Off = Start; Off < Start + 3 * M1; Off += K64)
        if (StreamRead(&r, Off, &Served))
            CHECK(Served == K64 && BytesAreFile(&r, Off, K64), "offset %" FMT64 "u: wrong bytes", U64(Off));
    CHECK(r.Window.Hits == 3 * M1 / K64 - 3, "hits %lu", (unsigned long)r.Window.Hits);
    ReaderStop(&r);
}

static void TestServerMaximum(void)
{
    READER r;
    uint64_t Off, Total = 2 * M1;
    uint32_t Served;
    int Plain = 0;

    ResetServer();
    /* a server whose maximum read is 256 KiB: the first ask comes back cut to that, the stream goes
     * on in 256 KiB chunks from where the cut one ends, and nothing is asked twice */
    g_ServerMax = 256 * 1024;
    ReaderStart(&r);
    for (Off = 0; Off < Total; Off += K64)
    {
        if (StreamRead(&r, Off, &Served))
        {
            CHECK(Served == K64, "offset %" FMT64 "u: served %lu", U64(Off), (unsigned long)Served);
            CHECK(BytesAreFile(&r, Off, Served), "offset %" FMT64 "u: the bytes are not the file's", U64(Off));
        }
        else
            Plain++;
    }
    CHECK(Plain == 3, "%d plain reads, want the three before anything landed", Plain);
    CHECK(!r.Window.Failed, "the window gave up on the server's smaller maximum");
    CHECK(r.Window.Chunk == 256 * 1024, "chunk %lu", (unsigned long)r.Window.Chunk);
    CHECK(r.Window.MaxInFlight == SMBC_RA_SLOTS, "max in flight %lu", (unsigned long)r.Window.MaxInFlight);
    CHECK(r.Window.InFlight == 0, "%lu still in flight", (unsigned long)r.Window.InFlight);
    CHECK(g_AskedBytes >= Total && g_AskedBytes <= Total + SMBC_RA_SLOTS * 256 * 1024,
          "%" FMT64 "u bytes asked for %" FMT64 "u read", U64(g_AskedBytes), U64(Total));
    CHECK(g_AskedChunks == (int)(g_AskedBytes / (256 * 1024)), "%d chunks asked", g_AskedChunks);
    ReaderStop(&r);
}

int main(void)
{
    TestThreeReadRule();
    TestBackwardsSeek();
    TestHole();
    TestWindowWrap();
    TestInFlightWait();
    TestEndOfFile();
    TestOrphanAndSerial();
    TestUnalignedStream();
    TestServerMaximum();
    printf("readahead-test: %d checks, %d failures\n", g_Checks, g_Failures);
    return g_Failures != 0;
}
