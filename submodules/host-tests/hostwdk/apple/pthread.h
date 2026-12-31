/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The barriers of POSIX, which the C library of macOS leaves out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOST_PTHREAD_H
#define _HOST_PTHREAD_H

#include_next <pthread.h>
#include <errno.h>

#define PTHREAD_BARRIER_SERIAL_THREAD (-1)

typedef struct
{
    pthread_mutex_t Lock;
    pthread_cond_t Released;
    unsigned int Count, Waiting, Round;
} pthread_barrier_t;

static inline int pthread_barrier_init(pthread_barrier_t *Barrier, const void *Attributes, unsigned int Count)
{
    (void)Attributes;
    if (!Count)
        return EINVAL;
    Barrier->Count = Count;
    Barrier->Waiting = 0;
    Barrier->Round = 0;
    pthread_mutex_init(&Barrier->Lock, NULL);
    pthread_cond_init(&Barrier->Released, NULL);
    return 0;
}

static inline int pthread_barrier_wait(pthread_barrier_t *Barrier)
{
    unsigned int Round;
    int Last;

    pthread_mutex_lock(&Barrier->Lock);
    Round = Barrier->Round;
    Last = ++Barrier->Waiting == Barrier->Count;
    if (Last)
    {
        Barrier->Waiting = 0;
        Barrier->Round++;
        pthread_cond_broadcast(&Barrier->Released);
    }
    while (Round == Barrier->Round)
        pthread_cond_wait(&Barrier->Released, &Barrier->Lock);
    pthread_mutex_unlock(&Barrier->Lock);
    return Last ? PTHREAD_BARRIER_SERIAL_THREAD : 0;
}

static inline int pthread_barrier_destroy(pthread_barrier_t *Barrier)
{
    /* The last thread to be released may still hold the lock */
    pthread_mutex_lock(&Barrier->Lock);
    pthread_mutex_unlock(&Barrier->Lock);
    pthread_cond_destroy(&Barrier->Released);
    return pthread_mutex_destroy(&Barrier->Lock);
}

#endif
