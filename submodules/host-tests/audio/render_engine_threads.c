/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host threads for the render engine check, built apart from the mmdevapi headers that hide the host time.h
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>

static pthread_mutex_t EngineLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t SignalLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t SignalCond = PTHREAD_COND_INITIALIZER;
static pthread_t Writer;
static volatile int WriterRunning;

void RenderTestLock(void) { pthread_mutex_lock(&EngineLock); }
void RenderTestUnlock(void) { pthread_mutex_unlock(&EngineLock); }
int RenderTestIsWriter(void) { return WriterRunning && pthread_equal(pthread_self(), Writer); }

void RenderTestRaise(volatile int *Flag)
{
    pthread_mutex_lock(&SignalLock);
    *Flag = 1;
    pthread_cond_broadcast(&SignalCond);
    pthread_mutex_unlock(&SignalLock);
}

void RenderTestAwait(volatile int *Flag)
{
    pthread_mutex_lock(&SignalLock);
    while (!*Flag)
        pthread_cond_wait(&SignalCond, &SignalLock);
    pthread_mutex_unlock(&SignalLock);
}

void RenderTestStartWriter(void *(*Routine)(void *))
{
    WriterRunning = 1;
    pthread_create(&Writer, 0, Routine, 0);
}

void RenderTestJoinWriter(void)
{
    pthread_join(Writer, 0);
    WriterRunning = 0;
}
