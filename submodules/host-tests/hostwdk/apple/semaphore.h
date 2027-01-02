/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The unnamed semaphores of POSIX, which macOS declares and refuses to create
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOST_SEMAPHORE_H
#define _HOST_SEMAPHORE_H

#include <errno.h>
#include <pthread.h>

typedef struct
{
    pthread_mutex_t Lock;
    pthread_cond_t Posted;
    unsigned int Count;
} sem_t;

static inline int sem_init(sem_t *Semaphore, int Shared, unsigned int Count)
{
    if (Shared)
    {
        errno = ENOSYS;
        return -1;
    }
    Semaphore->Count = Count;
    pthread_mutex_init(&Semaphore->Lock, NULL);
    pthread_cond_init(&Semaphore->Posted, NULL);
    return 0;
}

static inline int sem_post(sem_t *Semaphore)
{
    pthread_mutex_lock(&Semaphore->Lock);
    Semaphore->Count++;
    pthread_cond_signal(&Semaphore->Posted);
    pthread_mutex_unlock(&Semaphore->Lock);
    return 0;
}

static inline int sem_wait(sem_t *Semaphore)
{
    pthread_mutex_lock(&Semaphore->Lock);
    while (!Semaphore->Count)
        pthread_cond_wait(&Semaphore->Posted, &Semaphore->Lock);
    Semaphore->Count--;
    pthread_mutex_unlock(&Semaphore->Lock);
    return 0;
}

static inline int sem_trywait(sem_t *Semaphore)
{
    int Taken;

    pthread_mutex_lock(&Semaphore->Lock);
    Taken = Semaphore->Count != 0;
    Semaphore->Count -= Taken;
    pthread_mutex_unlock(&Semaphore->Lock);
    if (!Taken)
        errno = EAGAIN;
    return Taken ? 0 : -1;
}

static inline int sem_destroy(sem_t *Semaphore)
{
    pthread_cond_destroy(&Semaphore->Posted);
    return pthread_mutex_destroy(&Semaphore->Lock);
}

#endif
