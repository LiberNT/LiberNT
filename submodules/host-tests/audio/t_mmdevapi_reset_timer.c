/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The timer of a stopped event-driven shared stream survives a reset of that stream
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/ksbackend.c"
#include <hostcheck.h>
#include <pthread.h>
#include <semaphore.h>

static struct audio_stream stream;
static pthread_mutex_t lock;
static pthread_t timer;
static __thread BOOL is_timer;
static sem_t timer_parked;
static volatile LONG resetting;
static LONG timer_waits;
static BOOL timer_waited_again;
static BOOL timer_saw_reset;

void WINAPI EnterCriticalSection(CRITICAL_SECTION *section)
{
    if (!pthread_mutex_trylock(&lock))
        return;
    if (is_timer)
        sem_post(&timer_parked);
    pthread_mutex_lock(&lock);
}

void WINAPI LeaveCriticalSection(CRITICAL_SECTION *section)
{
    pthread_mutex_unlock(&lock);
}

DWORD WINAPI WaitForMultipleObjects(DWORD count, const HANDLE *handles, BOOL wait_all, DWORD milliseconds)
{
    if (!is_timer)
        return WAIT_OBJECT_0;
    if (++timer_waits == 1)
        return WAIT_OBJECT_0 + 1;
    timer_waited_again = TRUE;
    return WAIT_OBJECT_0;
}

HANDLE reactos_shared_render_get_event(struct reactos_shared_render_client *client)
{
    return NULL;
}

/* The engine changes the token of the slot before the token of the client, so a query in between finds no slot */
HRESULT reactos_shared_render_get_padding(struct reactos_shared_render_client *client, UINT32 *padding)
{
    if (__atomic_load_n(&resetting, __ATOMIC_SEQ_CST))
    {
        timer_saw_reset = TRUE;
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }
    *padding = 0;
    return S_OK;
}

static void *run_timer(void *context)
{
    is_timer = TRUE;
    reactos_shared_render_timer_loop(&stream);
    sem_post(&timer_parked);
    return context;
}

HRESULT reactos_shared_render_reset(struct reactos_shared_render_client *client)
{
    __atomic_store_n(&resetting, 1, __ATOMIC_SEQ_CST);
    if (pthread_create(&timer, NULL, run_timer, NULL))
        abort();
    while (sem_wait(&timer_parked)) {}
    __atomic_store_n(&resetting, 0, __ATOMIC_SEQ_CST);
    return S_OK;
}

int main(void)
{
    pthread_mutexattr_t attributes;
    HRESULT hr;

    pthread_mutexattr_init(&attributes);
    pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&lock, &attributes);
    sem_init(&timer_parked, 0, 0);

    stream.flow = eRender;
    stream.shared_render = (struct reactos_shared_render_client *)&stream;
    stream.event_callback = TRUE;
    stream.started = FALSE;
    stream.format.Format.nSamplesPerSec = stream.device_format.Format.nSamplesPerSec = 48000;
    stream.period_frames = 480;
    stream.buffer_frames = 960;

    hr = stream_reset(&stream);
    pthread_join(timer, NULL);

    HOST_CHECK(hr == S_OK);
    HOST_CHECK(!timer_saw_reset);
    HOST_CHECK(timer_waited_again);
    return HOST_CHECK_DONE();
}
