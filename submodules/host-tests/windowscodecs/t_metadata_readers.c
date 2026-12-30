/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The metadata of an image, asked for by two threads at once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include "wincodecs_private.h"
#include <hostcheck.h>
#include <pthread.h>

static pthread_mutex_t State = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static BOOL Owned, Blocked, Done, Racing, NoMemory, Asked;
static pthread_t Thread;
static UINT Queries, BlockCount;
static HRESULT QueryResult;

static void HostEnter(CRITICAL_SECTION *Lock)
{
    HOST_CHECK(Lock != NULL);
    pthread_mutex_lock(&State);
    Blocked = Owned;
    pthread_cond_broadcast(&Changed);
    while (Owned)
        pthread_cond_wait(&Changed, &State);
    Owned = TRUE;
    pthread_mutex_unlock(&State);
}

static void HostLeave(CRITICAL_SECTION *Lock)
{
    HOST_CHECK(Lock != NULL);
    pthread_mutex_lock(&State);
    HOST_CHECK(Owned);
    Owned = FALSE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
}

static HRESULT HostBlocks(struct decoder *Decoder, UINT Frame, UINT *Count, struct decoder_block **Blocks)
{
    Queries++;
    *Count = 0;
    if (FAILED(QueryResult))
        return QueryResult;
    *Count = BlockCount;
    *Blocks = malloc((BlockCount + 1) * sizeof(**Blocks));
    return S_OK;
}

static void *HostCalloc(size_t Count, size_t Size);

#define EnterCriticalSection HostEnter
#define LeaveCriticalSection HostLeave
#define decoder_get_metadata_blocks HostBlocks
#define calloc HostCalloc
#include "metadata_types.h"
#include "metadata_readers.h"
#undef calloc

static struct CommonDecoder Decoder;
static struct metadata_block_reader Reader;

static void *Ask(void *Context)
{
    HRESULT Result = metadata_block_reader_initialize_metadata(&Reader);

    HOST_CHECK_MSG(Result == S_OK, "0x%08x", (unsigned)Result);
    HOST_CHECK_MSG(Reader.readers != NULL, "the metadata is ready, but its %u readers are missing", (unsigned)Reader.metadata_count);
    pthread_mutex_lock(&State);
    Done = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
    return NULL;
}

static void *HostCalloc(size_t Count, size_t Size)
{
    if (Racing)
    {
        Racing = FALSE;
        Asked = TRUE;
        HOST_CHECK(pthread_create(&Thread, NULL, Ask, NULL) == 0);
        pthread_mutex_lock(&State);
        while (!Done && !Blocked)
            pthread_cond_wait(&Changed, &State);
        pthread_mutex_unlock(&State);
    }
    if (NoMemory)
        return NULL;
    return calloc(Count + 1, Size);
}

static void Prepare(UINT Count)
{
    metadata_block_reader_initialize(&Reader, &Decoder, 0);
    BlockCount = Count;
    Queries = 0;
    QueryResult = S_OK;
    Owned = Blocked = Done = NoMemory = FALSE;
}

int main(void)
{
    static const UINT Counts[] = { 1, 7, 0 };
    UINT i;

    for (i = 0; i < ARRAY_SIZE(Counts); i++)
    {
        Prepare(Counts[i]);
        Racing = TRUE;
        Asked = FALSE;
        HOST_CHECK(metadata_block_reader_initialize_metadata(&Reader) == S_OK);
        HOST_CHECK(Asked);
        pthread_join(Thread, NULL);
        HOST_CHECK(Queries == 1 && !Owned);
        HOST_CHECK(Reader.metadata_count == Counts[i] && Reader.metadata_initialized);
        metadata_block_reader_cleanup(&Reader);
        HOST_CHECK(Reader.readers == NULL && Reader.metadata_blocks == NULL);
    }

    Prepare(3);
    QueryResult = E_FAIL;
    HOST_CHECK(metadata_block_reader_initialize_metadata(&Reader) == E_FAIL);
    HOST_CHECK(!Reader.metadata_initialized && !Owned);
    QueryResult = S_OK;
    HOST_CHECK(metadata_block_reader_initialize_metadata(&Reader) == S_OK);
    HOST_CHECK(Queries == 2 && Reader.metadata_count == 3 && Reader.readers != NULL);
    metadata_block_reader_cleanup(&Reader);

    Prepare(3);
    NoMemory = TRUE;
    HOST_CHECK(metadata_block_reader_initialize_metadata(&Reader) == E_OUTOFMEMORY);
    HOST_CHECK(!Owned && !Reader.metadata_initialized && Reader.metadata_blocks == NULL && Reader.metadata_count == 0);
    NoMemory = FALSE;
    HOST_CHECK(metadata_block_reader_initialize_metadata(&Reader) == S_OK);
    HOST_CHECK(Reader.metadata_count == 3 && Reader.readers != NULL);
    metadata_block_reader_cleanup(&Reader);
    return HOST_CHECK_DONE();
}
