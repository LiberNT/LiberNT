/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The padding of a shared stream counts frames once while they move into the engine
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "dll/win32/mmdevapi/libernt_wdmaud.c"
#include <hostcheck.h>
#include <pthread.h>
#include <semaphore.h>

static struct reactos_stream stream;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static UINT32 slot_frames, seen;
static pthread_t reader;
static __thread BOOL is_reader;
static sem_t reader_stopped;

/* The reader reports when it is about to wait for the lock, so the mover never goes on too early */
void WINAPI EnterCriticalSection(CRITICAL_SECTION *section)
{
    if (!pthread_mutex_trylock(&lock))
        return;
    if (is_reader)
        sem_post(&reader_stopped);
    pthread_mutex_lock(&lock);
}

void WINAPI LeaveCriticalSection(CRITICAL_SECTION *section)
{
    pthread_mutex_unlock(&lock);
}

HRESULT reactos_shared_render_get_padding(struct reactos_shared_render_client *client, UINT32 *padding)
{
    *padding = __atomic_load_n(&slot_frames, __ATOMIC_SEQ_CST);
    return S_OK;
}

static void *read_padding(void *context)
{
    is_reader = TRUE;
    HOST_CHECK(shared_render_client_padding(&stream, &seen) == S_OK);
    sem_post(&reader_stopped);
    return context;
}

HRESULT reactos_shared_render_write(struct reactos_shared_render_client *client, const BYTE *data, UINT32 frames)
{
    __atomic_add_fetch(&slot_frames, frames, __ATOMIC_SEQ_CST);
    if (pthread_create(&reader, NULL, read_padding, NULL))
        abort();
    while (sem_wait(&reader_stopped)) {}
    return S_OK;
}

int main(void)
{
    sem_init(&reader_stopped, 0, 0);
    stream.format.Format.nSamplesPerSec = stream.device_format.Format.nSamplesPerSec = 48000;
    stream.device_frame_size = 8;
    stream.buffer_frames = 24000;
    stream.engine_capacity_frames = 8192;
    stream.overflow_capacity_frames = 24001;
    stream.overflow_frames = 15808;
    stream.overflow = calloc(stream.overflow_capacity_frames, stream.device_frame_size);
    slot_frames = 8192 - 480;

    EnterCriticalSection(&stream.lock);
    HOST_CHECK(shared_render_pump(&stream) == S_OK);
    LeaveCriticalSection(&stream.lock);
    pthread_join(reader, NULL);
    HOST_CHECK(slot_frames == 8192 && stream.overflow_frames == 15808 - 480);
    HOST_CHECK(seen == 24000 - 480);
    free(stream.overflow);
    return HOST_CHECK_DONE();
}
